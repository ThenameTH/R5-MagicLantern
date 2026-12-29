/* Diagnostic file logging removed from the release build.
 *
 * The former R5DIAG.TXT logger wrote to the card on every diagnostic line.
 * Release firmware compiles all r5diag_log() calls out via src/r5diag.h; this
 * stub is kept only so a stray reference would still link, without touching
 * the card or any filesystem state. */

#include "r5diag.h"
#include <stddef.h>

#undef r5diag_log
void r5diag_log(const char * fmt, ...)
{
    (void) fmt;
}
