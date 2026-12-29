/** \file
 * Focus control.
 *
 * Support focus stacking and other focus controls.
 * \todo Figure out how to really tell if a focus event is over.  The
 * property PROP_LV_FOCUS_DONE doesn't seem to really indicate that it
 * is safe to send another one.
 */
#include "dryos.h"
#include "focus.h"
#include "menu.h"
#include "bmp.h"
#include "lens.h"
#include "config.h"
#include "ptp.h"
#include "beep.h"
#include "zebra.h"
#include "shoot.h"
#include "math.h"
#include "lvinfo.h"

#ifdef CONFIG_R5_221
#include "propvalues.h"
#include "r5diag.h"
extern volatile uint16_t r5_lens_dyn_near;
extern volatile uint16_t r5_lens_dyn_far;
extern int r5_focus_last_signed_steps;
#endif

#ifdef FEATURE_LCD_SENSOR_SHORTCUTS
#include "lcdsensor.h"
#endif

static CONFIG_INT( "dof.info.display", dof_info_display_lv, 0);

static CONFIG_INT( "dof.info.formula", dof_info_formula, 0);
#define DOF_FORMULA_SIMPLE 0
#define DOF_FORMULA_DIFFRACTION_AWARE 1

#ifdef CONFIG_FULLFRAME
static CONFIG_INT( "dof.info.coc.ff", dof_info_coc, 29);
#else
static CONFIG_INT( "dof.info.coc.apsc", dof_info_coc, 19);
#endif

static void trap_focus_toggle_from_af_dlg();
extern int trap_focus;
void lens_focus_enqueue_step(int dir);

static int override_zoom_buttons; // while focus menu is active and rack focus items are selected

static int focus_rack_auto_record = 0;
static int focus_rack_enable_delay = 1;

int should_override_zoom_buttons()
{
    return (override_zoom_buttons && !is_manual_focus() && lv);// && get_menu_advanced_mode());
}

void reset_override_zoom_buttons()
{
    override_zoom_buttons = 0;
}

static CONFIG_INT( "focus.stepsize", lens_focus_stepsize, 2 );
static CONFIG_INT( "focus.delay.ms10", lens_focus_delay, 1 );
static CONFIG_INT( "focus.wait", lens_focus_waitflag, 1 );
static CONFIG_INT( "focus.rack.delay", focus_rack_delay, 2);
static CONFIG_INT( "focus.flash.delay", focus_flash_delay, 0);

// all focus commands from this module are done with the configured step size and delay
int LensFocus(int num_steps)
{
    return lens_focus(num_steps, lens_focus_stepsize, lens_focus_waitflag, lens_focus_delay*10);
}

int LensFocus2(int num_steps, int step_size)
{
    return lens_focus(num_steps, step_size, lens_focus_waitflag, lens_focus_delay*10);
}

static int focus_stack_enabled = 0;
//~ CONFIG_INT( "focus.stack", focus_stack_enabled, 0);

static CONFIG_INT( "focus.bracket.step",   focus_stack_steps_per_picture, 5 );
static CONFIG_INT( "focus.bracket.front",  focus_bracket_front, 0 );
static CONFIG_INT( "focus.bracket.behind",  focus_bracket_behind, 0 );
//~ CONFIG_INT( "focus.bracket.dir",  focus_bracket_dir, 0 );

#define FOCUS_BRACKET_COUNT (focus_bracket_front + focus_bracket_behind + 1)

static CONFIG_INT( "focus.follow", follow_focus, 0 );
static CONFIG_INT( "focus.follow.mode", follow_focus_mode, 0 ); // 0=arrows, 1=LCD sensor
static CONFIG_INT( "focus.follow.rev.h", follow_focus_reverse_h, 0); // for left/right buttons
static CONFIG_INT( "focus.follow.rev.v", follow_focus_reverse_v, 0); // for up/down buttons

static int focus_dir;
//~ int get_focus_dir() { return focus_dir; }
int is_follow_focus_active() 
{
#ifdef FEATURE_FOLLOW_FOCUS
    if (!follow_focus) return 0;
    if (!lv) return 0;
    if (is_manual_focus()) return 0;
    if (is_continuous_af()) return 0;
    if (!liveview_display_idle()) return 0;
    if (gui_menu_shown()) return 0;
#ifdef FEATURE_LCD_SENSOR_SHORTCUTS
    if (display_sensor && get_lcd_sensor_shortcuts() && follow_focus_mode==0) return 0;
#endif
    if (get_halfshutter_pressed()) return 0;
    return 1;
#else
    return 0;
#endif
}

int get_follow_focus_mode()
{
    #ifdef CONFIG_LCD_SENSOR
    return follow_focus_mode;
    #else
    return 0; // no LCD sensor, use arrows only
    #endif
}


int get_follow_focus_dir_v() { return follow_focus_reverse_v ? -1 : 1; }
int get_follow_focus_dir_h() { return follow_focus_reverse_h ? -1 : 1; }

/**
 * Compute the depth of field, accounting for diffraction.
 *
 * See:
 *      The INs and OUTs of FOCUS: An Alternative Way to Estimate Depth-of-Field and Sharpness in the Photographic Image 
 *      by
 *      Harold M. Merklinger - Page 15 
 * 
 *      Note the equations used in the above are referenced to the lens princpal of the lens, ie about a focal length difference
 *      which is important for macro work
 *
 * Assumes a 'generic' FF or Crop sensor, ie pixel density
 *
 * Makes the reasonable assumption that pupillary ratio can be ignored, ie use symmetric lens equations,
 * as this only introduces a very small correction for non-macro imaging (hence what follows does
 * not apply for close in macro where dof is around a (few) mm), ie approx 2NC(1+M/p)/M^2,
 * where N = aperture, c = blur dia (ie coc), M = magnification and p = pupillary ratio.
 *
 * Hint: best to use cm in ML, rather than ft, ie more refined feedback
 *
 */

void focus_calc_dof()
{
    // Total (defocus + diffraction) blur dia in microns
    uint64_t        coc = dof_info_coc * 10; //User CoC in tenths of a micron

    const uint64_t  fl = lens_info.focal_len; // already in mm
    const unsigned  focus_dist = lens_info.focus_dist; // in cm; 0xFFFF = infinity
    const uint64_t  fd = focus_dist * 10 - fl; // convert focus relative to approx principal plane, ie not sensor
    
    // If we have no aperture value then we can't compute any of this
    // Also not all lenses report the focus length or distance
    if (fl == 0 || lens_info.aperture == 0 || fd == 0)
    {
        lens_info.dof_near      = 0;
        lens_info.dof_far       = 0;
        lens_info.hyperfocal    = 0;
        return;
    }

    // Estimate diffraction
    const uint64_t  freq = 550; // mid vis diffraction freq in nm (use 850 if IR)
    const uint64_t  diff = (244*freq*lens_info.aperture)/100000; // Diffraction blur at infinity in tenths of a micron

    int dof_flags = 0;

    if (dof_info_formula == DOF_FORMULA_DIFFRACTION_AWARE)
    {
        // Test if large aperture diffraction limit reached 
        if (diff >= coc)
        {
            // note: in this case, DOF near and far will collapse to focus distance
            dof_flags |= DOF_DIFFRACTION_LIMIT_REACHED;
            coc = 0;
        }
        else
        {
            // calculate defocus only blur in microns
            const uint64_t sq = (coc*coc - diff*diff);
            coc = (int) sqrtf(sq); // Defocus only blur in tenths of a micron
        }
    }

    const uint64_t        fl2 = fl * fl;

    // Calculate hyperfocal distance H 
    const uint64_t H = coc ? fl + ((100000 * fl2) / (lens_info.aperture * coc)) : 1000 * 1000; // H referenced to the lens principal plane
    lens_info.hyperfocal = H + fl; // in mm referenced to the sensor
  
    // Calculate near and far dofs
    if (focus_dist == 0xFFFF)
    {
        // focused at infinity: the limits of the formulas below for fd -> infinity
        lens_info.dof_near = lens_info.hyperfocal;
        lens_info.dof_far = 1000 * 1000; // infinity
    }
    else
    {
        lens_info.dof_near = fl + (fd*H-fl2)/(H+fd-2*fl); // in mm relative to the sensor plane
        if( fd >= H )
        {
            lens_info.dof_far = 1000 * 1000; // infinity
        }
        else
        {
            /* the result may exceed the int32_t range */
            uint64_t dof_far = fl + (fd*H - 2*fl*fd + fl2)/(H-fd); // in mm relative to the sensor plane
            lens_info.dof_far = MIN(dof_far, 1000 * 1000);
        }
    }

    // update DOF flags
    lens_info.dof_flags = dof_flags;
    
    // make sure we have nonzero DOF values, so they are always displayed
    lens_info.dof_near = MAX(lens_info.dof_near, 1);
    lens_info.dof_far = MAX(lens_info.dof_far, 1);

    lens_info.dof_diffraction_blur = (int) diff/10; //Return to microns
}

