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

/* The redraw task calls XimrExe directly; CtrlSrv dispatch is not used. */
// #define CONFIG_XIMR_IN_CTRLSRV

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

/* ML overlays on Canon's clean LiveView INFO screen. R5.221 has no ML LV
 * YUV image source, so only the bitmap/geometry-based overlays are enabled:
 * global.draw plus Overlay > Cropmarks. Image-based overlays (zebra,
 * histogram, spotmeter, ...) intentionally stay off. */
#define FEATURE_GLOBAL_DRAW
#define FEATURE_CROPMARKS

/* Read-only R5 FaceYuv RAM probe; CONFIG_FACEYUV_LV must stay off until
 * the camera data and the display-dependent geometry are verified. */
#define CONFIG_FACEYUV_PROBE

/* R5-specific opt-in property-write policy (src/property.c). Keep
 * CONFIG_PROP_REQUEST_CHANGE off: every request must also be listed in
 * prop_write_allow[] and pass the exact length/value check for R5. */
#define CONFIG_R5_PROP_WRITE_FRAMEWORK

#undef CONFIG_CRASH_LOG
#undef CONFIG_PROP_REQUEST_CHANGE
#undef CONFIG_AUTOBACKUP_ROM
