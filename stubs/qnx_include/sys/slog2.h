/* STUB for syntax checking only. Real header: QNX SDP 8.0 <sys/slog2.h>. */
#ifndef STUB_SYS_SLOG2_H
#define STUB_SYS_SLOG2_H
#include <stdint.h>
#define SLOG2_MAX_BUFFERS 4
enum { SLOG2_SHUTDOWN = 0, SLOG2_CRITICAL, SLOG2_ERROR, SLOG2_WARNING, SLOG2_NOTICE,
       SLOG2_INFO, SLOG2_DEBUG1, SLOG2_DEBUG2 };
typedef struct slog2_buffer_s *slog2_buffer_t;
typedef struct { const char *buffer_name; int num_pages; } slog2_buffer_config_t;
typedef struct {
    int num_buffers;
    const char *buffer_set_name;
    uint8_t verbosity_level;
    slog2_buffer_config_t buffer_config[SLOG2_MAX_BUFFERS];
    uint32_t max_retries;
} slog2_buffer_set_config_t;
int slog2_register(slog2_buffer_set_config_t *config, slog2_buffer_t *handles, uint32_t flags);
int slog2f(slog2_buffer_t buffer, uint16_t code, uint8_t severity, const char *format, ...)
    __attribute__((format(printf, 4, 5)));
#endif
