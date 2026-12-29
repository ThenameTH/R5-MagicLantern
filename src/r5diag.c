/* Persisted diagnostics for the R5 port.
 *
 * The goal is to know the last completed step even if ML or Canon resets the
 * camera right after it.  A tiny line is appended and the file is closed on
 * every call; never rely on a RAM buffer that a reset would lose.  The file
 * is reset at the next boot after it grows past 256 KiB.
 */

#include "dryos.h"
#include "fio-ml.h"
#include "r5diag.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define R5DIAG_FILE "ML/LOGS/R5DIAG.TXT"
#define R5DIAG_MAX_FILE (256u * 1024u)

static volatile int r5diag_busy;
static volatile unsigned int r5diag_lines;
static int r5diag_checked_size;

void r5diag_log(const char * fmt, ...)
{
    /* Logging from a callback must not run concurrently with logging from a
     * preempted task.  Dropping one line is preferable to corrupting a file
     * operation.  The RAM counter also bounds one boot's output. */
    uint32_t old = cli();
    if (r5diag_busy || r5diag_lines >= 1200)
    {
        sei(old);
        return;
    }
    r5diag_busy = 1;
    r5diag_lines++;
    sei(old);

    if (!r5diag_checked_size)
    {
        r5diag_checked_size = 1;
        uint32_t size = 0;
        if (FIO_GetFileSize(R5DIAG_FILE, &size) == 0 && size > R5DIAG_MAX_FILE)
            FIO_RemoveFile(R5DIAG_FILE);
    }

    char text[256];
    int ms = get_ms_clock();
    int n = snprintf(text, sizeof(text), "%d ms ", ms);
    if (n < 0) n = 0;
    if (n > (int) sizeof(text) - 1) n = (int) sizeof(text) - 1;

    va_list ap;
    va_start(ap, fmt);
    int m = vsnprintf(text + n, sizeof(text) - (size_t)n, fmt, ap);
    va_end(ap);
    if (m < 0) m = 0;
    if (n + m > (int) sizeof(text) - 2) m = (int) sizeof(text) - 2 - n;
    text[n + m] = '\n';
    text[n + m + 1] = 0;

    FILE * f = FIO_CreateFileOrAppend(R5DIAG_FILE);
    if (f)
    {
        FIO_WriteFile(f, text, (size_t)(n + m + 1));
        FIO_CloseFile(f);
    }

    old = cli();
    r5diag_busy = 0;
    sei(old);
}
