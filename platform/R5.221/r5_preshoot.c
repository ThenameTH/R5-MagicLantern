/**
 * EOS R5 2.2.1 card-based pre-shoot.
 *
 * A real half-press (SW1) starts a burst by injecting only the missing SW2
 * edge into CameraConductor.  The real full-press GUI event is the marker.
 * Frames before and after the marker are kept; if half-press ends without a
 * full-press marker, every still image created by that attempt is removed
 * after the camera has finished writing.
 *
 * This is deliberately card-based: every captured frame is first written to
 * the card by Canon.  It does not implement the private R5-mod in-memory
 * pre-capture and it does not modify Canon's own pre-record code.
 */

#include <dryos.h>
#include <menu.h>
#include <lens.h>
#include <tasks.h>
#include <timer.h>
#include <fio-ml.h>
#include <propvalues.h>
#include <property.h>
#include <notify_box.h>
#include <fileprefix.h>
#include <stdarg.h>

#if defined(FEATURE_R5_PRESHOOT)

#define R5_PS_TICK_MS             10u
#define R5_PS_START_MAX_MS        500u
#define R5_PS_MAX_PRE_MS          1500u
#define R5_PS_MAX_TOTAL_MS        2000u
#define R5_PS_IDLE_TIMEOUT_MS     45000u
#define R5_PS_IDLE_SETTLE_TICKS   20
#define R5_PS_MAX_FILE_NUMBER     9999
/* A real full press must come some time after the half press.  Any full-press
 * GUI command right after our synthetic SW2 edge is an echo of that injection,
 * not a user action.  The tests hold half for 0.4-0.6 s before full-pressing. */
#define R5_PS_FULL_PRESS_GUARD_MS 200u

enum
{
    R5_PS_OFF = 0,
    R5_PS_WAIT,
    R5_PS_START,
    R5_PS_PRE,
    R5_PS_POST,
    R5_PS_STOP,
    R5_PS_DELETE,
    R5_PS_MARKER,
};

extern int CtrlSrv_SetTimerAfter(int delay_ms, void (*cbr)(int, void *),
                                 void (*overrun_cbr)(int, void *), void *arg);
extern int r5_preshoot_sw2_on(void);
extern void r5_preshoot_sw2_off(void);
extern int r5_halfshutter_pressed(void);
extern int CC_SW2_CBR(int status);
extern int FM_IsThereHandle(uint32_t handle);
extern int FC_GetObjectPath(uint32_t handle, char *path);
extern int FM_RemoveFile(uint32_t handle,
                         void (*cbr)(void *ctx, int progress, int result),
                         void *ctx);

static volatile int ps_state = R5_PS_OFF;
static volatile uint32_t ps_generation;
static volatile uint32_t ps_attempt_seq;

/* Written by the GUI task, read by the polling task. */
static volatile int ps_marker_seen;
static volatile int ps_release_seen;
static volatile uint32_t ps_marker_shots;
static volatile uint32_t ps_inject_ms;
static volatile uint32_t ps_marker_age_ms;
static volatile int ps_marker_src;
static volatile uint32_t ps_ignored_full;
static volatile uint32_t ps_phys_press_count;
static volatile uint32_t ps_phys_release_count;

/* Attempt state (only the polling task changes these). */
static int ps_base_file;
static uint32_t ps_base_shots;
static int ps_base_folder;
static int ps_end_file;
static uint32_t ps_end_shots;
static uint32_t ps_half_ms;
static uint32_t ps_stop_ms;
static int ps_own_burst;
static int ps_synth_held;
static uint32_t ps_phys_hook_orig;
static uint32_t ps_phys_hook_tbl;
static int ps_phys_hook_used;
static int ps_phys_hook_installed;
static int ps_wait_release;
static int ps_after_release_press;
static int ps_new_half_press;
static int ps_idle_ticks;
static int ps_delete_num;
static int ps_delete_ok;
static int ps_delete_fail;
static int ps_delete_kind;
static int ps_delete_type;
static int ps_delete_waiting;
static uint32_t ps_delete_handle;
static uint32_t ps_delete_expected_seq;
static uint32_t ps_delete_seq;
static uint32_t ps_delete_job_ms;
static volatile int ps_delete_done;
static volatile uint32_t ps_delete_done_seq;
static volatile int ps_delete_result;
static char ps_prefix[16];
static char ps_dir[96];

/* Still-image catalogue objects.  Canon's catalog owns these; remove them
 * through FileMgr (below), not through FIO, so the card directory and the
 * playback index stay consistent. */
static const char * const ps_catalog_ext[] = {
    ".CR3", ".CR2", ".CRW", ".JPG", ".JPEG", ".JPE",
    ".HIF", ".HEIF", ".TIF", ".TIFF", ".DNG"
};

static void ps_set_state(int state)
{
    __atomic_store_n(&ps_state, state, __ATOMIC_RELEASE);
}

static int ps_get_state(void)
{
    return __atomic_load_n(&ps_state, __ATOMIC_ACQUIRE);
}

static int ps_phys_hook_ram_ok(uint32_t a)
{
    return a >= 0x1000u && a < 0x40000000u && !(a & 3u);
}

