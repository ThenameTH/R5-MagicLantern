#ifndef _r5diag_h_
#define _r5diag_h_

/* Persisted boot and runtime diagnostics for the R5 port.  Appends one line
 * to ML/LOGS/R5DIAG.TXT on every call. */
void r5diag_log(const char * fmt, ...);

#endif