LVINFO_UPDATE_FUNC(focus_dist_update)
{
    LVINFO_BUFFER(16);
    
    if(lens_info.focus_dist)
    {
        snprintf(buffer, sizeof(buffer), "%s", lens_format_dist( lens_info.focus_dist * 10 ));
        
        if (dof_info_display_lv && lens_info.dof_far && lens_info.dof_near)
        {
            /* do not center it, because it may overlap with the histogram */
            int x = item->x + item->width/2 - 25;

            /* display it above the bottom bar */
            /* caveat: in some cases, the top bar may be right above the bottom bar */
            int y = item->y;
            int top_bar_pos = get_ml_topbar_pos();
            if (top_bar_pos > y - 70) y = top_bar_pos;
            
            static int prev_x = 0;
            static int prev_y = 0;
            
            if (x != prev_x || y != prev_y)
            {
                /* erase when graphic changes position. */
                bmp_fill(COLOR_EMPTY, prev_x-70, prev_y-36, 140, 26);
                prev_x = x;
                prev_y = y;
            }
            
            int fg = lens_info.dof_flags ? COLOR_RED : COLOR_WHITE;
            bmp_fill(COLOR_BG, x-70, y-36, 140, 26);
            bmp_printf(FONT(FONT_MED, fg, COLOR_BG) | FONT_ALIGN_RIGHT, x-8, y-33, "%s", lens_format_dist(lens_info.dof_near));
            bmp_printf(FONT(FONT_MED, fg, COLOR_BG), x+8, y-33, "%s", lens_format_dist(lens_info.dof_far));
            bmp_fill(fg, x, y-32, 1, 19);
        }
    }
}

static void
display_lens_hyperfocal()
{
    unsigned        menu_font = MENU_FONT;
    unsigned        font = FONT(FONT_MED, FONT_FG(menu_font), FONT_BG(menu_font));
    unsigned        height = fontspec_height( font );

    int x = 10;
    int y = 328;

    y += 10;
    y += height;

    if (!lens_info.lens_exists)
    {
        y += height;
        bmp_printf( font, x, y,
            "Lens: manual (without chip)."
        );
        return;
    }

    bmp_printf( font, x, y,
        "Lens: %s, %dmm f/%d.%d",
        lens_info.name,
        lens_info.focal_len, 
        lens_info.aperture / 10,
        lens_info.aperture % 10
    );

    if (!lens_info.focus_dist)
    {
        y += height;
        bmp_printf( font, x, y,
            "Your lens does not report focus distance."
        );
        return;
    }

    y += height;

    bmp_printf( font, x, y,
        "Focus dist: %s",
        lens_info.focus_dist == 0xFFFF
                        ? " Infty"
                        : lens_format_dist( lens_info.focus_dist * 10 )
    );

    y += height;
    bmp_printf( font, x, y,
        "Hyperfocal: %s",
        lens_format_dist( lens_info.hyperfocal )
    );

    x += 280;
    y -= height;
    bmp_printf( font, x, y,
        "DOF Near:   %s",
        lens_format_dist( lens_info.dof_near )
    );

    y += height;
    bmp_printf( font, x, y,
        "DOF Far:    %s",
        lens_info.dof_far >= 1000*1000
            ? " Infty"
            : lens_format_dist( lens_info.dof_far )
    );

    x = 700;
    y -= 2 * height;

    y += height;
    int fg = lens_info.dof_flags & DOF_DIFFRACTION_LIMIT_REACHED ? COLOR_YELLOW : COLOR_WHITE;
    bmp_printf( FONT(font,fg,COLOR_BLACK) | FONT_ALIGN_RIGHT, x, y, 
        "Diffraction\n"
        "blur: %d"SYM_MICRO"m",
        lens_info.dof_diffraction_blur
    );
}

static MENU_UPDATE_FUNC(dof_info_update)
{
    if (info->can_custom_draw)
    {
        display_lens_hyperfocal();
    }
}

static MENU_UPDATE_FUNC(dof_info_coc_update)
{
    MENU_SET_VALUE("%d " SYM_MICRO"m", MENU_CURRENT_VALUE);
}

static void wait_notify(int seconds, char* msg)
{
    wait_till_next_second();
    for (int i = 0; i < seconds; i++)
    {
        NotifyBox(2000, "%s: %d...", msg, seconds - i);
        wait_till_next_second();
    }
}

#ifdef FEATURE_FOCUS_STACKING

static int fstack_zoom = 1;

static int focus_stack_should_stop = 0;
static int focus_stack_check_stop()
{
    if (gui_menu_shown()) focus_stack_should_stop = 1;
    if (CURRENT_GUI_MODE == 2) focus_stack_should_stop = 1; // Canon menu open
    return focus_stack_should_stop;
}

static void focus_stack_ensure_preconditions()
{
    while (lens_info.job_state) msleep(100);
    if (!lv)
    {
        while (!lv)
        {
            focus_stack_check_stop();
            exit_play_qr_mode();
            focus_stack_check_stop();
            if (!lv) force_liveview();
            if (lv) break;
            NotifyBoxHide();
            NotifyBox(2000, "Please switch to LiveView");
            msleep(200);
        }
        msleep(200);
    }

    if (is_movie_mode())
    {
        #ifdef CONFIG_5D2
            set_expsim(1);
        #else
            while (is_movie_mode())
            {
                NotifyBox(2000, "Please switch to photo mode");
                msleep(2000);
            }
        #endif
    }
    
    while (is_manual_focus())
    {
        NotifyBoxHide();
        NotifyBox(2000, "Please enable autofocus");
        msleep(2000);
    }
    
    msleep(300);

    if (fstack_zoom > 1) set_lv_zoom(fstack_zoom);
}

static void
focus_stack(
    int count,
    int num_steps,
    int skip_frame, // skip first frame for stack or original frame for bracket
    int pre_focus,  // zoom to start position and then only go in one direction
    int is_bracket  // perform dumb bracketing if no range is set via follow focus
)
{
    focus_stack_should_stop = 0;
    
    int delay = 0;
    if (drive_mode == DRIVE_SELFTIMER_2SEC) delay = 2;
    else if (drive_mode == DRIVE_SELFTIMER_REMOTE) delay = 10;
    
    if (focus_rack_delay && focus_rack_enable_delay) delay += focus_rack_delay;
    if (delay) wait_notify(delay, "Focus stack");
    
    if (focus_stack_check_stop()) return;

    NotifyBox(1000, "Focus stack: %dx%d", count, ABS(num_steps) );
    msleep(1000);
#if defined(CONFIG_R5_221)
    r5diag_log("stack: start count=%d steps=%d skip=%d pre=%d pos=%d dist=%d near=%d far=%d",
               count, num_steps, skip_frame, pre_focus, lens_info.focus_pos,
               lens_info.focus_dist, r5_lens_dyn_near, r5_lens_dyn_far);
#endif
    
    int prev_drive_mode = set_drive_single();
    
    int f0 = hdr_script_get_first_file_number(skip_frame);
    fstack_zoom = lv_dispsize; // if we start the focus stack zoomed in, keep this zoom level throughout the operation
    
    int focus_moved_total = 0;

    if (pre_focus) {
        NotifyBox(1000, "Pre-focusing %d steps...", ABS(num_steps*pre_focus) );
        focus_stack_ensure_preconditions();
        if (LensFocus(-num_steps*pre_focus) == 0) { beep(); return; }
#if defined(CONFIG_R5_221)
        focus_moved_total += r5_focus_last_signed_steps;
#else
        focus_moved_total -= (num_steps*pre_focus);
#endif
    }

    int i, real_steps;
    for( i=0 ; i < count ; i++ )
    {
        if (focus_stack_check_stop()) break;
        
        NotifyBox(1000, "Focus stack: %d of %d", i+1, count );
        
        focus_stack_ensure_preconditions();
        if (focus_stack_check_stop()) break;

        if (gui_menu_shown() || CURRENT_GUI_MODE == 2) break; // menu open? stop here

        if (!(
            (!is_bracket && skip_frame && (i == 0)) ||              // first frame in SNAP-stack
            (is_bracket && (skip_frame == 1) && (i == 0)) ||        // first frame in SNAP-bracket
            (is_bracket && (skip_frame == count) && (i == count-1)) // last frame in SNAP-bracket
        )) 
        {
            hdr_shot(0,1);
            msleep(300);
        }
       
        if( count-1 == i )
            break;

        focus_stack_ensure_preconditions();
        if (focus_stack_check_stop()) break;

        // skip orginal frame on SNAP-bracket (but dont double-focus if last frame)
        if (is_bracket && skip_frame && (skip_frame == i+2) && (skip_frame != count)) {
            real_steps = num_steps*2;
            i++;
        } else {
            real_steps = num_steps;
        }
        
        NotifyBox(1000, "Focusing %d steps...", ABS(real_steps)); msleep(500);
        if (LensFocus(real_steps) == 0)
            break;
#if defined(CONFIG_R5_221)
        focus_moved_total += r5_focus_last_signed_steps;
#else
        focus_moved_total += real_steps;
#endif

        if (focus_flash_delay) wait_notify(focus_flash_delay, "Delaying...");
    }

    msleep(1000);
    NotifyBoxHide();

    // Restore to the starting focus position
    if (focus_moved_total) {
        NotifyBox(1000, "Reversing %d steps...", ABS(focus_moved_total)); msleep(500);
        focus_stack_ensure_preconditions();
        LensFocus(-focus_moved_total); 
        NotifyBoxHide();
    }
#if defined(CONFIG_R5_221)
    r5diag_log("stack: end index=%d moved=%d pos=%d dist=%d near=%d far=%d",
               i, focus_moved_total, lens_info.focus_pos, lens_info.focus_dist,
               r5_lens_dyn_near, r5_lens_dyn_far);
#endif
    
    if (i >= count-1)
    {
        if (beep_enabled) beep_custom(300,1000,false);
        NotifyBox(2000, "Focus stack done!" );
        msleep(1000);
        hdr_create_script(f0, 1); 
    } else {
        if (beep_enabled) beep_custom(300,250,false);
        NotifyBox(2000, "Focus stack not completed");
    }
    
    if (prev_drive_mode != -1)
        lens_set_drivemode(prev_drive_mode);
}
#endif

static struct semaphore * focus_task_sem;
static int focus_task_dir_n_speedx;
static int focus_task_delta;
static int focus_rack_delta;

int is_focus_stack_enabled() { return focus_stack_enabled && (FOCUS_BRACKET_COUNT-1); }

