/* R5 persisted diagnostics.
 *
 * Release builds use the no-op stub at the bottom and never touch the card.
 * A diagnostic build defines FEATURE_R5_DIAG_LOG: every r5diag_log() call is
 * appended to ML/LOGS/R5DIAG.TXT and a low-rate task records a heartbeat with
 * the free memory, task count and relevant camera/GUI state.  Each line is
 * flushed by closing the file, so a later hang or battery pull keeps the
 * output written before it.
 */

#include "r5diag.h"
#include "config-defines.h"   /* platform features, incl. FEATURE_R5_DIAG_LOG */

#ifdef FEATURE_R5_DIAG_LOG

#include "config.h"
#include "dryos.h"
#include "fio-ml.h"
#include "lens.h"
#include "lut_shelf.h"
#include "mem.h"
#include "menu.h"
#include "propvalues.h"
#include "tasks.h"
#include "version.h"
#include "zebra.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define R5DIAG_FILE         "ML/LOGS/R5DIAG.TXT"
#define R5DIAG_MAX_FILE     (2u * 1024u * 1024u)
#define R5DIAG_MAX_LINES    20000u
#define R5DIAG_HEARTBEAT_MS 10000

/* Runtime switch in Debug > R5 diagnostic log.  Off by default: no card
 * writes and no heartbeat/freeze-dump activity until enabled. */
static CONFIG_INT("r5diag.log", r5diag_enabled, 0);

#ifdef CONFIG_XIMR_IN_CTRLSRV
extern volatile unsigned int r5_ximr_done_count;
extern volatile unsigned int r5_ximr_block_deferred_count;
extern volatile unsigned int r5_ximr_block_refresh_off_count;
extern volatile unsigned int r5_ximr_block_osdvram_count;
extern volatile unsigned int r5_ximr_sem_timeout_count;
extern volatile unsigned int r5_ximr_timer_fail_count;
#endif

static volatile int r5diag_busy;
static volatile unsigned int r5diag_lines;
static int r5diag_checked_size;

int r5diag_is_enabled(void)
{
    return r5diag_enabled;
}

#undef r5diag_log
void r5diag_log(const char * fmt, ...)
{
    if (!r5diag_enabled)
        return;

    /* Logging from a callback must not run concurrently with logging from a
     * preempted task.  Dropping one line is preferable to corrupting a file
     * operation.  The RAM counter also bounds one boot's output. */
    uint32_t old = cli();
    if (r5diag_busy || r5diag_lines >= R5DIAG_MAX_LINES)
    {
        sei(old);
        return;
    }
    r5diag_busy = 1;
    r5diag_lines++;
    sei(old);

    if (!r5diag_checked_size)
    {
        r5diag_checked_size = 1;
        uint32_t size = 0;
        if (FIO_GetFileSize(R5DIAG_FILE, &size) == 0 && size > R5DIAG_MAX_FILE)
            FIO_RemoveFile(R5DIAG_FILE);
    }

    char text[256];
    int ms = get_ms_clock();
    int n = snprintf(text, sizeof(text), "%d ms ", ms);
    if (n < 0) n = 0;
    if (n > (int) sizeof(text) - 1) n = (int) sizeof(text) - 1;

    va_list ap;
    va_start(ap, fmt);
    int m = vsnprintf(text + n, sizeof(text) - (size_t)n, fmt, ap);
    va_end(ap);
    if (m < 0) m = 0;
    if (n + m > (int) sizeof(text) - 2) m = (int) sizeof(text) - 2 - n;
    text[n + m] = '\n';
    text[n + m + 1] = 0;

    FILE * f = FIO_CreateFileOrAppend(R5DIAG_FILE);
    if (f)
    {
        FIO_WriteFile(f, text, (size_t)(n + m + 1));
        FIO_CloseFile(f);
    }

    old = cli();
    r5diag_busy = 0;
    sei(old);
}

/* Low-rate liveness and memory record.  State changes are written immediately;
 * otherwise the current state is written once every 10 seconds. */
