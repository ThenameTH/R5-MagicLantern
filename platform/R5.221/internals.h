/** Camera internals for the Canon EOS R5, firmware 2.2.1. */

/** This camera has a DIGIC X chip */
#define CONFIG_DIGIC_X

/** Digic 6 and up does not have bitmap font in ROM, try to load it from card **/
#define CONFIG_NO_BFNT

/** SRM allocation is disabled on this port. */
#define CONFIG_MEMORY_SRM_NOT_WORKING

/** shoot_malloc is disabled on this port until specifically validated. */
#define CONFIG_MEMORY_SHOOT_MALLOC_NOT_WORKING

#define CONFIG_MALLOC_STRUCT_V2

#define CONFIG_TASK_STRUCT_V2_SMP
#define CONFIG_TASK_ATTR_STRUCT_V5

/* Diagnostic logs (R5DIAG/freeze dump) live with the other ML logs. */
#define CONFIG_CRASH_LOG_DIR "ML/LOGS/"

/* Track LiveView state from PROP_LV_ACTION (foundation for LV features). */
#define CONFIG_LIVEVIEW

/* Bulb Timer needs the real bulb_take_pic() body (guarded by CONFIG_BULB).
 * R5's first manual-B stage requires the camera's dedicated B/Bulb mode,
 * where shooting_mode is 4. R5 reports PROP_SHUTTER 0xDF00 for Bulb; that
 * value is also a no-value sentinel and is NOT mapped to ML's raw Bulb
 * code in the read path. Automatic B-mode entry is not implemented yet. */
#define CONFIG_BULB

/* R5 speaker feedback via Canon's sound-effect layer (SE_BeepStart). */
#define CONFIG_BEEP
#define CONFIG_BEEP_SE

/* Read-only battery percentage via Canon's battery report (and its
 * whitelisted 1-byte refresh request). */
#define CONFIG_BATTERY_INFO

/* R5.221 exposure properties are read-only in this build. R6.190 uses
 * signed Code768 (APEX * 768) for them; R5 has not been confirmed, so
 * accept both Code768 and the legacy one-byte 1/8-EV codes. Values are
 * disambiguated by magnitude, without sending any property writes. */
#define CONFIG_EXPO_CODE768_DETECT