#ifdef FEATURE_FOCUS_STACKING

// will be called from shoot_task
void focus_stack_run(int skip_frame)
{
    int focus_bracket_sign = -1;
    if (skip_frame) skip_frame = focus_bracket_front+1; // skip original picture instead of first
    //~ if (focus_bracket_dir == 1) focus_bracket_sign = 1; // reverse movement direction
    focus_stack( FOCUS_BRACKET_COUNT, focus_bracket_sign*focus_stack_steps_per_picture, skip_frame, focus_bracket_front, true);
}

#if defined(CONFIG_R5_221)
static int focus_stack_trigger_pending;
static int focus_stack_trigger_time;

/* R5 fix: do not create a new task for the stack trigger. With a
 * CFexpress card inserted, run_in_separate_task() -> task_create hangs
 * the camera right after the menu action (Err70 or freeze). Queue the
 * request from the menu action and run it from the existing shoot_task
 * loop after the menu has closed and 1 s has passed. */
void focus_stack_trigger_poll(void)
{
    if (!focus_stack_trigger_pending) return;
    if (gui_menu_shown()) return;
    if (get_ms_clock() - focus_stack_trigger_time < 1000) return;
    focus_stack_trigger_pending = 0;
    if (!(FOCUS_BRACKET_COUNT-1)) { beep(); return; }
    r5diag_log("stack: trigger start");
    focus_stack_enabled = 1;
    focus_stack_run(0);
    focus_stack_enabled = 0;
}

static void focus_stack_trigger_from_menu(void* priv, int delta)
{
    gui_stop_menu();
    focus_stack_trigger_time = get_ms_clock();
    focus_stack_trigger_pending = 1;
    r5diag_log("stack: trigger queued");
}
#else
static void focus_stack_trigger_from_menu_work()
{
    if (!(FOCUS_BRACKET_COUNT-1)) { beep(); return; }
    msleep(1000);
    focus_stack_enabled = 1;
    schedule_remote_shot();
    msleep(1000);
    focus_stack_enabled = 0;
}

static void focus_stack_trigger_from_menu(void* priv, int delta)
{
    run_in_separate_task(focus_stack_trigger_from_menu_work, 0);
}
#endif
#endif

int is_rack_focus_enabled() { return focus_task_delta ? 1 : 0; }

static MENU_UPDATE_FUNC(focus_show_a)
{
    if (entry->selected) override_zoom_buttons = 1;
    
    MENU_SET_VALUE(
        "%s%d %s",
        focus_task_delta > 0 ? "+" : 
        focus_task_delta < 0 ? "-" : "",
        ABS(focus_task_delta),
        focus_task_delta ? "steps from here" : "(here)"
    );
    MENU_SET_ICON(MNI_BOOL(focus_task_delta), 0);
    MENU_SET_ENABLED(focus_task_delta);
}

static MENU_UPDATE_FUNC(rack_focus_print)
{
#ifdef FEATURE_LCD_SENSOR_REMOTE
    extern int lcd_release_running;
    if (lcd_release_running && lcd_release_running < 3 && RECORDING)
        MENU_APPEND_VALUE(" (also w. LCD sensor)");
#endif
    MENU_SET_ENABLED(0);
}


static void
focus_reset_a( void * priv, int delta )
{
    if (menu_active_but_hidden()) menu_disable_lv_transparent_mode();
    else if (focus_task_delta) focus_task_delta = 0;
    else menu_enable_lv_transparent_mode();
}


static void
focus_toggle( void * priv )
{
    if (focus_rack_delta) return; // another rack focus operation in progress
    menu_enable_lv_transparent_mode();
    focus_task_delta = -focus_task_delta;
    focus_rack_delta = focus_task_delta;
    give_semaphore( focus_task_sem );
}

// called from shortcut keys (MENU/PLAY) and from LCD remote shot
void
rack_focus_start_now( void * priv, int delta )
{
    focus_rack_auto_record = 0;
    focus_rack_enable_delay = 0;
    focus_toggle(priv);
}

static void
rack_focus_start_auto_record( void * priv, int delta )
{
    focus_rack_auto_record = 1;
    focus_rack_enable_delay = 1;
    focus_toggle(priv);
}

static void
rack_focus_start_delayed( void * priv, int delta )
{
    if (delta < 0)
    {
        if (is_movie_mode())
            rack_focus_start_auto_record(priv, delta);
        else
            NotifyBox(2000, "Please switch to Movie mode.");
        return;
    }
    focus_rack_auto_record = 0;
    focus_rack_enable_delay = 1;
    focus_toggle(priv);
}

static MENU_UPDATE_FUNC(focus_stack_update)
{
    if (FOCUS_BRACKET_COUNT <= 1)
    {
        MENU_SET_WARNING(MENU_WARN_NOT_WORKING, "Focus stacking not configured.");
    }
    else
    {
        MENU_SET_VALUE(
            "(%d pics)",
            FOCUS_BRACKET_COUNT
        );
    }
}

static MENU_SELECT_FUNC(focus_stack_copy_rack_focus_settings)
{
    int num = ABS(focus_task_delta) / focus_stack_steps_per_picture;
    if (focus_stack_steps_per_picture * num < ABS(focus_task_delta)) // still something left? take another pic
        num++;
    
    if (focus_task_delta < 0)
    {
        focus_bracket_front = num;
        focus_bracket_behind = 0;
    }
    else if (focus_task_delta > 0)
    {
        focus_bracket_front = 0;
        focus_bracket_behind = num;
    }
    else focus_bracket_front = focus_bracket_behind = 0;
}

void
lens_focus_start(
    int     dir
)
{
    if( dir == 0 )
        focus_task_dir_n_speedx = focus_dir ? 1 : -1;
    else
        focus_task_dir_n_speedx = dir; // this includes the focus speed multiplier (1 = FF+, 2 = FF++)

    give_semaphore( focus_task_sem );
}

static int queued_focus_steps = 0;
void lens_focus_enqueue_step(int dir)
{
    queued_focus_steps += ABS(dir);
    lens_focus_start(SGN(dir));
}


void
lens_focus_stop( void )
{
    focus_task_dir_n_speedx = 0;
}

static void
rack_focus(
    int     speed,
    int     delta
)
{
    DebugMsg( DM_MAGIC, 3,
        "%s: speed=%d delta=%d",
        __func__,
        speed,
        delta
    );

    if( speed <= 0 )
        speed = 1;

    int     speed_cmd = speed;

    // If we are moving closer, invert the speed command
    if( delta < 0 )
    {
        speed_cmd = -speed;
        delta = -delta;
    }

    speed_cmd = speed_cmd > 0 ? 1 : -1;

    while( delta )
    {
        delta --;

        //~ bmp_printf(FONT_LARGE, os.x0 + 50, os.y0 + 50, "Rack Focus: %d%% ", ABS(delta0 - delta) * 100 / ABS(delta0));
        
        if (LensFocus( speed_cmd ) == 0) break;
        //~ gui_hide_menu( 10 );
    }
}

static void rack_focus_wait()
{
    if (focus_rack_delay && focus_rack_enable_delay)
    {
        wait_notify(focus_rack_delay, "Rack Focus");
    }
}

static void
focus_task( void* unused )
{
    TASK_LOOP
    {
        int err = take_semaphore( focus_task_sem, 500 );
        if (err) continue;
        
        while (lens_info.job_state) msleep(100);

        if( focus_rack_delta )
        {

            //~ gui_hide_menu(50);
            int movie_started_by_ml = 0;
            if (focus_rack_auto_record)
            {
                gui_stop_menu();
                NotifyBox(2000, "Rack Focus: REC Start");
                ensure_movie_mode();
                if (NOT_RECORDING)
                {
                    movie_started_by_ml = 1;
                    movie_start();
                }
            }
            
            rack_focus_wait();
            //~ gui_hide_menu( 10 );
            rack_focus(
                lens_focus_stepsize,
                focus_rack_delta
            );

            focus_rack_delta = 0;

            if (movie_started_by_ml)
            {
                rack_focus_wait();
                NotifyBox(2000, "Rack Focus: REC Stop");
                movie_end();
            }

            continue;
        }

        while( focus_task_dir_n_speedx )
        {
            int f = focus_task_dir_n_speedx; // avoids race condition, as focus_task_dir_n_speedx may be changed from other tasks
            if (LensFocus2(1, f * lens_focus_stepsize) == 0) 
            {
                queued_focus_steps = 0;
                focus_task_dir_n_speedx = 0;
                break;
            }
            focus_task_delta += f;
            menu_set_dirty();
            
            if (queued_focus_steps)
            {
                queued_focus_steps--;
                if (queued_focus_steps == 0) focus_task_dir_n_speedx = 0;
            }
        }
    }
}

TASK_CREATE( "focus_task", focus_task, 0, 0x18, 0x1000 );

static MENU_UPDATE_FUNC(follow_focus_print)
{
    if (follow_focus) MENU_SET_VALUE(
        get_follow_focus_mode() == 0 ? "Arrows" : "LCD sensor"
    );
}

static MENU_UPDATE_FUNC(focus_delay_update)
{
    MENU_SET_VALUE("%dms", lens_focus_delay*10);
}

int focus_value = 0; // heuristic from 0 to 100
int focus_value_delta = 0;
int focus_min_value = 0; // to confirm focus variation 
int focus_value_raw = 0; // as reported by Canon firmware; the range depends heavily on image contrast

static volatile int focus_done = 0;
static volatile uint32_t focus_done_raw = 0;

PROP_HANDLER(PROP_LV_FOCUS_DONE)
{
        focus_done_raw = buf[0];
        focus_done = 1;
}