static void r5diag_hb_task(void * unused)
{
    (void) unused;

    int last_lv = -1, last_gui = -1, last_gmode = -1, last_disp = -1;
    int last_menu = -1, last_draw = -1, last_shoot = -1, last_lowres = -1;
    int last_lvdm = -1, last_lvraw = -1, last_apoff = -1, last_idle = -1;
    int last_lut = -1, last_lut_open = -1;
    uint32_t last_hb = 0;
#ifdef CONFIG_XIMR_IN_CTRLSRV
    unsigned int last_x_defer = 0, last_x_off = 0;
    unsigned int last_x_osd = 0, last_x_sem = 0, last_x_fail = 0;
    int ximr_seen = 0;
#endif
    int was_enabled = 0;

    TASK_LOOP
    {
        if (!r5diag_enabled)
        {
            was_enabled = 0;
            last_lv = last_gui = last_gmode = last_disp = -1;
            last_menu = last_draw = last_shoot = last_lowres = -1;
            last_lvdm = last_lvraw = last_apoff = last_idle = -1;
            last_lut = last_lut_open = -1;
            last_hb = 0;
            msleep(500);
            continue;
        }
        if (!was_enabled)
        {
            was_enabled = 1;
            r5diag_log("=== r5diag enabled: %s / %s / %s ===",
                       build_version, build_id, build_date);
        }

        int now_lv = lv;
        int now_gui = gui_state;
        int now_gmode = CURRENT_GUI_MODE;
        int now_disp = DISPLAY_IS_ON ? 1 : 0;
        int now_menu = gui_menu_shown() ? 1 : 0;
        int now_draw = get_global_draw();
        int now_shoot = shooting_mode;
        int now_lowres = LV_LOW_RES_SETTING;
        int now_lvdm = lv_disp_mode;
        int now_lvraw = LV_OVERLAYS_MODE;
        int now_apoff = auto_power_off_time;
        int now_job = job_state_ready_to_take_pic();
        int now_idle = liveview_display_idle();
        int now_lut = lut_shelf_loaded_id();
        int now_lut_open = lut_shelf_is_open() ? 1 : 0;
        uint32_t now = get_ms_clock();

#ifdef CONFIG_XIMR_IN_CTRLSRV
        unsigned int x_done = r5_ximr_done_count;
        unsigned int x_defer = r5_ximr_block_deferred_count;
        unsigned int x_off = r5_ximr_block_refresh_off_count;
        unsigned int x_osd = r5_ximr_block_osdvram_count;
        unsigned int x_sem = r5_ximr_sem_timeout_count;
        unsigned int x_fail = r5_ximr_timer_fail_count;
        int x_changed = x_defer != last_x_defer || x_off != last_x_off
                     || x_osd != last_x_osd || x_sem != last_x_sem
                     || x_fail != last_x_fail;
        if (x_changed)
        {
            r5diag_log("ximr: done=%d defer=%d off=%d osd=%d sem=%d timerfail=%d",
                       (int) x_done, (int) x_defer, (int) x_off, (int) x_osd,
                       (int) x_sem, (int) x_fail);
            last_x_defer = x_defer;
            last_x_off = x_off;
            last_x_osd = x_osd;
            last_x_sem = x_sem;
            last_x_fail = x_fail;
            ximr_seen = 1;
        }
        else if (!ximr_seen && x_done)
        {
            r5diag_log("ximr: ctrlsrv path active (done=%d)", (int) x_done);
            ximr_seen = 1;
        }
#endif

        int changed = now_lv != last_lv || now_gui != last_gui
                   || now_gmode != last_gmode
                   || now_disp != last_disp || now_menu != last_menu
                   || now_draw != last_draw || now_shoot != last_shoot
                   || now_lowres != last_lowres || now_lvdm != last_lvdm
                   || now_lvraw != last_lvraw || now_apoff != last_apoff
                   || now_idle != last_idle
                   || now_lut != last_lut || now_lut_open != last_lut_open;

        if (changed || !last_hb || (int)(now - last_hb) >= R5DIAG_HEARTBEAT_MS)
        {
            last_hb = now;
            r5diag_log("hb%s: mem=%d alloc=%d tasks=%d lv=%d gui=%d disp=%d "
                       "menu=%d draw=%d shoot=%d lowres=%d lvdm=%d lvraw=%d "
                       "gmode=%d apoff=%d job=%d idle=%d lut=%d lutopen=%d",
                       changed ? " chg" : "",
                       GetFreeMemForMalloc(), GetFreeMemForAllocateMemory(),
                       task_count(), now_lv, now_gui, now_disp, now_menu,
                       now_draw, now_shoot, now_lowres, now_lvdm, now_lvraw,
                       now_gmode, now_apoff, now_job, now_idle,
                       now_lut, now_lut_open);
            last_lv = now_lv;
            last_gui = now_gui;
            last_gmode = now_gmode;
            last_disp = now_disp;
            last_menu = now_menu;
            last_draw = now_draw;
            last_shoot = now_shoot;
            last_lowres = now_lowres;
            last_lvdm = now_lvdm;
            last_lvraw = now_lvraw;
            last_apoff = now_apoff;
            last_idle = now_idle;
            last_lut = now_lut;
            last_lut_open = now_lut_open;
        }
        msleep(500);
    }
}

TASK_CREATE("r5diag_hb", r5diag_hb_task, 0, 0x1f, 0x1000);

static struct menu_entry r5diag_menus[] = {
    {
        .name = "R5 诊断日志",
        .priv = &r5diag_enabled,
        .max = 1,
        .help = "写入 R5 诊断日志；能复现卡死时打开。",
        .help2 = "默认关闭；日志写到 ML/LOGS。",
    },
};

static void r5diag_menu_init(void * unused)
{
    (void) unused;
    menu_add("Debug", r5diag_menus, COUNT(r5diag_menus));
}

INIT_FUNC("r5diag", r5diag_menu_init);

#else

#include <stddef.h>

#undef r5diag_log
void r5diag_log(const char * fmt, ...)
{
    (void) fmt;
}

#endif