/* Canon's MPU switch manager normally calls CC_SW2_CBR for the physical
 * shutter button.  While ML injects its own SW2, the CameraConductor byte is
 * already 1, so the logical/GUI state does not change and the normal full-
 * press marker is never posted.  Put a forwarding wrapper in the manager's
 * SW2 callback slot for the duration of the attempt: a physical full press
 * still reaches the callback, and we can record it before calling Canon's
 * original function.  Our own synthetic calls use CC_SW2_CBR directly and do
 * not pass through this manager slot. */
static int ps_phys_sw2_cb(int status)
{
    int state = ps_get_state();

    if (status == 1)
    {
        __atomic_add_fetch(&ps_phys_press_count, 1u, __ATOMIC_RELAXED);
        if (state >= R5_PS_START && state <= R5_PS_POST)
        {
            if (!__atomic_exchange_n(&ps_marker_seen, 1, __ATOMIC_ACQ_REL))
            {
                __atomic_store_n(&ps_marker_shots,
                                 (uint32_t)total_shots_count, __ATOMIC_RELEASE);
                /* This callback can run in the MPU interrupt path; do not
                 * call get_ms_clock() here.  marker_src=3 identifies it. */
                __atomic_store_n(&ps_marker_age_ms, 0u, __ATOMIC_RELEASE);
                __atomic_store_n(&ps_marker_src, 3, __ATOMIC_RELEASE);
            }
        }
    }
    else
    {
        __atomic_add_fetch(&ps_phys_release_count, 1u, __ATOMIC_RELAXED);
        if (state >= R5_PS_START && state <= R5_PS_POST)
            __atomic_store_n(&ps_release_seen, 1, __ATOMIC_RELEASE);
    }

    return CC_SW2_CBR(status);
}

static int ps_phys_sw2_hook_install(void)
{
    uint32_t mgr = MEM(CC_SW_MGR_PTR);
    if (!ps_phys_hook_ram_ok(mgr))
        return 0;

    uint32_t tbl = MEM(mgr);
    if (!ps_phys_hook_ram_ok(tbl))
        return 0;

    volatile uint32_t *slot = (volatile uint32_t *)(tbl + 4);
    uint32_t ours = (uint32_t)(uintptr_t)ps_phys_sw2_cb;
    uint32_t cur = __atomic_load_n(slot, __ATOMIC_ACQUIRE);

    if (cur == ours)
    {
        ps_phys_hook_used = 1;
        ps_phys_hook_installed = 1;
        return 1;
    }
    if (cur != (uint32_t)(uintptr_t)&CC_SW2_CBR)
        return 0;

    ps_phys_hook_orig = cur;
    ps_phys_hook_tbl = tbl;
    __atomic_store_n(slot, ours, __ATOMIC_RELEASE);
    ps_phys_hook_used = 1;
    ps_phys_hook_installed = (__atomic_load_n(slot, __ATOMIC_ACQUIRE) == ours);
    return ps_phys_hook_installed;
}

static void ps_phys_sw2_hook_remove(void)
{
    if (ps_phys_hook_installed && ps_phys_hook_ram_ok(ps_phys_hook_tbl))
    {
        volatile uint32_t *slot =
            (volatile uint32_t *)(ps_phys_hook_tbl + 4);
        uint32_t ours = (uint32_t)(uintptr_t)ps_phys_sw2_cb;
        if (__atomic_load_n(slot, __ATOMIC_ACQUIRE) == ours)
            __atomic_store_n(slot, ps_phys_hook_orig, __ATOMIC_RELEASE);
    }
    ps_phys_hook_installed = 0;
}

static uint32_t ps_elapsed_ms(uint32_t since)
{
    return (uint32_t)get_ms_clock() - since;
}

static void ps_log(const char *fmt, ...)
{
#if defined(FEATURE_R5_PRESHOT_LOG)
    char buf[320];
    va_list ap;
    va_start(ap, fmt);
    int len = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (len <= 0)
        return;
    if (len >= (int)sizeof(buf))
        len = (int)sizeof(buf) - 1;

    FILE *f = FIO_CreateFileOrAppend("ML/R5PRESHOT.LOG");
    if (!f)
        return;
    FIO_WriteFile(f, buf, len);
    FIO_CloseFile(f);
#else
    (void)fmt;
#endif
}

/* Canon's real still-image folder is DCIM/<folder>CANON.  get_dcim_dir()
 * uses PROP_DCIM_DIR_SUFFIX ("EOSR5"/"EOSR6") and therefore names a
 * different folder that ML itself creates; never use that for photos. */
static int ps_find_photo_dir(char *out, int out_size)
{
    struct card_info *card = get_shooting_card();
    if (!card || !card->drive_letter)
        return 0;

    char dcim[16];
    char want[8];
    snprintf(dcim, sizeof(dcim), "%s:/DCIM/", card->drive_letter);
    snprintf(want, sizeof(want), "%03d", card->folder_number);

    struct fio_file *file = alloc_fio_file();
    if (!file)
        return 0;

    int found = 0;
    struct fio_dirent *dirent = FIO_FindFirstEx(dcim, file);
    if (dirent && !((uintptr_t)dirent & 1u))
    {
        do
        {
            struct file_info fi = convert_fio_file_info(file);
            if ((fi.mode & ATTR_DIRECTORY)
                && strlen(fi.name) == 8
                && !strncmp(fi.name, want, 3)
                && !strncmp(fi.name + 3, "CANON", 5))
            {
                snprintf(out, out_size, "%s%s", dcim, fi.name);
                found = 1;
                break;
            }
        }
        while (FIO_FindNextEx(dirent, file) == 0);
        FIO_FindClose(dirent);
    }

    free(file);
    return found;
}