int get_focus_graph() 
{ 
    if (should_draw_bottom_graphs())
        return zebra_should_run();

    if (trap_focus && can_lv_trap_focus_be_active())
        return (liveview_display_idle() && get_global_draw()) || get_halfshutter_pressed();

    return 0;
}

static int lv_focus_confirmation = 0;
static int hsp_countdown = 0;
int can_lv_trap_focus_be_active()
{
#ifdef CONFIG_LV_FOCUS_INFO
    //~ bmp_printf(FONT_MED, 100, 100, "LVTF 0 lv=%d hsc=%d dof=%d sm=%d gs=%d sp=%d mf=%d",lv,hsp_countdown,dofpreview,shooting_mode,gui_state,get_silent_pic_mode(),is_manual_focus());
    if (!lv) return 0;
    if (hsp_countdown) return 0; // half-shutter can be mistaken for DOF preview, but DOF preview property triggers a bit later
    if (dofpreview) return 0;
    if (is_movie_mode()) return 0;
    if (gui_state != GUISTATE_IDLE) return 0;
    //~ if (get_silent_pic()) return 0;
    if (!is_manual_focus()) return 0;
    //~ bmp_printf(FONT_MED, 100, 100, "LVTF 1");
    return 1;
#else
    return 0;
#endif
}

static int hsp = 0;
static int movie_af_reverse_dir_request = 0;
PROP_HANDLER(PROP_HALF_SHUTTER)
{
    if (buf[0] && !hsp) movie_af_reverse_dir_request = 1;
    hsp = buf[0];
    hsp_countdown = 3;
    #ifdef FEATURE_MAGIC_ZOOM
    if (get_zoom_overlay_trigger_mode() <= 2) zoom_overlay_set_countdown(0);
    #endif
}


int get_lv_focus_confirmation() 
{ 
    if (!can_lv_trap_focus_be_active()) return 0;
    if (!get_halfshutter_pressed()) return 0;
    int ans = lv_focus_confirmation;
    lv_focus_confirmation = 0;
    return ans; 
}

int get_focus_confirmation()
{
    return FOCUS_CONFIRMATION;
}

int is_manual_focus()
{
    return (af_mode & 0xF) == AF_MODE_MANUAL_FOCUS;
}

int is_continuous_af()
{
    if (!lv) return 0;
    if (is_manual_focus()) return 0;
    return is_movie_mode() ? continuous_af_movie : continuous_af_photo;
}

#ifdef FEATURE_FACE_ONLY_AF
/* Face-only AF: with Movie Servo AF on, pause it while Canon's face detection
 * finds nobody and resume it as soon as a face is back, so the focus holds
 * where it was instead of moving to the background. It is paused the way
 * Canon's "Pause Movie Servo AF" button does it (PROP_TVAF_CONTINUOUS_STATE).
 * Canon's detection state is read from its AF frame GUI context (FACE_AF_* in
 * consts.h). Polled every 10 ms, no delay either way: the lens must not start
 * moving before the pause.
 * Face: holds while no face is seen (a face in profile is still focused).
 * Eyes: holds while no eyes are seen (needs Canon's eye detection); a person
 * leaving loses the eyes 110-150 ms before the face, so it reacts sooner,
 * but a face in profile holds too. */
static CONFIG_INT("focus.face_only", face_only_af, 0);
#define FACE_ONLY_FACE 1
#define FACE_ONLY_EYES 2
static int face_only_paused;    /* the pause in effect is ours */

static uint32_t face_only_ctx(void)
{
    uint32_t ctx = MEM(FACE_AF_CTX_PTR);
    return (ctx >= 0x1000 && ctx < 0x40000000 && !(ctx & 3)) ? ctx : 0;
}

static void face_only_set_running(int running)
{
    uint32_t v = running ? 1 : 0;
    prop_request_change(PROP_TVAF_CONTINUOUS_STATE, &v, 4);
}

static void face_only_af_task(void * unused)
{
    TASK_LOOP
    {
        msleep(10);
        uint32_t ctx = face_only_ctx();
        int active = face_only_af && ctx && is_movie_mode() && is_continuous_af()
                     && lv_dispsize == 1 && !gui_menu_shown();
        if (!active)
        {
            if (face_only_paused)
            {
                face_only_set_running(1);
                face_only_paused = 0;
            }
            continue;
        }

        int faces = MEM(ctx + FACE_AF_FACE_NUM_OFF);
        int seen = (face_only_af == FACE_ONLY_EYES)
                   ? faces > 0 && MEM(ctx + FACE_AF_FRAME_TYPE_OFF) == FACE_AF_FRAME_EYE
                   : faces > 0;
        int running = MEM(ctx + FACE_AF_TVAF_STATE_OFF) != 0;
        if (!seen && running)
        {
            /* nobody: pause; also again if Canon resumed it by itself */
            face_only_set_running(0);
            face_only_paused = 1;
            msleep(20);     /* let Canon take the change before checking again */
        }
        else if (seen && face_only_paused)
        {
            /* back: resume, but only a pause of ours (not one made with
             * Canon's button, which the user releases on their own) */
            if (!running)
                face_only_set_running(1);
            face_only_paused = 0;
            msleep(20);
        }
    }
}
TASK_CREATE("face_only_af", face_only_af_task, 0, 0x1a, 0x1000);

static MENU_UPDATE_FUNC(face_only_af_update)
{
    if (!face_only_af)
        return;
    if (!is_movie_mode())
        MENU_SET_WARNING(MENU_WARN_NOT_WORKING, "Movie mode only.");
    else if (!is_continuous_af())
        MENU_SET_WARNING(MENU_WARN_NOT_WORKING, "Needs Movie Servo AF on and the lens in AF.");
    else if (face_only_af == FACE_ONLY_EYES)
        MENU_SET_WARNING(MENU_WARN_INFO, "Canon AF: Face+Tracking, People, Eye detection on.");
    else
        MENU_SET_WARNING(MENU_WARN_INFO, "Canon AF: Face+Tracking, Subject to detect: People.");
}

static struct menu_entry face_only_af_menu[] = {
    {
        .name   = "Face-only AF",
        .priv   = &face_only_af,
        .max    = 2,
        .choices = CHOICES("OFF", "Face", "Eyes"),
        .update = face_only_af_update,
        .help   = "Movie Servo AF holds focus while nobody is detected,",
        .help2  = "Face: no face. Eyes: no eyes (sooner; a profile holds too).",
        .depends_on = DEP_MOVIE_MODE,
    },
};
#endif

#if defined(FEATURE_TRAP_FOCUS) || defined(FEATURE_MAGIC_ZOOM)
static int trap_focus_autoscaling = 1;
#endif

#ifdef FEATURE_TRAP_FOCUS
int handle_trap_focus(struct event * event)
{
    if (event->param == BGMT_PRESS_SET && trap_focus && can_lv_trap_focus_be_active() && zebra_should_run())
    {
        trap_focus_autoscaling = !trap_focus_autoscaling;
        return 0;
    }
    return 1;
}
#endif


// 70D unfortunately has no LV_FOCUS_DATA property. This explains why
// focus confirmation bars in magic Zoom wouldn't work. See also:
// http://www.magiclantern.fm/forum/index.php?topic=14309.msg147257#msg147257
// we also need to disable the focus misc task to cleanup debugmsg logs
#if !defined(CONFIG_70D)
static int focus_graph_dirty = 0;
#if defined(FEATURE_TRAP_FOCUS) || defined(FEATURE_MAGIC_ZOOM)

#define NMAGS 64
static int mags[NMAGS] = {0};
#define FH COERCE(mags[i] * 45 / maxmagf, 0, 54)
static int maxmagf = 1;

static void update_focus_mag(int mag)
{
    focus_graph_dirty = 1;
    focus_value_raw = mag;
    int maxmag = 1;
    int minmag = 100000000;
    int i;
    #if defined(CONFIG_550D) || defined(CONFIG_500D)
    #define WEIGHT(i) (i > 40 ? 1 : 0.2)
    #else
    #define WEIGHT(i) 1
    #endif
    for (i = 0; i < NMAGS-1; i++)
    {
        if (mags[i] * WEIGHT(i) > maxmag) maxmag = mags[i] * WEIGHT(i);
        if (mags[i] < minmag) minmag = mags[i];
    }
    
    if (trap_focus_autoscaling)
        maxmagf = (maxmagf * 9 + maxmag * 1) / 10;
    
    for (i = 0; i < NMAGS-1; i++)
        mags[i] = mags[i+1];
    mags[i] = mag;

    focus_value_delta = FH * 2 - focus_value;
    focus_value = (focus_value + FH * 2) / 2;
    focus_min_value = COERCE(minmag * 45 / maxmagf, 0, 50) * 2;
    lv_focus_confirmation = (focus_value > 80 && focus_min_value < 60);
}
static void plot_focus_mag()
{
    int x0 = 8;
    int y0 = 100;
    if (should_draw_bottom_graphs())
    {
        x0 = 500;
        y0 = 480-54;
    }
    
    if (gui_state != GUISTATE_IDLE) return;
    if (!lv) return;
    if (!get_global_draw()) return;
    
    BMP_LOCK(
        int i;
        for (i = 0; i < NMAGS-1; i++)
        {
            bmp_draw_rect(COLOR_BLACK, x0 + 2*i, y0, 1, 54);
            bmp_draw_rect(trap_focus_autoscaling ? 70 : COLOR_RED, x0 + 2*i, y0 + 54 - FH, 1, FH);
        }
        //~ ff_check_autolock();
        bmp_draw_rect(50, x0-1, y0-1, NMAGS*2, 54);
    )
}
#undef FH
#undef NMAGS

static int focus_mag_a = 0;
static int focus_mag_b = 0;
static int focus_mag_c = 0;

