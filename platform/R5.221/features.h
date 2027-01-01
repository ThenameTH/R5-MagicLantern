/*
 * Feature set for the EOS R5 firmware 2.2.1 build.
 * R6-only high-level features are disabled.
 */

#define FEATURE_VRAM_RGBA

#define CONFIG_COMPOSITOR_XCM

/* Use a dedicated XCM layer above Canon's GUI so menu redraws stay visible. */
#define CONFIG_COMPOSITOR_XCM_V2
#define CONFIG_COMPOSITOR_DEDICATED_LAYER
#define CONFIG_COMPOSITOR_LAYER_MEMORY

/* R6 hit a permanent GUI freeze while Canon switched the display: ML called
 * XimrExe from its own task while Canon was rebuilding its Ximr contexts or
 * had display refresh deferred/off.  R5.221 uses the same XCM layer, so use
 * the same CtrlSrv dispatch: ML's transfer then runs serialized with Canon's
 * and is retried while Canon's refresh is off.  R5 has no verified GUILock
 * PreparingOSDVram state, so bmp.c's R6 GUILock check is left out. */
#define CONFIG_XIMR_IN_CTRLSRV

#define FEATURE_DONT_CLICK_ME

#define FEATURE_SHOW_SHUTTER_COUNT

/* Some allocator information is not available yet. */
#define FEATURE_SHOW_FREE_MEMORY

#define CONFIG_TSKMON
#define FEATURE_SHOW_TASKS
#define FEATURE_SHOW_CPU_USAGE
#define FEATURE_SHOW_GUI_EVENTS

/* Low-risk UI and read-only diagnostics (R5 feature pack 1). */
#define FEATURE_COLOR_SCHEME
#define FEATURE_SHOW_CMOS_TEMPERATURE
#define FEATURE_SHOW_TEMP_SENSORS

/* Speaker feedback through Canon's sound-effect layer. */
#define FEATURE_BEEP

/* ML overlays on Canon's clean LiveView INFO screen. The image-based
 * overlays (zebra, histogram, spotmeter, ...) stay off until each is
 * validated against the FaceYuv source below. */
#define FEATURE_GLOBAL_DRAW
#define FEATURE_CROPMARKS

/* Read-only image-analysis overlays over the R5 FaceYuv source. They are
 * enabled for the verified LCD photo mode first; EVF/movie/HDMI geometry
 * is still unverified. FEATURE_ZEBRA_FAST is intentionally off: it writes
 * the DIGIC zebra register, which is not R5-verified. */
#define FEATURE_ZEBRA
#define FEATURE_SPOTMETER
#define FEATURE_FALSE_COLOR
#define FEATURE_WAVEFORM
#define FEATURE_VECTORSCOPE

/* HDR exposure bracketing, first stage: M-mode Tv bracketing only.
 * R5 shutter writes are 2-byte Code768 and are narrowly whitelisted;
 * ISO/aperture/AE writes and the Bulb Timer path are not enabled yet. */
#define FEATURE_HDR_BRACKETING

/* Bulb Timer: half-shutter trigger and SW12 hold are validated. The R5
 * first stage requires the camera's dedicated B/Bulb mode; automatic
 * B-mode entry is still under study. */
#define FEATURE_BULB_TIMER

/* The R5 focus step probe menu is disabled in this build. It used
 * run_in_separate_task(), which hangs on this camera when a CFexpress
 * card is inserted (the same path is why the stack trigger now uses
 * focus_stack_trigger_poll in shoot_task). The probe's validated drive
 * logic remains in lens_focus() and focus stacking. */
// #define CONFIG_R5_FOCUS_STEP_TEST

/* Focus stacking via the R5 range-feedback path in lens_focus() (near/far/
 * focus_dist; no PROP_LV_FOCUS_DONE on R5). Drive writes are not whitelisted,
 * so single-shot drive must be set on the camera. */
#define FEATURE_FOCUS_STACKING

/* Read-only R5 FaceYuv RAM probe. CONFIG_FACEYUV_LV is now enabled for
 * LCD photo mode only; EVF, movie, HDMI and display-dependent geometry
 * remain unverified and fall back to the old no-image layout. */
#define CONFIG_FACEYUV_PROBE
#define CONFIG_FACEYUV_LV
#define CONFIG_FACEYUV_R5_LCD_PHOTO

/* CameraConductor/shutter-path probe for the R5. Its read-only camera
 * log confirmed the CC address, callback table and manual shutter
 * transitions before CONFIG_SW12_VIA_CC was enabled. */
#define CONFIG_R5_SW12_PROBE

/* R5 shutter trigger and Intervalometer (A). The physical SW1 byte now
 * also backs HALFSHUTTER_PRESSED (platform consts.h / src/lens.c), which
 * is what the Intervalometer half-shutter start trigger reads. */
#define CONFIG_SW12_VIA_CC
#define FEATURE_INTERVALOMETER

/* R5-specific opt-in property-write policy (src/property.c). Keep
 * CONFIG_PROP_REQUEST_CHANGE off: every request must also be listed in
 * prop_write_allow[] and pass the exact length/value check for R5. */
#define CONFIG_R5_PROP_WRITE_FRAMEWORK

/* Card-based pre-shoot: a real half-press starts a synthetic continuous burst,
 * a real full-press marks the moment and keeps the sequence; an attempt that
 * ends without full-press deletes its own new still images after the camera
 * is idle.  This is not an in-memory pre-capture. */
#define FEATURE_R5_PRESHOOT
/* Optional diagnostic log (ML/R5PRESHOT.LOG).  Off in normal builds: the
 * always-needed R5PRE_NNNN.TXT marker file is still written.  Define this
 * macro only for a debugging build. */
// #define FEATURE_R5_PRESHOT_LOG

/* Temporary idle-freeze diagnostics.  Both are OFF in release builds.
 * FEATURE_R5_DIAG_LOG restores the per-line ML/LOGS/R5DIAG.TXT logger and
 * adds an uptime/memory/state heartbeat.  CONFIG_FREEZE_LOG writes a task and
 * stack dump after the Canon GUI stops answering for 8 seconds. */
#define FEATURE_R5_DIAG_LOG
#define CONFIG_FREEZE_LOG
/* Smaller RAM buffer for the R5 diagnostic freeze dump (default is 8 KiB). */
#define FRZ_BUF_SIZE 1024

#undef CONFIG_CRASH_LOG
#undef CONFIG_PROP_REQUEST_CHANGE
#undef CONFIG_AUTOBACKUP_ROM
