/* QNX 8.0 slog2 declarations used by MIDAIR (UNVERIFIED: written from the
 * slog2 library reference as remembered, not copied from the SDP header;
 * check against <sys/slog2.h> on first SDP build). */
#ifndef APICHECK_SYS_SLOG2_H
#define APICHECK_SYS_SLOG2_H

#include <stdarg.h>
#include <stdint.h>

#define SLOG2_MAX_BUFFERS 4
#define SLOG2_SHUTDOWN 0
#define SLOG2_CRITICAL 1
#define SLOG2_ERROR 2
#define SLOG2_WARNING 3
#define SLOG2_NOTICE 4
#define SLOG2_INFO 5
#define SLOG2_DEBUG1 6
#define SLOG2_DEBUG2 7

typedef struct slog2_buffer_s *slog2_buffer_t;

typedef struct {
    int num_pages;
    const char *buffer_name;
} slog2_buffer_config_t;

typedef struct {
    int num_buffers;
    const char *buffer_set_name;
    uint8_t verbosity_level;
    slog2_buffer_config_t buffer_config[SLOG2_MAX_BUFFERS];
    uint32_t max_retries;
} slog2_buffer_set_config_t;

int slog2_register(slog2_buffer_set_config_t *config, slog2_buffer_t *handles, uint32_t flags);
slog2_buffer_t slog2_set_default_buffer(slog2_buffer_t buffer);
int slog2c(slog2_buffer_t buffer, uint16_t code, uint8_t severity, const char *data);
int slog2f(slog2_buffer_t buffer, uint16_t code, uint8_t severity, const char *format, ...);
int vslog2f(slog2_buffer_t buffer, uint16_t code, uint8_t severity, const char *format, va_list arg);

#endif