PROP_HANDLER(PROP_LV_FOCUS_DATA)
{
    focus_done = 1;
    focus_mag_a = buf[2];
    focus_mag_b = buf[3];
    focus_mag_c = buf[4];
    #if defined(CONFIG_600D) || defined(CONFIG_1100D) || defined(CONFIG_100D)
    int focus_mag = focus_mag_c;
    #else
    int focus_mag = focus_mag_a + focus_mag_b;
    #endif
    
    update_focus_mag(focus_mag);
}
#else
void plot_focus_mag(){};
#endif

static void
focus_misc_task(void* unused)
{
    TASK_LOOP
    {
        msleep(100);
        
        if (hsp_countdown) hsp_countdown--;

        if (focus_graph_dirty && get_focus_graph()) 
        {
            plot_focus_mag();
            focus_graph_dirty = 0;
        }
        
#ifdef CONFIG_60D
        if (CURRENT_GUI_MODE_2 == DLG2_FOCUS_MODE && is_manual_focus())
#else
        if (CURRENT_GUI_MODE == GUIMODE_FOCUS_MODE && is_manual_focus())
#endif
        {   
            #ifdef FEATURE_TRAP_FOCUS
            trap_focus_toggle_from_af_dlg();
            #endif
            
            #ifdef CONFIG_60D
            while (CURRENT_GUI_MODE_2 == DLG2_FOCUS_MODE) msleep(100);
            #else
            while (CURRENT_GUI_MODE == GUIMODE_FOCUS_MODE) msleep(100);
            #endif
        }
    }
}

TASK_CREATE( "focus_misc_task", focus_misc_task, 0, 0x1e, 0x1000 );
#endif // !defined(CONFIG_70D)

#ifdef FEATURE_TRAP_FOCUS
static MENU_UPDATE_FUNC(trap_focus_display)
{
    int t = MENU_CURRENT_VALUE;
    if (!lv && !lens_info.lens_exists)
        MENU_SET_WARNING(MENU_WARN_NOT_WORKING, "Trap focus outside LiveView requires a chipped lens");
    if (t == 2 && cfn_get_af_button_assignment() != AF_BTN_HALFSHUTTER)
        MENU_SET_WARNING(MENU_WARN_NOT_WORKING, "Assign AF button to half-shutter from CFn!");
    //~ if (lv && get_silent_pic())
        //~ MENU_SET_WARNING(MENU_WARN_NOT_WORKING, "Trap focus in LV not working with silent pictures.");
}

static void trap_focus_toggle_from_af_dlg()
{
    #ifndef CONFIG_50D
    trap_focus = !trap_focus;
    clrscr();
    NotifyBoxHide();
    NotifyBox(2000, "Trap Focus: %s", trap_focus ? "ON" : "OFF");
    msleep(10);
    SW1(1,10);
    SW1(0,0);
    if (beep_enabled) beep();
    if (trap_focus) info_led_blink(3, 50, 50);
    else info_led_blink(1, 50, 50);
    #endif
}

static struct menu_entry trap_focus_menu[] = {
#ifndef CONFIG_5DC
    {
        .name = "Trap Focus",
        .priv       = &trap_focus,
        #ifdef CONFIG_PROP_REQUEST_CHANGE
        .max = 2,
        #else
        .max = 1,
        #endif
        .update    = trap_focus_display,
        .choices = (const char *[]) {"OFF", "Hold AF button", "Continuous"},
        .help = "Takes a picture when the subject comes in focus. MF only.",
        .icon_type = IT_DICE_OFF,
        .depends_on = DEP_PHOTO_MODE | DEP_MANUAL_FOCUS
            #ifndef CONFIG_LV_FOCUS_INFO
            | DEP_NOT_LIVEVIEW
            #endif
            ,
/*        .children =  (struct menu_entry[]) {
            {
                .name = "Number of pics",
                .priv = &trap_focus_shoot_numpics, 
                .min = 1,
                .max = 10,
                .icon_type = IT_PERCENT,
                .help = "How many pictures to take when the subject comes in focus.",
            },
            MENU_EOL
        }*/
    },
#endif
};
#endif

#if defined(CONFIG_R5_221) && defined(CONFIG_R5_FOCUS_STEP_TEST)

extern volatile uint8_t r5_lens_dyn_st2;
extern volatile uint16_t r5_lens_dyn_near;
extern volatile uint16_t r5_lens_dyn_far;

static int r5_focus_step_running = 0;

static int r5_focus_pos_stable(int stable_ms, int timeout_ms)
{
    int pos = lens_info.focus_pos;
    int t0 = get_ms_clock();
    int t_last = t0;
    while (get_ms_clock() - t0 < timeout_ms)
    {
        if (!lv || lens_info.job_state || get_halfshutter_pressed() || gui_menu_shown())
        {
            r5diag_log("focus: settle abort lv=%d job=%d half=%d menu=%d pos=%d",
                       lv, lens_info.job_state, get_halfshutter_pressed(),
                       gui_menu_shown(), lens_info.focus_pos);
            return 0;
        }
        msleep(50);
        int now = lens_info.focus_pos;
        if (now != pos)
        {
            pos = now;
            t_last = get_ms_clock();
        }
        else if (get_ms_clock() - t_last >= stable_ms)
        {
            return 1;
        }
    }
    r5diag_log("focus: settle timeout pos=%d", lens_info.focus_pos);
    return 0;
}

static int r5_focus_wait_move(int old_pos, int * new_pos, int timeout_ms)
{
    int t0 = get_ms_clock();
    int old_dist = lens_info.focus_dist;
    uint16_t old_near = r5_lens_dyn_near;
    uint16_t old_far = r5_lens_dyn_far;
    while (get_ms_clock() - t0 < timeout_ms)
    {
        if (!lv || lens_info.job_state || get_halfshutter_pressed() || gui_menu_shown())
        {
            r5diag_log("focus: move abort lv=%d job=%d half=%d menu=%d pos=%d old=%d",
                       lv, lens_info.job_state, get_halfshutter_pressed(),
                       gui_menu_shown(), lens_info.focus_pos, old_pos);
            return 0;
        }
        int pos = lens_info.focus_pos;
        /* R5 drive steps often change only the focus distance range
         * (near/far/focus_dist) while focusPos stays on the same coarse
         * index (observed 2026-12-29: cmd 1 x5 3986/65535 -> 2052/3986,
         * focusPos stayed 1). Treat any of these as movement feedback. */
        if (pos != old_pos ||
            (int) lens_info.focus_dist != old_dist ||
            r5_lens_dyn_near != old_near ||
            r5_lens_dyn_far != old_far)
        {
            *new_pos = pos;
            return 1;
        }
        msleep(50);
    }
    r5diag_log("focus: move timeout old=%d pos=%d", old_pos, lens_info.focus_pos);
    *new_pos = lens_info.focus_pos;
    return 0;
}

/* R5: the DAF message 0x41 handler (which consumes PROP_LV_LENS_DRIVE_REMOTE
 * 0x80050013) returns immediately unless this RAM gate is 1
 * (0xE0718838 reads 0x11FF0 + 0x80 + 0x4C = 0x120BC). It is set by DAF
 * message 0x18 (VdStable) and cleared by message 0x17 (VdUnstable).
 * Reading it is read-only; never write it or call the setter. See
 * r5-port/research/focus-drive-gating-r5.md. */
static uint32_t r5_focus_gate_main(void)
{
    return *(volatile uint32_t *)(uintptr_t) 0x120BC;
}

static uint32_t r5_focus_sec0(void)
{
    return *(volatile uint32_t *)(uintptr_t) 0x1F358;
}

static uint32_t r5_focus_secC(void)
{
    return *(volatile uint32_t *)(uintptr_t) 0x1F364;
}

extern volatile uint8_t r5_lens_dyn_st2;

/* R5 lens interface send guards, read-only:
 * 0x11DE4 = LensIf "open" (SendToArima allowed for cmd 0x20/0x52 only when
 *           nonzero; otherwise 0xE0555BDC logs NO OPEN and returns failure)
 * 0x100C  = CamifCom busy flag (must be 0 for 0xE099FFB4 to send) */
static uint32_t r5_lensif_open(void)
{
    return *(volatile uint32_t *)(uintptr_t) 0x11DE4;
}

static uint32_t r5_camif_flag(void)
{
    return *(volatile uint32_t *)(uintptr_t) 0x100C;
}

/* Read-only factors used by the DAF pulse conversion (see
 * r5-port/research/focus-drive-postgate-r5.md). Logging them tells whether
 * the conversion could produce a zero pulse count. Nothing is written. */
static void r5_focus_log_factors(const char * when)
{
    int m8 = *(volatile uint8_t *)(uintptr_t) 0x12229;
    uint32_t xe = 0, aa = 0;
    if (m8 < 0x20)
    {
        xe = *(volatile uint32_t *)(uintptr_t)(0x134C84 + 0x3C + 0xEC * m8);
        aa = *(volatile uint16_t *)(uintptr_t)(0x134C84 + 0x88 + 0xEC * m8);
    }
    r5diag_log("focus: factors %s m8=%02x xe=%08x aa=%08x f44=%08x f48=%08x f4c=%08x b6a=%02x/%04x ba4=%02x c10=%02x bf4=%02x b88=%08x bfc=%08x lf358=%08x lf364=%08x open=%08x cam=%08x",
               when,
               m8, xe, aa,
               *(volatile uint32_t *)(uintptr_t) 0x12244,
               *(volatile uint32_t *)(uintptr_t) 0x12248,
               *(volatile uint32_t *)(uintptr_t) 0x1224C,
               *(volatile uint8_t *)(uintptr_t) 0x134B6A,
               *(volatile uint16_t *)(uintptr_t) 0x134B6A,
               *(volatile uint8_t *)(uintptr_t) 0x134BA4,
               *(volatile uint8_t *)(uintptr_t) 0x134C10,
               *(volatile uint8_t *)(uintptr_t) 0x134BF4,
               *(volatile uint32_t *)(uintptr_t) 0x134BE8,
               *(volatile uint32_t *)(uintptr_t) 0x134C5C,
               *(volatile uint32_t *)(uintptr_t) 0x1F358,
               *(volatile uint32_t *)(uintptr_t) 0x1F364,
               r5_lensif_open(), r5_camif_flag());
}

