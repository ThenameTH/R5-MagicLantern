#ifndef _r5diag_h_
#define _r5diag_h_

/* Temporary boot diagnostics for the R5 shutter-sound investigation.
 * Appends one persisted line to ML/LOGS/R5DIAG.TXT on every call. */
void r5diag_log(const char * fmt, ...);

#endif
