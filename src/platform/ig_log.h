/* ig_log.h - logging. On QNX this writes to slog2 (read with `slog2info`)
 * and to stderr; on Linux it writes to stderr only. */
#ifndef IG_LOG_H
#define IG_LOG_H

enum { IG_LOG_ERROR = 0, IG_LOG_WARN = 1, IG_LOG_INFO = 2, IG_LOG_DEBUG = 3 };

int  ig_log_init(const char *prog);
void ig_log(int severity, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

#endif
