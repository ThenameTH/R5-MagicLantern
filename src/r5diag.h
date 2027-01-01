#ifndef _r5diag_h_
#define _r5diag_h_

/* Diagnostic logging is disabled in release builds: src/r5diag.c is then a
 * no-op stub and performs no filesystem access.  A diagnostic build defines
 * FEATURE_R5_DIAG_LOG to append each line to ML/LOGS/R5DIAG.TXT and to run
 * the low-rate memory/state heartbeat.  The signature is unchanged either way. */
void r5diag_log(const char * fmt, ...);

#ifdef FEATURE_R5_DIAG_LOG
/* Runtime menu switch: logging, heartbeat and freeze dumps are active only
 * while this returns non-zero (config key "r5diag.log", default off). */
int r5diag_is_enabled(void);
#endif

#endif
