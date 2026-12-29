/*
 * Shutter sound for the EOS R5 port.
 *
 * Canon's speaker API (SE_BeepStart) has no distance to the shutter; a
 * release counter property tells us when a picture was made.  The sound is
 * a user supplied 48 kHz (or 24 kHz), mono, 16-bit PCM WAV file at
 * ML/SOUNDS/SHUTTER.WAV, loaded once into fio_malloc DMA memory.  Playback is
 * queued on ML's existing beep task, so no file I/O or waiting happens in
 * the property handler.
 */

#include "dryos.h"
#include "menu.h"
#include "notify_box.h"
#include "config.h"
#include "property.h"
#include "fio-ml.h"
#include "mem.h"
#include "tasks.h"
#include "beep.h"
#include "propvalues.h"
#include "r5diag.h"
#include <string.h>

#define SHUTTER_SOUND_PATH      "ML/SOUNDS/SHUTTER.WAV"
#define SHUTTER_SOUND_MAX_DATA  96000u   /* 0.5 s @ 48 kHz, mono 16-bit */
#define SHUTTER_SOUND_MAX_FILE  400000u

CONFIG_INT("sound.shutter.enabled", shutter_sound_enabled, 1);

static uint8_t *shutter_pcm;             /* DMA buffer owned by this file */
static int shutter_pcm_bytes;
static int shutter_pcm_samples;
static int shutter_pcm_rate;

static uint32_t last_release_count;
static int have_release_baseline;
static int shutter_sound_triggers;
static volatile int shutter_ready;

extern int beep_playing;
extern int ml_started;