/* Read-only recomputation of the handler's final-clamp minimum X
 * (0xE0A9EB40) and of the conversion factor A used by 0xE0AE4148. */
static int r5_focus_min_scale(void)
{
    if (*(volatile uint8_t *)(uintptr_t) 0x134C10 == 1)
    {
        int m8 = *(volatile uint8_t *)(uintptr_t) 0x12229;
        if (m8 >= 0x20) return 0;
        uint32_t e = *(volatile uint32_t *)(uintptr_t)(0x134C84 + 0x3C + 0xEC * m8);
        return (int)(e / 10);
    }
    uint16_t mode = *(volatile uint16_t *)(uintptr_t) 0x134B6A;
    if (mode == 0x30 || mode == 0x34 || mode == 0x35) return 6;
    return *(volatile uint8_t *)(uintptr_t) 0x134BA4 ? 1 : 4;
}

static uint32_t r5_focus_conv_A(void)
{
    int m8 = *(volatile uint8_t *)(uintptr_t) 0x12229;
    if (m8 >= 0x20) return 0;
    return *(volatile uint16_t *)(uintptr_t)(0x134C84 + 0x88 + 0xEC * m8);
}

static int r5_focus_wait_st2_idle(int timeout_ms)
{
    int t0 = get_ms_clock();
    while (get_ms_clock() - t0 < timeout_ms)
    {
        if (!r5_lens_dyn_st2) return 1;
        msleep(20);
    }
    return 0;
}

/* Wait for the lens send interface to be able to accept cmd 0x20/0x52:
 * open != 0 and CamifCom busy == 0. Logs every change; read-only. */
static int r5_focus_wait_iface(int timeout_ms)
{
    int t0 = get_ms_clock();
    uint32_t lo = 0xFFFFFFFFu, lc = 0xFFFFFFFFu;
    while (get_ms_clock() - t0 < timeout_ms)
    {
        uint32_t o = r5_lensif_open();
        uint32_t c = r5_camif_flag();
        if (o != lo || c != lc)
        {
            r5diag_log("focus: iface open=%08x cam=%08x half=%d lv=%d menu=%d",
                       o, c, get_halfshutter_pressed(), lv, gui_menu_shown());
            lo = o; lc = c;
        }
        if (o && !c) return 1;
        msleep(50);
    }
    return 0;
}

static int r5_focus_gate_wait(int timeout_ms)
{
    int t0 = get_ms_clock();
    int last = -1;
    r5diag_log("focus: gate idle main=%d sec=%08x secC=%08x",
               (int) r5_focus_gate_main(), r5_focus_sec0(), r5_focus_secC());
    while (get_ms_clock() - t0 < timeout_ms)
    {
        if (!lv || is_movie_mode() || RECORDING || is_manual_focus() ||
            is_continuous_af() || gui_menu_shown())
        {
            r5diag_log("focus: gate abort lv=%d movie=%d rec=%d menu=%d",
                       lv, is_movie_mode(), RECORDING, gui_menu_shown());
            return -1;
        }
        int m = (int) r5_focus_gate_main();
        if (m != last)
        {
            r5diag_log("focus: gate main=%d sec=%08x secC=%08x",
                       m, r5_focus_sec0(), r5_focus_secC());
            last = m;
        }
        if (m)
        {
            msleep(100);
            if (r5_focus_gate_main())
                return 1;
            last = 0;
        }
        msleep(50);
    }
    r5diag_log("focus: gate closed after %d ms main=%d",
               timeout_ms, (int) r5_focus_gate_main());
    return 0;
}

