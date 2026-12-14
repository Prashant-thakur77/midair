/* Process log: every line goes to stderr (captured by SLM's stdout/stderr
 * redirection) and, on QNX, to the process's slog2 buffer set, where
 * `slog2info` shows it with the process name. One buffer set per process,
 * registered once at start (no heap after that). */
#ifndef MIDAIR_MLOG_H
#define MIDAIR_MLOG_H

/* Severities, in the same order as slog2's. */
#define MLOG_CRIT 1
#define MLOG_ERR 2
#define MLOG_WARN 3
#define MLOG_NOTICE 4
#define MLOG_INFO 5

/* Name the process (prefix of every line). Safe to call more than once. */
void mlog_init(const char *name);
/* The monolith build: one shared logger for every module, under one name. */
void mlog_fix_name(const char *name);
void mlog(int severity, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
/* A JSON event line already written to stdout, mirrored to slog2 on QNX. */
void mlog_event(const char *json_line);

#endif