static uint16_t wav_le16(const uint8_t *p)
{
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t wav_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void unload_shutter_wav(void)
{
    if (shutter_pcm)
        fio_free(shutter_pcm);
    shutter_pcm = 0;
    shutter_pcm_bytes = 0;
    shutter_pcm_samples = 0;
    shutter_pcm_rate = 0;
}

/* Returns 1 when a playable buffer is loaded. */
static int load_shutter_wav(void)
{
    r5diag_log("load: begin loaded=%d", shutter_pcm ? 1 : 0);
    if (shutter_pcm)
        return 1;

    uint32_t file_size = 0;
    int fs_rc = FIO_GetFileSize(SHUTTER_SOUND_PATH, &file_size);
    r5diag_log("load: FIO_GetFileSize rc=%d size=%d", fs_rc, (int) file_size);
    if (fs_rc != 0)
        return 0;
    if (file_size < 44 || file_size > SHUTTER_SOUND_MAX_FILE)
    {
        r5diag_log("load: rejected file size");
        return 0;
    }

    int size = 0;
    uint8_t *file = read_entire_file(SHUTTER_SOUND_PATH, &size);
    r5diag_log("load: read_entire_file ptr=%08x size=%d",
               (unsigned)(uintptr_t) file, size);
    if (!file)
        return 0;

    int ok = 0;
    uint8_t *pcm = 0;
    int pcm_size = 0;
    int rate = 0;

    if (size >= 44 && memcmp(file, "RIFF", 4) == 0 && memcmp(file + 8, "WAVE", 4) == 0)
    {
        int fmt_ok = 0;
        int pcm_off = 0;
        int pcm_len = 0;
        int off = 12;
        while (off + 8 <= size)
        {
            const uint8_t *chunk = file + off;
            uint32_t chunk_size = wav_le32(chunk + 4);
            int data_off = off + 8;
            if (chunk_size > (uint32_t)(size - data_off))
                chunk_size = (uint32_t)(size - data_off);

            if (memcmp(chunk, "fmt ", 4) == 0 && chunk_size >= 16)
            {
                unsigned format = wav_le16(chunk + 8);
                unsigned channels = wav_le16(chunk + 10);
                unsigned sample_rate = wav_le32(chunk + 12);
                unsigned bits = wav_le16(chunk + 22);
                if (format == 1 && channels == 1 && bits == 16 &&
                    (sample_rate == 48000 || sample_rate == 24000))
                {
                    fmt_ok = 1;
                    rate = (int)sample_rate;
                }
            }
            else if (memcmp(chunk, "data", 4) == 0)
            {
                pcm_off = data_off;
                pcm_len = (int)chunk_size;
                break;
            }

            off = data_off + (int)chunk_size;
            if (chunk_size & 1)
                off++;
        }

        r5diag_log("load: fmt_ok=%d pcm_off=%d pcm_len=%d rate=%d",
                   fmt_ok, pcm_off, pcm_len, rate);
        if (fmt_ok && pcm_off && pcm_len > 0 && !(pcm_len & 1) &&
            pcm_len <= (int)SHUTTER_SOUND_MAX_DATA)
        {
            /* The stock ABeep path expects a 32-byte aligned PCM buffer;
             * zero-pad the tail so the length is also a multiple of 32. */
            int padded = (pcm_len + 31) & ~31;
            uint8_t *buf = (uint8_t *)fio_malloc((size_t)padded);
            r5diag_log("load: fio_malloc(%d) -> %08x",
                       padded, (unsigned)(uintptr_t) buf);
            if (buf)
            {
                memset(buf, 0, (size_t)padded);
                memcpy(buf, file + pcm_off, (size_t)pcm_len);
                pcm = buf;
                pcm_size = padded;
                ok = 1;
            }
        }
    }

    fio_free(file);
    r5diag_log("load: finished ok=%d pcm=%08x bytes=%d",
               ok, (unsigned)(uintptr_t) pcm, pcm_size);
    if (!ok)
        return 0;

    shutter_pcm = pcm;
    shutter_pcm_bytes = pcm_size;
    shutter_pcm_samples = pcm_size / 2;
    shutter_pcm_rate = rate;
    return 1;
}

/* Loading a file (and keeping its DMA buffer) is not safe during the very
 * early init sequence.  Wait until ML and Canon have finished starting, then
 * load the WAV from a normal low-priority task. */
static void shutter_sound_load_task(void *unused)
{
    (void)unused;
    r5diag_log("loadtask: entered ml_started=%d", ml_started);
    while (!ml_started)
        msleep(100);
    r5diag_log("loadtask: ml_started observed; sleeping 1000 ms");
    msleep(1000);
    r5diag_log("loadtask: loading WAV");
    int ok = load_shutter_wav();
    r5diag_log("loadtask: load returned ok=%d pcm=%d", ok, shutter_pcm ? 1 : 0);
    shutter_ready = 1;
    r5diag_log("loadtask: shutter_ready=1");
}
TASK_CREATE("shutter_sound_load", shutter_sound_load_task, 0, 0x1f, 0x1000);

static int shutter_sound_play(void)
{
    static int nlogs;
    int log_this = nlogs < 4;
    if (log_this)
    {
        nlogs++;
        r5diag_log("play: enter pcm=%d started=%d ready=%d",
                   shutter_pcm ? 1 : 0, ml_started, shutter_ready);
    }
    if (!shutter_pcm || !ml_started)
    {
        if (log_this)
            r5diag_log("play: rejected (not loaded or ML not started)");
        return 0;
    }
    int r = beep_queue_wav_pcm((int16_t *)shutter_pcm,
                               shutter_pcm_samples, shutter_pcm_rate);
    if (log_this)
        r5diag_log("play: queue returned %d", r);
    return r;
}

PROP_HANDLER(PROP_RELEASE_COUNTER)
{
    uint32_t total = (uint32_t)buf[0];
    static int nlogs;
    if (nlogs < 8)
    {
        nlogs++;
        r5diag_log("release: total=%d len=%d base=%d last=%d started=%d ready=%d enabled=%d",
                   (int) total, (int) len, have_release_baseline,
                   (int) last_release_count, ml_started, shutter_ready,
                   shutter_sound_enabled);
    }

    if (!have_release_baseline || !ml_started)
    {
        /* Boot-time counter traffic only establishes the baseline.  On R5
         * PROP_RELEASE_COUNTER can arrive before beep_init() or the beep
         * task exists, and playing then can lock the camera. */
        have_release_baseline = 1;
        last_release_count = total;
        if (nlogs <= 8)
            r5diag_log("release: boot baseline updated");
        return;
    }

    if (total < last_release_count)
    {
        /* counter reset (battery change, card swap, ...) */
        last_release_count = total;
        r5diag_log("release: reset detected total=%d", (int) total);
        return;
    }

    if (total == last_release_count)
        return;

    last_release_count = total;
    if (shutter_sound_enabled && shutter_ready)
    {
        shutter_sound_triggers++;
        if (shutter_sound_triggers <= 8)
            r5diag_log("release: trigger=%d, playing", shutter_sound_triggers);
        shutter_sound_play();
    }
    else
    {
        if (nlogs <= 8)
            r5diag_log("release: ignored enabled=%d ready=%d",
                       shutter_sound_enabled, shutter_ready);
    }
}

static MENU_UPDATE_FUNC(shutter_sound_update)
{
    MENU_SET_ENABLED(shutter_sound_enabled);
    MENU_SET_RINFO("triggers %d", shutter_sound_triggers);
    if (!shutter_pcm)
        MENU_SET_WARNING(MENU_WARN_NOT_WORKING,
            "No WAV at ML/SOUNDS/SHUTTER.WAV (48 kHz mono 16-bit PCM, up to 0.5 s).");
}

static MENU_SELECT_FUNC(shutter_sound_test_fn)
{
    (void)priv;
    (void)delta;
    r5diag_log("menu: Test shutter sound pressed");
    if (!shutter_sound_enabled)
    {
        NotifyBox(1500, "Shutter sound is disabled.");
        return;
    }
    if (!shutter_pcm)
        load_shutter_wav();
    r5diag_log("menu: test loaded=%d", shutter_pcm ? 1 : 0);
    if (!shutter_pcm)
    {
        NotifyBox(2500, "Shutter sound: missing or unsupported WAV");
        return;
    }
    if (!shutter_sound_play())
        NotifyBox(1500, "Shutter sound: speaker busy");
    else
        r5diag_log("menu: test queued");
}

static MENU_SELECT_FUNC(shutter_sound_reload_fn)
{
    (void)priv;
    (void)delta;
    r5diag_log("menu: Reload pressed");
    if (beep_playing)
    {
        NotifyBox(1500, "Shutter sound: playback in progress");
        return;
    }
    unload_shutter_wav();
    if (load_shutter_wav())
        NotifyBox(1500, "Shutter sound: loaded");
    else
        NotifyBox(2500, "Shutter sound: missing or unsupported WAV");
    r5diag_log("menu: reload finished pcm=%d", shutter_pcm ? 1 : 0);
}

/* Top-level menu arrays are added with their exact COUNT and must not have a
 * MENU_EOL entry; MENU_EOL is the sentinel used by child/submenu arrays. */
static struct menu_entry shutter_sound_menus[] =
{
    {
        .name = "Shutter sound",
        .priv = &shutter_sound_enabled,
        .max = 1,
        .update = shutter_sound_update,
        .help = "Play ML/SOUNDS/SHUTTER.WAV through the speaker on each photo.",
    },
    {
        .name = "Test shutter sound",
        .select = shutter_sound_test_fn,
        .icon_type = IT_ACTION,
        .help = "Play the loaded shutter sound once.",
    },
    {
        .name = "Reload shutter sound",
        .select = shutter_sound_reload_fn,
        .icon_type = IT_ACTION,
        .help = "Reload ML/SOUNDS/SHUTTER.WAV from the card.",
    },
};

static void shutter_sound_init(void *unused)
{
    (void)unused;
    r5diag_log("init: shutter begin total_shots=%d enabled=%d started=%d",
               total_shots_count, shutter_sound_enabled, ml_started);

    /* The core property handler keeps this up to date if Canon posted the
     * release counter during boot; use it as a baseline so the first picture
     * after boot is still audible. */
    if (total_shots_count > 0)
    {
        last_release_count = (uint32_t)total_shots_count;
        have_release_baseline = 1;
    }

    r5diag_log("init: baseline=%d last=%d; adding Audio menu",
               have_release_baseline, (int) last_release_count);
    menu_add("Audio", shutter_sound_menus, COUNT(shutter_sound_menus));
    r5diag_log("init: menu_add returned");
}

INIT_FUNC("shutter.sound", shutter_sound_init);
