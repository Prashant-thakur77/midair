#include "mlog.h"

#include <stdint.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#if defined(__QNX__)
#include <sys/slog2.h>
static slog2_buffer_t g_buf;
static int g_slog2;
#endif

static char g_name[32] = "midair";
static int g_name_fixed;

void mlog_fix_name(const char *name)
{
    snprintf(g_name, sizeof g_name, "%s", name);
    g_name_fixed = 1;
}

void mlog_init(const char *name)
{
    if (!g_name_fixed)
        snprintf(g_name, sizeof g_name, "%s", name);
#if defined(__QNX__)
    if (g_slog2)
        return;
    slog2_buffer_set_config_t cfg;
    memset(&cfg, 0, sizeof cfg);
    cfg.buffer_set_name = g_name;
    cfg.num_buffers = 1;
    cfg.verbosity_level = SLOG2_INFO;
    cfg.buffer_config[0].buffer_name = "main";
    cfg.buffer_config[0].num_pages = 4;
    if (slog2_register(&cfg, &g_buf, 0) == 0) {
        slog2_set_default_buffer(g_buf);
        g_slog2 = 1;
    } else {
        fprintf(stderr, "%s: slog2 unavailable: logging to stderr only\n", g_name);
    }
#endif
}

void mlog(int severity, const char *fmt, ...)
{
    char msg[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    fprintf(stderr, "%s: %s\n", g_name, msg);
#if defined(__QNX__)
    if (g_slog2)
        slog2c(g_buf, 0, (uint8_t)severity, msg);
#else
    (void)severity;
#endif
}

void mlog_event(const char *json_line)
{
#if defined(__QNX__)
    if (g_slog2)
        slog2c(g_buf, 0, SLOG2_NOTICE, json_line);
#else
    (void)json_line;
#endif
}
