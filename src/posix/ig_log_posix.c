/* ig_log_posix.c - Linux stand-in for slog2: same calls, writes to stderr. */
#include "../platform/ig_log.h"
#include "../platform/ig_os.h"
#include <stdarg.h>
#include <stdio.h>

static char g_prog[32] = "ig";

int ig_log_init(const char *prog)
{
    snprintf(g_prog, sizeof g_prog, "%s", prog);
    setvbuf(stderr, NULL, _IOLBF, 0);
    return 0;
}

void ig_log(int sev, const char *fmt, ...)
{
    static const char *tag[] = { "ERROR", "WARN", "INFO", "DEBUG" };
    char msg[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    double t = (double)(ig_now_ns() % 100000000000000ull) / 1e9;
    fprintf(stderr, "%10.3f [%s] %s: %s\n", t, g_prog, tag[sev & 3], msg);
}
