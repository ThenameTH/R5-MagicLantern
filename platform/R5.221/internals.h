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

/* Track LiveView state from PROP_LV_ACTION (foundation for LV features). */
#define CONFIG_LIVEVIEW

/* R5 speaker feedback via Canon's sound-effect layer (SE_BeepStart). */
#define CONFIG_BEEP
#define CONFIG_BEEP_SE

/* Read-only battery percentage via Canon's battery report (and its
 * whitelisted 1-byte refresh request). */
#define CONFIG_BATTERY_INFO