static int ps_write_marker(char *marker_name, int marker_name_size,
                           int start_file, int anchor_file, int end_file,
                           uint32_t base_shots, uint32_t anchor_shots,
                           uint32_t end_shots)
{
    char path[160];
    for (int n = 1; n <= 9999; n++)
    {
        snprintf(path, sizeof(path), "%s/R5PRE_%04d.TXT", ps_dir, n);
        uint32_t size = 0;
        if (FIO_GetFileSize(path, &size) == 0)
            continue;

        FILE *f = FIO_CreateFile(path);
        if (!f)
            return 0;

        char buf[320];
        int len = snprintf(buf, sizeof(buf),
            "R5PRESHOT1\n"
            "version=1\n"
            "prefix=%s\n"
            "start=%d\n"
            "anchor=%d\n"
            "end=%d\n"
            "base_shots=%d\n"
            "anchor_shots=%d\n"
            "end_shots=%d\n",
            ps_prefix, start_file, anchor_file, end_file,
            (int)base_shots, (int)anchor_shots, (int)end_shots);

        int ok = len > 0 && FIO_WriteFile(f, buf, len) == len;
        FIO_CloseFile(f);
        if (!ok)
        {
            FIO_RemoveFile(path);
            return 0;
        }
        snprintf(marker_name, marker_name_size, "R5PRE_%04d.TXT", n);
        return 1;
    }
    return 0;
}

static int ps_anchor_file(int start_file, int end_file,
                          uint32_t base_shots, uint32_t anchor_shots)
{
    int anchor = ps_base_file + (int)(anchor_shots - base_shots);
    if (anchor < start_file)
        anchor = start_file;
    if (anchor > end_file)
        anchor = end_file;
    return anchor;
}

static void ps_begin_attempt(void)
{
    struct card_info *card = get_shooting_card();
    if (!card)
    {
        ps_wait_release = 1;
        return;
    }

    ps_base_file = card->file_number;
    ps_base_shots = (uint32_t)total_shots_count;
    ps_base_folder = card->folder_number;
    snprintf(ps_prefix, sizeof(ps_prefix), "%s", get_file_prefix());

    ps_phys_sw2_hook_remove();
    __atomic_store_n(&ps_marker_seen, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&ps_release_seen, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&ps_marker_shots, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&ps_inject_ms, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&ps_marker_age_ms, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&ps_marker_src, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&ps_ignored_full, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&ps_phys_press_count, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&ps_phys_release_count, 0u, __ATOMIC_RELEASE);
    ps_phys_hook_used = 0;
    ps_own_burst = 0;
    ps_synth_held = 0;
    ps_wait_release = 1;
    ps_after_release_press = 0;
    ps_new_half_press = 0;
    ps_idle_ticks = 0;
    ps_delete_num = 0;
    ps_delete_ok = 0;
    ps_delete_fail = 0;
    ps_delete_kind = 0;
    ps_delete_type = 1;
    ps_delete_waiting = 0;
    ps_delete_expected_seq = 0;
    ps_delete_handle = 0;
    ps_delete_job_ms = 0;
    __atomic_store_n(&ps_delete_done, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&ps_delete_done_seq, 0u, __ATOMIC_RELEASE);
    ps_half_ms = get_ms_clock();
    ps_set_state(R5_PS_START);
}

static void ps_request_stop(void)
{
    ps_phys_sw2_hook_remove();
    if (ps_synth_held)
    {
        r5_preshoot_sw2_off();
        ps_synth_held = 0;
    }

    struct card_info *card = get_shooting_card();
    ps_end_file = card ? card->file_number : ps_base_file;
    ps_end_shots = (uint32_t)total_shots_count;
    ps_stop_ms = get_ms_clock();
    ps_idle_ticks = 0;
    ps_after_release_press = !r5_halfshutter_pressed();
    ps_new_half_press = 0;
    ps_set_state(R5_PS_STOP);
}

/* End the attempt (or an attempt that never injected) and wait for a fresh
 * half press.  ps_own_burst is deliberately kept through STOP and the delete
 * phase: it is the record that this attempt's burst came from our SW2. */
static void ps_wait_again(void)
{
    ps_phys_sw2_hook_remove();
    ps_synth_held = 0;
    ps_own_burst = 0;
    __atomic_store_n(&ps_inject_ms, 0u, __ATOMIC_RELEASE);
    ps_set_state(R5_PS_WAIT);
    ps_wait_release = 1;
}

/* Last-resort release for the synthetic SW2.  The normal 10 ms polling chain
 * has already stopped by this point; if it stopped unexpectedly, this timer
 * still releases Canon's shutter and lets the normal state machine finish. */
static void ps_guard_cbr(int unused, void *arg)
{
    (void)unused;
    uint32_t seq = (uint32_t)(uintptr_t)arg;
    if (seq != __atomic_load_n(&ps_attempt_seq, __ATOMIC_ACQUIRE))
        return;
    int state = ps_get_state();
    if (state != R5_PS_START && state != R5_PS_PRE && state != R5_PS_POST)
        return;
    ps_request_stop();
    NotifyBox(4000, "R5 Pre-shoot: watchdog released the burst");
    ps_log("result=WATCHDOG state=%d base=%d end=%d\n",
           state, ps_base_file, ps_end_file);
}

