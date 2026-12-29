#ifndef _r5diag_h_
#define _r5diag_h_

/* Diagnostic logging is disabled in the release build. The implementation in
 * src/r5diag.c is a no-op stub: it does not create or write R5DIAG.TXT and
 * performs no filesystem access. The signature is kept so existing call sites
 * compile unchanged. */
void r5diag_log(const char * fmt, ...);

#endif
