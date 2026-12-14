/* ig_log_qnx.c - slog2 logging for QNX. Read with: slog2info -b infusionguard
 *   slog2_register: https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/s/slog2_register.html
 *   slog2f:         https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/s/slog2f.html
 * Link with -lslog2. */
#ifdef __QNX__
#include <stdint.h>
#include "../platform/ig_log.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/slog2.h>

static slog2_buffer_t g_buf;
static int g_ok = 0;
static char g_prog[32] = "ig";

int ig_log_init(const char *prog)
{
    static char set_name[48];
    slog2_buffer_set_config_t cfg;
    snprintf(g_prog, sizeof g_prog, "%s", prog);
    /* One buffer set per process, all named "infusionguard" so slog2info -b finds them. */
    snprintf(set_name, sizeof set_name, "infusionguard");
    memset(&cfg, 0, sizeof cfg);
    cfg.num_buffers = 1;
    cfg.buffer_set_name = set_name;
    cfg.verbosity_level = SLOG2_INFO;
    cfg.buffer_config[0].buffer_name = g_prog;
    cfg.buffer_config[0].num_pages = 4;
    g_ok = (slog2_register(&cfg, &g_buf, 0) == 0);
    setvbuf(stderr, NULL, _IOLBF, 0);
    return g_ok ? 0 : -1;
}

void ig_log(int sev, const char *fmt, ...)
{
    static const char *tag[] = { "ERROR", "WARN", "INFO", "DEBUG" };
    static const uint8_t lvl[] = { SLOG2_ERROR, SLOG2_WARNING, SLOG2_INFO, SLOG2_DEBUG1 };
    char msg[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    if (g_ok) slog2f(g_buf, 0, lvl[sev & 3], "%s", msg);
    fprintf(stderr, "[%s] %s: %s\n", g_prog, tag[sev & 3], msg);
}
#endif