static int ps_arm_guard(void)
{
    uint32_t seq = __atomic_add_fetch(&ps_attempt_seq, 1u, __ATOMIC_ACQ_REL);
    return !(CtrlSrv_SetTimerAfter(R5_PS_MAX_TOTAL_MS + 700u,
                                   ps_guard_cbr, ps_guard_cbr,
                                   (void *)(uintptr_t)seq) & 1);
}

static int ps_photo_range_valid(int start_file)
{
    struct card_info *card = get_shooting_card();
    if (!card)
        return 0;
    if (!ps_own_burst && !__atomic_load_n(&ps_marker_seen, __ATOMIC_ACQUIRE))
        return 0;
    if (ps_end_file < start_file || ps_end_file > R5_PS_MAX_FILE_NUMBER)
        return 0;
    if (start_file < 1 || start_file > R5_PS_MAX_FILE_NUMBER)
        return 0;
    if (card->folder_number != ps_base_folder)
        return 0;
    if (strcmp(get_file_prefix(), ps_prefix) != 0)
        return 0;
    if (!ps_dir[0] || !is_dir(ps_dir))
        return 0;
    return 1;
}

#define PS_DEL_KIND_COUNT       4u
#define PS_DEL_TYPE_COUNT       16u
#define PS_DEL_SCAN_PER_TICK    16
#define PS_DEL_CATALOG_TIMEOUT  15000u

static int ps_ci_char(char a, char b)
{
    if (a >= 'a' && a <= 'z')
        a -= 'a' - 'A';
    if (b >= 'a' && b <= 'z')
        b -= 'a' - 'A';
    return a == b;
}

static int ps_ci_prefix(const char *s, const char *prefix, int n)
{
    for (int i = 0; i < n; i++)
        if (!ps_ci_char(s[i], prefix[i]))
            return 0;
    return 1;
}

static int ps_ci_equal(const char *a, const char *b)
{
    while (*a && *b)
    {
        if (!ps_ci_char(*a, *b))
            return 0;
        a++;
        b++;
    }
    return *a == *b;
}

/* Canon's catalog owns the playback index.  FM_RemoveFile removes one object
 * by its FileMgr handle and updates that catalog; FIO_RemoveFile alone leaves
 * a ghost entry visible in playback until the card is mounted again. */
static int ps_delete_handle_match(uint32_t handle)
{
    char path[FIO_MAX_PATH_LENGTH];
    if (FC_GetObjectPath(handle, path) != 0)
        return 0;
    path[FIO_MAX_PATH_LENGTH - 1] = 0;

    int dlen = (int)strlen(ps_dir);
    int plen = (int)strlen(path);
    if (dlen <= 0 || plen <= dlen + 1)
        return 0;
    if (!ps_ci_prefix(path, ps_dir, dlen) || path[dlen] != '/')
        return 0;

    char want[32];
    snprintf(want, sizeof(want), "%s%04d.", ps_prefix, ps_delete_num);
    int wlen = (int)strlen(want);
    if (wlen < 2 || plen < dlen + 1 + wlen
        || !ps_ci_prefix(path + dlen + 1, want, wlen))
        return 0;

    const char *ext = path + dlen + 1 + wlen - 1;
    for (unsigned i = 0; i < COUNT(ps_catalog_ext); i++)
        if (ps_ci_equal(ext, ps_catalog_ext[i]))
            return 1;
    return 0;
}

static void ps_delete_cb(void *ctx, int progress, int result)
{
    if (progress != 100)
        return;
    __atomic_store_n(&ps_delete_result, result, __ATOMIC_RELEASE);
    __atomic_store_n(&ps_delete_done_seq,
                     (uint32_t)(uintptr_t)ctx, __ATOMIC_RELEASE);
    __atomic_store_n(&ps_delete_done, 1, __ATOMIC_RELEASE);
}

static int ps_delete_queue(uint32_t handle)
{
    uint32_t seq = __atomic_add_fetch(&ps_delete_seq, 1u, __ATOMIC_ACQ_REL);
    __atomic_store_n(&ps_delete_done, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&ps_delete_done_seq, 0u, __ATOMIC_RELEASE);
    ps_delete_handle = handle;
    ps_delete_expected_seq = seq;
    ps_delete_job_ms = (uint32_t)get_ms_clock();
    ps_delete_waiting = 1;
    int err = FM_RemoveFile(handle, ps_delete_cb,
                            (void *)(uintptr_t)seq);
    if (err & 1)
    {
        ps_delete_waiting = 0;
        return -1;
    }
    return 0;
}

static void ps_delete_next_handle(void)
{
    ps_delete_type++;
    if (ps_delete_type >= (int)PS_DEL_TYPE_COUNT)
    {
        ps_delete_type = 1;
        ps_delete_kind++;
    }
}