static void r5_focus_step_test_work()
{
    if (r5_focus_step_running)
        return;
    r5_focus_step_running = 1;
    r5diag_log("focus: work enter lv=%d movie=%d rec=%d manual=%d cont=%d job=%d pos=%d af=%d caf_ph=%d caf_mv=%d menu=%d",
               lv, is_movie_mode(), RECORDING, is_manual_focus(), is_continuous_af(),
               lens_info.job_state, lens_info.focus_pos, af_mode,
               continuous_af_photo, continuous_af_movie, gui_menu_shown());
    NotifyBox(800, "Focus test starting");

    if (gui_menu_shown())
        gui_stop_menu();
    for (int i = 0; i < 40 && gui_menu_shown(); i++)
        msleep(50);
    msleep(300);

    if (!lv || is_movie_mode() || RECORDING)
    {
        r5diag_log("focus: abort not photo lv=%d movie=%d rec=%d", lv, is_movie_mode(), RECORDING);
        NotifyBox(4000, "Focus test: use photo LiveView");
        goto done;
    }
    if (is_manual_focus())
    {
        r5diag_log("focus: abort manual af=%d", af_mode);
        NotifyBox(4000, "Focus test: switch lens to AF");
        goto done;
    }
    if (is_continuous_af())
    {
        r5diag_log("focus: abort continuous caf_ph=%d caf_mv=%d af=%d",
                   continuous_af_photo, continuous_af_movie, af_mode);
        NotifyBox(4000, "Focus test: turn off Continuous AF");
        goto done;
    }
    if (lens_info.job_state || lens_info.focus_pos == 0xFFFF)
    {
        r5diag_log("focus: abort job=%d pos=%d",
                   lens_info.job_state, lens_info.focus_pos);
        NotifyBox(4000, "Focus test: no focus position");
        goto done;
    }
    if (!r5_focus_pos_stable(300, 2000))
    {
        NotifyBox(4000, "Focus test: focus not stable");
        goto done;
    }

    int start = lens_info.focus_pos;
    int start_dist = lens_info.focus_dist;
    int start_near = r5_lens_dyn_near;
    int start_far = r5_lens_dyn_far;
    r5diag_log("focus: test start pos=%d dist=%d status=%d",
               start, lens_info.focus_dist, lv_focus_status);
    r5diag_log("focus: start range near=%d far=%d dist=%d",
               start_near, start_far, start_dist);

    /* The DAF handler ignores the drive request while the VdStable gate at
     * 0x120BC is 0. LiveView restarts after the ML menu closes; wait until
     * the gate reports ready before sending anything. If it does not open,
     * do not send a request at all. */
    int gate = r5_focus_gate_wait(5000);
    if (gate <= 0)
    {
        if (gate == 0)
            NotifyBox(4000, "Focus test: focus gate closed");
        goto done;
    }
    if (!r5_focus_wait_iface(2000))
    {
        r5diag_log("focus: iface not ready open=%08x cam=%08x",
                   r5_lensif_open(), r5_camif_flag());
        NotifyBox(4000, "Focus test: lens send not open");
        goto done;
    }

    /* After the gate, a single value 1 request can produce only a very small
     * pulse count (possibly 0 depending on the lens/AF conversion), so one
     * request without a visible focusPos change is not conclusive. Send
     * at most R5F_STEPS unit requests per direction, one at a time, spaced
     * >= 300 ms and only while the lens st2 byte is idle; stop at the first
     * focusPos change and reverse with the opposite value for the same
     * number of steps. No gate or state property is written. */
    #define R5F_STEPS 8
    r5_focus_log_factors("start");
    int xmin = r5_focus_min_scale();
    uint32_t convA = r5_focus_conv_A();
    r5diag_log("focus: potential xmin=%d A=%u send_unit=%d send_amt2=%d",
               xmin, (unsigned) convA, xmin > 0,
               (xmin > 0 || convA > 0));
    info_led_on();
    NotifyBox(1500, "Focus test running - wait");
    int active_cmd = 0;
    int moved_steps = 0;
    const int32_t cmds[2] = { 1, 0x8001 };
    if (xmin > 0)
    for (int phase = 0; phase < 2 && !moved_steps; phase++)
    {
        int32_t cmdv = cmds[phase];
        for (int s = 1; s <= R5F_STEPS; s++)
        {
            if (!lv || is_movie_mode() || RECORDING || is_manual_focus() ||
                is_continuous_af() || gui_menu_shown())
            {
                r5diag_log("focus: abort during cmd=%x step=%d lv=%d menu=%d",
                           cmdv, s, lv, gui_menu_shown());
                goto done;
            }
            if (!r5_focus_gate_main())
            {
                r5diag_log("focus: gate lost cmd=%x step=%d", cmdv, s);
                break;
            }
            if (!r5_focus_wait_st2_idle(1000))
            {
                r5diag_log("focus: st2 not idle cmd=%x step=%d st2=%d",
                           cmdv, s, r5_lens_dyn_st2);
                break;
            }
            if (!r5_lensif_open() || r5_camif_flag())
            {
                r5diag_log("focus: iface closed before cmd=%x step=%d open=%08x cam=%08x",
                           cmdv, s, r5_lensif_open(), r5_camif_flag());
                break;
            }
            int base = lens_info.focus_pos;
            int32_t cmd = cmdv;
            if (cmdv == 1)
                NotifyBox(450, "Focus test: near step %d/%d", s, R5F_STEPS);
            else
                NotifyBox(450, "Focus test: far step %d/%d", s, R5F_STEPS);
            r5diag_log("focus: send cmd=%x step=%d gate=%d st2=%d pos=%d open=%08x cam=%08x",
                       cmdv, s, (int) r5_focus_gate_main(), r5_lens_dyn_st2, base,
                       r5_lensif_open(), r5_camif_flag());
            prop_request_change(PROP_LV_LENS_DRIVE_REMOTE, &cmd, 4);
            int newpos = base;
            int moved = r5_focus_wait_move(base, &newpos, 700);
            if (moved)
            {
                active_cmd = cmdv;
                moved_steps = s;
                r5diag_log("focus: moved cmd=%x steps=%d from=%d to=%d dist=%d near=%d far=%d",
                           cmdv, s, start, newpos, lens_info.focus_dist,
                           r5_lens_dyn_near, r5_lens_dyn_far);
                if (!r5_focus_pos_stable(300, 2000))
                {
                    NotifyBox(4000, "Focus test: not stable");
                    goto done;
                }
                r5diag_log("focus: settled cmd=%x pos=%d dist=%d near=%d far=%d",
                           cmdv, lens_info.focus_pos, lens_info.focus_dist,
                           r5_lens_dyn_near, r5_lens_dyn_far);
                break;
            }
            r5diag_log("focus: step cmd=%x s=%d nomove pos=%d st2=%d",
                       cmdv, s, lens_info.focus_pos, r5_lens_dyn_st2);
            msleep(300);
        }
    }
    else
    {
        r5diag_log("focus: skip unit steps xmin=0");
    }
    if (!moved_steps && (xmin > 0 || convA > 0))
    {
        /* Fallback: one single request of amount 2 per direction. Canon's
         * own daflvd/PTP encoding proves these values; amount 3 stays
         * blocked. Only runs if all unit steps produced no focusPos
         * change. */
        const int32_t cmds2[2] = { 2, 0x8002 };
        for (int i = 0; i < 2 && !moved_steps; i++)
        {
            if (!lv || is_movie_mode() || RECORDING || is_manual_focus() ||
                is_continuous_af() || gui_menu_shown())
            {
                r5diag_log("focus: abort during amt2 cmd=%x lv=%d menu=%d",
                           cmds2[i], lv, gui_menu_shown());
                goto done;
            }
            if (!r5_focus_gate_main() || !r5_focus_wait_st2_idle(1000))
            {
                r5diag_log("focus: not ready amt2 cmd=%x gate=%d st2=%d",
                           cmds2[i], (int) r5_focus_gate_main(), r5_lens_dyn_st2);
                break;
            }
            if (!r5_lensif_open() || r5_camif_flag())
            {
                r5diag_log("focus: iface closed before amt2 cmd=%x open=%08x cam=%08x",
                           cmds2[i], r5_lensif_open(), r5_camif_flag());
                break;
            }
            int base = lens_info.focus_pos;
            int32_t cmd = cmds2[i];
            if (cmd == 2)
                NotifyBox(450, "Focus test: near x2");
            else
                NotifyBox(450, "Focus test: far x2");
            r5diag_log("focus: send amt2 cmd=%x gate=%d st2=%d pos=%d open=%08x cam=%08x",
                       cmd, (int) r5_focus_gate_main(), r5_lens_dyn_st2, base,
                       r5_lensif_open(), r5_camif_flag());
            prop_request_change(PROP_LV_LENS_DRIVE_REMOTE, &cmd, 4);
            int newpos = base;
            if (r5_focus_wait_move(base, &newpos, 1500))
            {
                active_cmd = cmd;
                moved_steps = 1;
                r5diag_log("focus: moved amt2 cmd=%x from=%d to=%d dist=%d near=%d far=%d",
                           cmd, start, newpos, lens_info.focus_dist,
                           r5_lens_dyn_near, r5_lens_dyn_far);
                if (!r5_focus_pos_stable(300, 2000))
                {
                    NotifyBox(4000, "Focus test: not stable");
                    goto done;
                }
                r5diag_log("focus: settled amt2 cmd=%x pos=%d dist=%d near=%d far=%d",
                           cmd, lens_info.focus_pos, lens_info.focus_dist,
                           r5_lens_dyn_near, r5_lens_dyn_far);
                break;
            }
            r5diag_log("focus: step amt2 cmd=%x nomove pos=%d st2=%d",
                       cmd, lens_info.focus_pos, r5_lens_dyn_st2);
            msleep(400);
        }
    }
    else if (!moved_steps)
    {
        r5diag_log("focus: skip amt2 xmin=0 A=0");
    }
    if (!moved_steps)
    {
        r5_focus_log_factors("end");
        r5diag_log("focus: no move at all start=%d", start);
        NotifyBox(4000, "Focus test: no move at all");
        goto done;
    }

    int rev_cmd = (active_cmd == 1) ? 0x8001 :
                  (active_cmd == 2) ? 0x8002 :
                  (active_cmd == 0x8001) ? 1 : 2;
    for (int r = 1; r <= moved_steps; r++)
    {
        if (!lv || is_movie_mode() || RECORDING || is_manual_focus() ||
            is_continuous_af() || gui_menu_shown())
        {
            r5diag_log("focus: abort during reverse r=%d lv=%d menu=%d",
                       r, lv, gui_menu_shown());
            break;
        }
        if (!r5_focus_wait_st2_idle(1000))
        {
            r5diag_log("focus: st2 not idle reverse r=%d st2=%d",
                       r, r5_lens_dyn_st2);
            break;
        }
        if (!r5_lensif_open() || r5_camif_flag())
        {
            r5diag_log("focus: iface closed before reverse r=%d open=%08x cam=%08x",
                       r, r5_lensif_open(), r5_camif_flag());
            break;
        }
        int base = lens_info.focus_pos;
        int32_t cmd = rev_cmd;
        NotifyBox(450, "Focus test: return %d/%d", r, moved_steps);
        r5diag_log("focus: send reverse cmd=%x r=%d/%d gate=%d pos=%d",
                   rev_cmd, r, moved_steps, (int) r5_focus_gate_main(), base);
        prop_request_change(PROP_LV_LENS_DRIVE_REMOTE, &cmd, 4);
        int newpos = base;
        int moved = r5_focus_wait_move(base, &newpos, 700);
        if (moved)
        {
            if (!r5_focus_pos_stable(300, 2000))
                break;
            r5diag_log("focus: reverse moved r=%d pos=%d dist=%d near=%d far=%d",
                       r, lens_info.focus_pos, lens_info.focus_dist,
                       r5_lens_dyn_near, r5_lens_dyn_far);
            if (lens_info.focus_pos == start &&
                (int) lens_info.focus_dist == start_dist &&
                r5_lens_dyn_near == start_near &&
                r5_lens_dyn_far == start_far)
            {
                r5diag_log("focus: returned to start at r=%d", r);
                break;
            }
        }
        else
        {
            r5diag_log("focus: reverse nomove r=%d pos=%d st2=%d",
                       r, lens_info.focus_pos, r5_lens_dyn_st2);
        }
        msleep(300);
    }
    r5_focus_log_factors("end");
    r5diag_log("focus: done start=%d pos=%d first_cmd=%x steps=%d dist=%d near=%d far=%d",
               start, lens_info.focus_pos, active_cmd, moved_steps,
               lens_info.focus_dist, r5_lens_dyn_near, r5_lens_dyn_far);
    beep();
    NotifyBox(4000, "Focus step test done");

done:
    info_led_off();
    r5_focus_step_running = 0;
}

static MENU_SELECT_FUNC(r5_focus_step_test_action)
{
    r5diag_log("focus: action fired menu=%d lv=%d af=%d caf_ph=%d caf_mv=%d",
               gui_menu_shown(), lv, af_mode, continuous_af_photo, continuous_af_movie);
    run_in_separate_task(r5_focus_step_test_work, 0);
}

#endif

static struct menu_entry focus_menu[] = {
#if defined(CONFIG_R5_221) && defined(CONFIG_R5_FOCUS_STEP_TEST)
    {
        .name = "R5 Focus Step Test",
        .select = r5_focus_step_test_action,
        .icon_type = IT_ACTION,
        .help = "Send one near and one far unit focus step, using focusPos feedback.",
        .help2 = "Debug probe: requires photo LiveView, AF lens, One-Shot AF. Do not touch the camera while it runs.",
    },
#endif
    #ifdef FEATURE_FOLLOW_FOCUS
    {
        .name = "Follow Focus",
        .priv = &follow_focus,
        .update    = follow_focus_print,
        .max = 1,
        .depends_on = DEP_LIVEVIEW | DEP_AUTOFOCUS | DEP_NOT_CONTINUOUS_AF,
        .works_best_in = DEP_CFN_AF_BACK_BUTTON,
        .help = "Focus with arrow keys. MENU while REC = save focus point.",

        #ifdef CONFIG_LCD_SENSOR
        .children =  (struct menu_entry[]) {
            {
                .name = "Focus using",
                .priv = &follow_focus_mode, 
                .max = 1,
                .choices = (const char *[]) {"Arrow keys", "LCD sensor"},
                .help = "You can focus with arrow keys or with the LCD sensor",
            },
            MENU_EOL
        },
        #endif
    },
    #endif