static void ps_delete_one_xmp(void)
{
    char path[160];
    snprintf(path, sizeof(path), "%s/%s%04d.XMP", ps_dir, ps_prefix,
             ps_delete_num);
    uint32_t size = 0;
    if (FIO_GetFileSize(path, &size) != 0)
        return;
    if (FIO_RemoveFile(path) == 0)
        ps_delete_ok++;
    else
        ps_delete_fail++;
}

static void ps_delete_finish(void)
{
    NotifyBox(4500, "R5 Pre-shoot: deleted %d files (%d failed)",
              ps_delete_ok, ps_delete_fail);
    ps_log("result=%s base=%d start=%d end=%d deleted=%d failed=%d marker_src=%d marker_age_ms=%d ignored_full=%d phys_hook=%d phys_press=%d phys_release=%d\n",
           ps_delete_fail ? "ABORT_PARTIAL" : "ABORT_DELETED",
           ps_base_file, ps_base_file + 1, ps_end_file,
           ps_delete_ok, ps_delete_fail,
           __atomic_load_n(&ps_marker_src, __ATOMIC_ACQUIRE),
           (int)__atomic_load_n(&ps_marker_age_ms, __ATOMIC_ACQUIRE),
           (int)__atomic_load_n(&ps_ignored_full, __ATOMIC_ACQUIRE),
           ps_phys_hook_used,
           (int)__atomic_load_n(&ps_phys_press_count, __ATOMIC_ACQUIRE),
           (int)__atomic_load_n(&ps_phys_release_count, __ATOMIC_ACQUIRE));
    ps_wait_again();
}

static void ps_start_delete(int start_file)
{
    ps_delete_num = start_file;
    ps_delete_ok = 0;
    ps_delete_fail = 0;
    ps_delete_kind = 0;
    ps_delete_type = 1;
    ps_delete_waiting = 0;
    ps_delete_handle = 0;
    ps_delete_expected_seq = 0;
    ps_delete_job_ms = 0;
    __atomic_store_n(&ps_delete_done, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&ps_delete_done_seq, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&ps_delete_result, 0, __ATOMIC_RELEASE);
    ps_set_state(R5_PS_DELETE);
}

static void ps_step(void)
{
    int state = ps_get_state();
    struct card_info *card = get_shooting_card();

    if (state == R5_PS_WAIT)
    {
        if (!r5_halfshutter_pressed())
        {
            ps_wait_release = 0;
            return;
        }
        if (ps_wait_release)
            return;
        if (!lv || gui_menu_shown() || is_movie_mode() || RECORDING)
            return;
        if (lens_info.job_state != 0 || !job_state_ready_to_take_pic())
            return;
        ps_begin_attempt();
        return;
    }

    if (state == R5_PS_START)
    {
        if (__atomic_load_n(&ps_marker_seen, __ATOMIC_ACQUIRE))
        {
            /* The physical press won the race before our injected edge. */
            ps_set_state(R5_PS_POST);
            return;
        }
        if (!r5_halfshutter_pressed())
        {
            ps_wait_again();
            return;
        }
        if (ps_elapsed_ms(ps_half_ms) > R5_PS_START_MAX_MS)
        {
            NotifyBox(2500, "R5 Pre-shoot: start failed; no burst");
            ps_wait_again();
            return;
        }
        /* Mark the injection time before calling Canon.  If the synthetic SW2
         * edge produces a GUI SW2 event, it can arrive while sw2_on() is still
         * running; the GUI hook must already see the guard timestamp. */
        __atomic_store_n(&ps_inject_ms, (uint32_t)get_ms_clock(), __ATOMIC_RELEASE);
        if (r5_preshoot_sw2_on())
        {
            ps_own_burst = 1;
            ps_synth_held = 1;
            /* Install after the synthetic SW2 press: the switch manager
             * validates its own SW2 callback before that press. */
            ps_phys_sw2_hook_install();
            if (!ps_arm_guard())
            {
                ps_phys_sw2_hook_remove();
                r5_preshoot_sw2_off();
                ps_synth_held = 0;
                ps_own_burst = 0;
                __atomic_store_n(&ps_inject_ms, 0u, __ATOMIC_RELEASE);
                NotifyBox(4000, "R5 Pre-shoot: watchdog unavailable; stopped");
                ps_log("result=ERROR reason=watchdog_timer base=%d\n",
                       ps_base_file);
                ps_wait_again();
                return;
            }
            ps_set_state(R5_PS_PRE);
        }
        else
        {
            __atomic_store_n(&ps_inject_ms, 0u, __ATOMIC_RELEASE);
        }
        return;
    }

    if (state == R5_PS_PRE)
    {
        /* Keep the physical callback hook in place in case Canon re-registers
         * the switch manager while the burst is running. */
        ps_phys_sw2_hook_install();
        if (__atomic_load_n(&ps_marker_seen, __ATOMIC_ACQUIRE))
        {
            ps_set_state(R5_PS_POST);
            return;
        }
        if (!r5_halfshutter_pressed()
            || ps_elapsed_ms(ps_half_ms) >= R5_PS_MAX_PRE_MS)
        {
            ps_request_stop();
        }
        return;
    }

    if (state == R5_PS_POST)
    {
        if (__atomic_load_n(&ps_release_seen, __ATOMIC_ACQUIRE)
            || !r5_halfshutter_pressed()
            || ps_elapsed_ms(ps_half_ms) >= R5_PS_MAX_TOTAL_MS)
        {
            ps_request_stop();
        }
        return;
    }

    if (state == R5_PS_STOP)
    {
        if (card)
            ps_end_file = card->file_number;
        ps_end_shots = (uint32_t)total_shots_count;

        if (!__atomic_load_n(&ps_marker_seen, __ATOMIC_ACQUIRE)
            && ps_after_release_press && r5_halfshutter_pressed())
            ps_new_half_press = 1;

        if (lens_info.job_state == 0)
            ps_idle_ticks++;
        else
            ps_idle_ticks = 0;

        if (ps_elapsed_ms(ps_stop_ms) > R5_PS_IDLE_TIMEOUT_MS)
        {
            if (__atomic_load_n(&ps_marker_seen, __ATOMIC_ACQUIRE))
            {
                ps_set_state(R5_PS_MARKER);
            }
            else
            {
                NotifyBox(5000, "R5 Pre-shoot: wait interrupted; files left");
                ps_log("result=ABORT_KEPT reason=idle_timeout base=%d end=%d marker_src=%d marker_age_ms=%d ignored_full=%d\n",
                       ps_base_file, ps_end_file,
                       __atomic_load_n(&ps_marker_src, __ATOMIC_ACQUIRE),
                       (int)__atomic_load_n(&ps_marker_age_ms, __ATOMIC_ACQUIRE),
                       (int)__atomic_load_n(&ps_ignored_full, __ATOMIC_ACQUIRE));
                ps_wait_again();
            }
            return;
        }

        if (lens_info.job_state == 0 && ps_idle_ticks >= R5_PS_IDLE_SETTLE_TICKS)
        {
            if (!ps_find_photo_dir(ps_dir, sizeof(ps_dir)))
            {
                NotifyBox(5000, "R5 Pre-shoot: Canon photo folder not found");
                ps_log("result=ERROR reason=no_photo_dir base=%d end=%d marker_src=%d marker_age_ms=%d ignored_full=%d\n",
                       ps_base_file, ps_end_file,
                       __atomic_load_n(&ps_marker_src, __ATOMIC_ACQUIRE),
                       (int)__atomic_load_n(&ps_marker_age_ms, __ATOMIC_ACQUIRE),
                       (int)__atomic_load_n(&ps_ignored_full, __ATOMIC_ACQUIRE));
                ps_wait_again();
                return;
            }

            if (__atomic_load_n(&ps_marker_seen, __ATOMIC_ACQUIRE))
            {
                ps_set_state(R5_PS_MARKER);
                return;
            }

            int start_file = ps_base_file + 1;
            if (ps_new_half_press)
            {
                NotifyBox(4000, "R5 Pre-shoot: no marker; new half-press seen; files left");
                ps_log("result=ABORT_KEPT reason=new_half_press base=%d end=%d marker_src=%d marker_age_ms=%d ignored_full=%d\n",
                       ps_base_file, ps_end_file,
                       __atomic_load_n(&ps_marker_src, __ATOMIC_ACQUIRE),
                       (int)__atomic_load_n(&ps_marker_age_ms, __ATOMIC_ACQUIRE),
                       (int)__atomic_load_n(&ps_ignored_full, __ATOMIC_ACQUIRE));
                ps_wait_again();
                return;
            }
            if (!ps_own_burst)
            {
                NotifyBox(4000, "R5 Pre-shoot: burst was not started by ML; files left");
                ps_log("result=ABORT_KEPT reason=not_own_burst base=%d end=%d marker_src=%d marker_age_ms=%d ignored_full=%d\n",
                       ps_base_file, ps_end_file,
                       __atomic_load_n(&ps_marker_src, __ATOMIC_ACQUIRE),
                       (int)__atomic_load_n(&ps_marker_age_ms, __ATOMIC_ACQUIRE),
                       (int)__atomic_load_n(&ps_ignored_full, __ATOMIC_ACQUIRE));
                ps_wait_again();
                return;
            }
            if (!ps_photo_range_valid(start_file))
            {
                NotifyBox(5000, "R5 Pre-shoot: cannot safely identify files; left");
                ps_log("result=ABORT_KEPT reason=range_check base=%d end=%d start=%d marker_src=%d marker_age_ms=%d ignored_full=%d\n",
                       ps_base_file, ps_end_file, start_file,
                       __atomic_load_n(&ps_marker_src, __ATOMIC_ACQUIRE),
                       (int)__atomic_load_n(&ps_marker_age_ms, __ATOMIC_ACQUIRE),
                       (int)__atomic_load_n(&ps_ignored_full, __ATOMIC_ACQUIRE));
                ps_wait_again();
                return;
            }
            if (start_file > ps_end_file)
            {
                NotifyBox(3000, "R5 Pre-shoot: no full press; no files to delete");
                ps_log("result=ABORT_EMPTY base=%d end=%d marker_src=%d marker_age_ms=%d ignored_full=%d\n",
                       ps_base_file, ps_end_file,
                       __atomic_load_n(&ps_marker_src, __ATOMIC_ACQUIRE),
                       (int)__atomic_load_n(&ps_marker_age_ms, __ATOMIC_ACQUIRE),
                       (int)__atomic_load_n(&ps_ignored_full, __ATOMIC_ACQUIRE));
                ps_wait_again();
                return;
            }

            NotifyBox(2500, "R5 Pre-shoot: no full press; deleting up to %d frames",
                      ps_end_file - ps_base_file);
            ps_start_delete(start_file);
            return;
        }
        return;
    }

    if (state == R5_PS_DELETE)
    {
        if (ps_delete_waiting)
        {
            if (__atomic_load_n(&ps_delete_done, __ATOMIC_ACQUIRE)
                && __atomic_load_n(&ps_delete_done_seq, __ATOMIC_ACQUIRE)
                   == ps_delete_expected_seq)
            {
                ps_delete_waiting = 0;
                if (FM_IsThereHandle(ps_delete_handle) == 0)
                    ps_delete_ok++;
                else
                    ps_delete_fail++;
            }
            if (ps_delete_waiting)
            {
                if (ps_elapsed_ms(ps_delete_job_ms)
                    > PS_DEL_CATALOG_TIMEOUT)
                {
                    ps_delete_waiting = 0;
                    ps_delete_fail++;
                    NotifyBox(5000, "R5 Pre-shoot: catalog delete timed out; files left");
                    ps_log("result=ABORT_KEPT reason=catalog_timeout base=%d start=%d end=%d deleted=%d failed=%d\n",
                           ps_base_file, ps_base_file + 1, ps_end_file,
                           ps_delete_ok, ps_delete_fail);
                    ps_wait_again();
                }
                return;
            }
        }

        int checks = 0;
        while (checks < PS_DEL_SCAN_PER_TICK)
        {
            if (ps_delete_kind >= (int)PS_DEL_KIND_COUNT)
            {
                ps_delete_one_xmp();
                ps_delete_num++;
                if (ps_delete_num > ps_end_file)
                {
                    ps_delete_finish();
                    return;
                }
                ps_delete_kind = 0;
                ps_delete_type = 1;
                continue;
            }

            uint32_t drive = 0;
            if (ps_dir[0] == 'A' || ps_dir[0] == 'B')
                drive = (uint32_t)(ps_dir[0] - 'A' + 1);
            int queued = 0;
            if (drive)
            {
                uint32_t handle = (drive << 30)
                    | ((uint32_t)ps_delete_kind << 28)
                    | ((uint32_t)ps_base_folder << 18)
                    | ((uint32_t)ps_delete_num << 4)
                    | (uint32_t)ps_delete_type;
                if (FM_IsThereHandle(handle)
                    && ps_delete_handle_match(handle))
                {
                    if (ps_delete_queue(handle) == 0)
                        queued = 1;
                    else
                        ps_delete_fail++;
                }
            }
            ps_delete_next_handle();
            checks++;
            if (queued)
                return;
        }
        return;
    }

    if (state == R5_PS_MARKER)
    {
        int start_file = ps_base_file + 1;
        uint32_t anchor_shots = __atomic_load_n(&ps_marker_shots, __ATOMIC_ACQUIRE);
        int anchor_file = ps_anchor_file(start_file, ps_end_file,
                                         ps_base_shots, anchor_shots);
        char marker_name[20];

        if (!ps_write_marker(marker_name, sizeof(marker_name),
                             start_file, anchor_file, ps_end_file,
                             ps_base_shots, anchor_shots, ps_end_shots))
        {
            NotifyBox(5000, "R5 Pre-shoot: marker write failed; files kept");
            ps_log("result=ERROR reason=marker_write base=%d end=%d\n",
                   ps_base_file, ps_end_file);
        }
        else
        {
            NotifyBox(5000, "R5 Pre-shoot: saved %d frames (%s)",
                      ps_end_file - ps_base_file, marker_name);
            ps_log("result=SAVED marker=%s base_file=%d start=%d anchor=%d end=%d base_shots=%d anchor_shots=%d end_shots=%d marker_src=%d marker_age_ms=%d ignored_full=%d phys_hook=%d phys_press=%d phys_release=%d\n",
                   marker_name, ps_base_file, start_file, anchor_file, ps_end_file,
                   (int)ps_base_shots, (int)anchor_shots,
                   (int)ps_end_shots,
                   __atomic_load_n(&ps_marker_src, __ATOMIC_ACQUIRE),
                   (int)__atomic_load_n(&ps_marker_age_ms, __ATOMIC_ACQUIRE),
                   (int)__atomic_load_n(&ps_ignored_full, __ATOMIC_ACQUIRE),
                   ps_phys_hook_used,
                   (int)__atomic_load_n(&ps_phys_press_count, __ATOMIC_ACQUIRE),
                   (int)__atomic_load_n(&ps_phys_release_count, __ATOMIC_ACQUIRE));
        }
        ps_wait_again();
    }
}