    #ifdef FEATURE_RACK_FOCUS
    {
        .name = "Focus End Point",
        .update    = focus_show_a,
        .select_Q    = focus_reset_a,
        .icon_type = IT_BOOL,
        .edit_mode = EM_SHOW_LIVEVIEW,
        .help = "[Q]: fix here rack end point. SET+L/R: start point.",
        .depends_on = DEP_LIVEVIEW | DEP_AUTOFOCUS | DEP_NOT_CONTINUOUS_AF,
    },
    {
        .name = "Rack Focus",
        .update    = rack_focus_print,
        .select     = rack_focus_start_delayed,
        .icon_type = IT_ACTION,
        .help = "Press SET for rack focus, or PLAY to also start recording.",
        .depends_on = DEP_LIVEVIEW | DEP_AUTOFOCUS | DEP_NOT_CONTINUOUS_AF,
        .works_best_in = DEP_MOVIE_MODE,
    },
    #endif
    #ifdef FEATURE_FOCUS_STACKING
    {
        .name = "Focus Stacking",
        .select = menu_open_submenu,
        .help = "Takes pictures at different focus points.",
        .depends_on = DEP_LIVEVIEW | DEP_AUTOFOCUS | DEP_PHOTO_MODE | DEP_NOT_CONTINUOUS_AF,
        .children =  (struct menu_entry[]) {
            {
                .name = "Run focus stack",
                .select = focus_stack_trigger_from_menu,
                .update = focus_stack_update,
                .help = "Run the focus stacking sequence.",
                .help2 = "Tip: press MENU to interrupt the stacking sequence.",
            },
            {
                .name = "Num. pics in front",
                .priv = &focus_bracket_front,
                .min = 0,
                .max = 100,
                .help  = "Number of shots in front of current focus point.",
                .help2 = "On some lenses, this may be reversed.",
            },
            {
                .name = "Num. pics behind",
                .priv = &focus_bracket_behind,
                .min = 0,
                .max = 100,
                .help  = "Number of shots behind current focus point.",
                .help2 = "On some lenses, this may be reversed.",
            },
            {
                .name = "Focus steps / picture",
                .priv = &focus_stack_steps_per_picture, 
                .min = 1,
                .max = 10,
                .help = "Number of focus steps between two pictures.",
            },
            {
                .name = "Flash Delay",
                .priv    = &focus_flash_delay,
                .max = 10,
                .help = "Seconds between stack segments to let flashes recycle.",
            },
            {
                .name = "Copy rack focus range",
                .select = focus_stack_copy_rack_focus_settings,
                .help = "Sets up stack focus to use the same range as rack focus.",
            },

            #if 0
            {
                .name = "Trigger mode",
                .priv = &focus_stack_enabled, 
                .max = 1,
                .choices = (const char *[]) {"Press PLAY", "Take a pic"},
                .help = "Choose how to start the focus stacking sequence.",
            },
            {
                .name = "Bracket focus",
                .priv = &focus_bracket_dir, 
                .max = 2,
                .choices = (const char *[]) {"normal", "reverse","disable"},
                .help = "Start in front or behind focus (varies among lenses)",
            },
            #endif
            MENU_EOL
        },
    },
    #endif
    #if defined(FEATURE_FOLLOW_FOCUS) || defined(FEATURE_RACK_FOCUS) || defined(FEATURE_FOCUS_STACKING)
    {
        .name = "Focus Settings",
        .select     = menu_open_submenu,
        .help = "Tuning parameters and prefs for rack/stack/follow focus.",
        .depends_on = DEP_LIVEVIEW | DEP_AUTOFOCUS | DEP_NOT_CONTINUOUS_AF,
        .children =  (struct menu_entry[]) {
            {
                .name = "Step Size",
                .priv = &lens_focus_stepsize,
                .min = 1,
                .max = 3,
                .help = "Step size for focus commands (same units as in EOS Utility)",
            },
            {
                .name = "Step Delay",
                .priv = &lens_focus_delay,
                .update = focus_delay_update,
                .min = 0,
                .max = 100,
                .icon_type = IT_PERCENT_LOG,
                .help = "Delay between two successive focus commands.",
            },
            {
                .name = "Step Wait",
                .priv = &lens_focus_waitflag,
                .max = 1,
                .help = "Wait for 'focus done' signal before sending next command.",
            },
            {
                .name = "Left/Right dir",
                .priv = &follow_focus_reverse_h, 
                .max = 1,
                .choices = (const char *[]) {"+ / -", "- / +"},
                .help = "Focus direction for Left and Right keys.",
            },
            {
                .name = "Up/Down dir",
                .priv = &follow_focus_reverse_v, 
                .max = 1,
                .choices = (const char *[]) {"+ / -", "- / +"},
                .help = "Focus direction for Up and Down keys.",
            },
            {
                .name = "Start Delay",
                .priv    = &focus_rack_delay,
                .max = 60,
                .icon_type = IT_PERCENT_OFF,
                .help = "Number of seconds before starting focus operation.",
            },
            MENU_EOL
        },
    },
    #endif
    {
        .name = "DOF Settings",
        .select = menu_open_submenu,
        .update = dof_info_update,
        .help = "Settings about Depth of Field info displays.",
        .depends_on = DEP_LIVEVIEW,
        .submenu_width = 650,
        .children =  (struct menu_entry[]) {
            {
                .name = "Circle of Confusion",
                .priv = &dof_info_coc,
                .update = dof_info_coc_update,
                .min  = 1,
                .max = 100,
                .help = "Circle of confusion used for DOF calculations.",
                .help2 = "Default value: 19 for APS-C and 29 for full-frame cameras.",
            },
            {
                .name = "DOF formula",
                .priv = &dof_info_formula,
                .max = 1,
                .choices = CHOICES("Simple", "Diffraction-aware"),
                .help = "Formula for computing the depth of field:",
                .help2 = "Simple: defocus blur only, ignoring diffraction.\n"
                         "Diffraction-aware: consider both defocus and diffraction blur.\n"
            },
            {
                .name = "DOF info in LiveView",
                .priv = &dof_info_display_lv,
                .max  = 1,
                .help = "Display DOF above Focus distance, in LiveView.",
            },
            MENU_EOL,
        },
    },
};


static void
focus_init( void* unused )
{
    //~ focus_stack_sem = create_named_semaphore("focus_stack_sem", SEM_CREATE_LOCKED);
    focus_task_sem = create_named_semaphore("focus_task_sem", SEM_CREATE_UNLOCKED);

    #ifdef FEATURE_TRAP_FOCUS
    menu_add( "Focus", trap_focus_menu, COUNT(trap_focus_menu) );
    #endif
    
    menu_add( "Focus", focus_menu, COUNT(focus_menu) );

    #ifdef FEATURE_FACE_ONLY_AF
    menu_add( "Focus", face_only_af_menu, COUNT(face_only_af_menu) );
    #endif

    #ifdef FEATURE_AF_PATTERNS
    afp_menu_init();
    #endif
}

INIT_FUNC( __FILE__, focus_init );

#ifdef FEATURE_FOLLOW_FOCUS

int handle_follow_focus_save_restore(struct event * event)
{
    if (!lv) return 1;
    if (is_manual_focus()) return 1;
    if (is_continuous_af()) return 1;

    if (RECORDING && !gui_menu_shown())
    {
        if (event->param == BGMT_PLAY) // this should be good as rack focus trigger key too
        {
            rack_focus_start_now(0,0);
            return 0;
        }

        if (event->param == BGMT_MENU && is_follow_focus_active())
        {
            focus_reset_a(0,0);
            NotifyBox(2000, "Focus point saved here.     \n"
                            "To return to it, press PLAY.");
            return 0;
        }
    }
    return 1;
}
#endif

int handle_rack_focus_menu_overrides(struct event * event)
{
#ifdef FEATURE_RACK_FOCUS
    if (!lv) return 1;
    if (is_manual_focus()) return 1;
    if (is_continuous_af()) return 1;
    if (!should_override_zoom_buttons()) return 1;
    
    if (gui_menu_shown() && is_menu_active("Focus"))
    {
        if (menu_active_but_hidden())
        {
            switch(event->param)
            {
                case BGMT_PRESS_LEFT:
                    lens_focus_start(-1 * get_follow_focus_dir_h());
                    return 0;
                case BGMT_PRESS_RIGHT:
                    lens_focus_start(1 * get_follow_focus_dir_h());
                    return 0;
                case BGMT_WHEEL_LEFT:
                    menu_enable_lv_transparent_mode();
                    lens_focus_enqueue_step( -get_follow_focus_dir_h() );
                    return 0;
                case BGMT_WHEEL_RIGHT:
                    menu_enable_lv_transparent_mode();
                    lens_focus_enqueue_step( get_follow_focus_dir_h() );
                    return 0;
            }
        }
        switch(event->param)
        {
            #ifdef BGMT_UNPRESS_UDLR
            case BGMT_UNPRESS_UDLR:
            #else
            case BGMT_UNPRESS_LEFT:
            case BGMT_UNPRESS_RIGHT:
            case BGMT_UNPRESS_UP:
            case BGMT_UNPRESS_DOWN:
            #endif
                lens_focus_stop();
                return 1;
        }
    }
#endif
    return 1;
}

#ifdef FEATURE_FOLLOW_FOCUS
int handle_follow_focus(struct event * event)
{
    if (is_follow_focus_active())
    {
        if (get_follow_focus_mode() == 0) // arrows
        {
            switch(event->param)
            {
                case BGMT_PRESS_LEFT:
                    lens_focus_start(-1 * get_follow_focus_dir_h());
                    return 0;
                case BGMT_PRESS_RIGHT:
                    lens_focus_start(1 * get_follow_focus_dir_h());
                    return 0;
                case BGMT_PRESS_UP:
                    lens_focus_start(-2 * get_follow_focus_dir_v());
                    return 0;
                case BGMT_PRESS_DOWN:
                    lens_focus_start(2 * get_follow_focus_dir_v());
                    return 0;
                #ifdef BGMT_UNPRESS_UDLR
                case BGMT_UNPRESS_UDLR:
                #else
                case BGMT_UNPRESS_LEFT:
                case BGMT_UNPRESS_RIGHT:
                case BGMT_UNPRESS_UP:
                case BGMT_UNPRESS_DOWN:
                #endif
                    lens_focus_stop();
                    return 1;
            }
        }
    }
    return 1;
}
#endif