static void ps_tick_cbr(int unused, void *arg)
{
    (void)unused;
    uint32_t gen = (uint32_t)(uintptr_t)arg;

    if (gen != __atomic_load_n(&ps_generation, __ATOMIC_ACQUIRE))
        return;
    if (ps_get_state() == R5_PS_OFF)
        return;

    ps_step();

    if (gen == __atomic_load_n(&ps_generation, __ATOMIC_ACQUIRE)
        && ps_get_state() != R5_PS_OFF)
    {
        if (CtrlSrv_SetTimerAfter(R5_PS_TICK_MS, ps_tick_cbr,
                                  ps_tick_cbr, arg) & 1)
        {
            ps_phys_sw2_hook_remove();
            if (ps_synth_held)
            {
                r5_preshoot_sw2_off();
                ps_synth_held = 0;
            }
            ps_own_burst = 0;
            __atomic_store_n(&ps_inject_ms, 0u, __ATOMIC_RELEASE);
            ps_set_state(R5_PS_OFF);
            NotifyBox(5000, "R5 Pre-shoot: timer failed; stopped");
        }
    }
}

static int ps_schedule_first_tick(uint32_t gen)
{
    return !(CtrlSrv_SetTimerAfter(R5_PS_TICK_MS, ps_tick_cbr,
                                   ps_tick_cbr,
                                   (void *)(uintptr_t)gen) & 1);
}

static void ps_start_mode(void)
{
    if (ps_get_state() != R5_PS_OFF)
        return;

    ps_wait_release = 0;
    ps_after_release_press = 0;
    ps_synth_held = 0;
    ps_own_burst = 0;
    __atomic_store_n(&ps_inject_ms, 0u, __ATOMIC_RELEASE);
    ps_set_state(R5_PS_WAIT);
    uint32_t gen = __atomic_add_fetch(&ps_generation, 1u, __ATOMIC_ACQ_REL);
    if (!ps_schedule_first_tick(gen))
    {
        ps_set_state(R5_PS_OFF);
        NotifyBox(4000, "R5 Pre-shoot: timer unavailable");
        return;
    }
    NotifyBox(3500, "R5 Pre-shoot ON: half starts; full saves; abort deletes");
}

static void ps_stop_mode(void)
{
    if (ps_get_state() == R5_PS_WAIT)
    {
        ps_set_state(R5_PS_OFF);
        __atomic_add_fetch(&ps_generation, 1u, __ATOMIC_ACQ_REL);
        NotifyBox(2000, "R5 Pre-shoot OFF");
    }
}

static MENU_SELECT_FUNC(ps_menu_select)
{
    (void)priv;
    (void)delta;
    int state = ps_get_state();
    if (state == R5_PS_OFF)
        ps_start_mode();
    else if (state == R5_PS_WAIT)
        ps_stop_mode();
    else
        NotifyBox(2000, "R5 Pre-shoot: busy");
}

static MENU_UPDATE_FUNC(ps_menu_update)
{
    (void)entry;
    int state = ps_get_state();
    if (state == R5_PS_OFF)
        MENU_SET_VALUE("OFF");
    else if (state == R5_PS_WAIT)
        MENU_SET_VALUE("ON");
    else
        MENU_SET_VALUE("BUSY");
}

/* Same four physical shutter commands recorded by the timing probe. */
void r5_preshoot_gui_event(int event)
{
    int state = ps_get_state();
    if (state < R5_PS_START || state > R5_PS_STOP)
        return;
    if (event != BGMT_PRESS_FULLSHUTTER
        && event != BGMT_UNPRESS_FULLSHUTTER)
        return;

    uint32_t inject_ms = __atomic_load_n(&ps_inject_ms, __ATOMIC_ACQUIRE);
    uint32_t age = inject_ms
        ? (uint32_t)get_ms_clock() - inject_ms
        : 0u;
    if (inject_ms && age < R5_PS_FULL_PRESS_GUARD_MS)
    {
        /* Canon sends the same GUI full-press commands for the SW2 edge we
         * injected.  Ignore that echo; only a later real user press is a
         * marker.  Both press and release are guarded so an immediate
         * synthetic release cannot end a POST burst early either. */
        __atomic_add_fetch(&ps_ignored_full, 1u, __ATOMIC_ACQ_REL);
        return;
    }

    if (event == BGMT_PRESS_FULLSHUTTER)
    {
        if (!__atomic_exchange_n(&ps_marker_seen, 1, __ATOMIC_ACQ_REL))
        {
            __atomic_store_n(&ps_marker_shots,
                             (uint32_t)total_shots_count, __ATOMIC_RELEASE);
            __atomic_store_n(&ps_marker_age_ms, age, __ATOMIC_RELEASE);
            __atomic_store_n(&ps_marker_src, 1, __ATOMIC_RELEASE);
        }
    }
    else if (event == BGMT_UNPRESS_FULLSHUTTER)
    {
        /* Never turn a release into a marker.  Releasing the synthetic SW2
         * at the end of a pure half-press is reported by Canon as a GUI full
         * release; using that as a fallback marked every abort as saved
         * (v0.4.1 log: marker_src=2, marker_age_ms=1154). */
        __atomic_store_n(&ps_release_seen, 1, __ATOMIC_RELEASE);
    }
}

static struct menu_entry r5_ps_menus[] = {
    {
        .name = "R5 Pre-shoot",
        .select = ps_menu_select,
        .update = ps_menu_update,
        .icon_type = IT_ACTION,
        .help = "ON: half-press starts a burst; full-press writes a marker and keeps the frames; releasing half without full-press deletes only this attempt's new files after the camera is idle. H+ (or H) and AF-ON/MF recommended.",
    },
};

static void ps_init(void *unused)
{
    (void)unused;
    menu_add("Shoot", r5_ps_menus, COUNT(r5_ps_menus));
}

INIT_FUNC("r5_preshoot", ps_init);

#endif /* FEATURE_R5_PRESHOOT */
