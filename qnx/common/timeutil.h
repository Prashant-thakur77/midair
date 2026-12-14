/* Monotonic time helpers shared by every MIDAIR process.
 * On QNX the cycle counter is ClockCycles(); elsewhere it is CLOCK_MONOTONIC in ns. */
#ifndef MIDAIR_TIMEUTIL_H
#define MIDAIR_TIMEUTIL_H

#include <stdint.h>
#include <time.h>

#if defined(__QNX__)
#include <sys/neutrino.h>
#include <sys/syspage.h>
#endif

#define MT_NS_PER_SEC 1000000000ull

static inline uint64_t mt_now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * MT_NS_PER_SEC + (uint64_t)ts.tv_nsec;
}

static inline uint64_t mt_cycles(void)
{
#if defined(__QNX__)
    return ClockCycles();
#else
    return mt_now_ns();
#endif
}

static inline uint64_t mt_cycles_per_sec(void)
{
#if defined(__QNX__)
    return SYSPAGE_ENTRY(qtime)->cycles_per_sec;
#else
    return MT_NS_PER_SEC;
#endif
}

/* Convert a cycle delta to ns without overflowing for deltas up to ~days. */
static inline uint64_t mt_cycles_to_ns(uint64_t cycles)
{
    const uint64_t cps = mt_cycles_per_sec();
    const uint64_t whole = cycles / cps;
    const uint64_t rest = cycles % cps;
    return whole * MT_NS_PER_SEC + (rest * MT_NS_PER_SEC) / cps;
}

static inline void mt_ts_add_ns(struct timespec *ts, uint64_t ns)
{
    uint64_t total = (uint64_t)ts->tv_nsec + ns;
    ts->tv_sec += (time_t)(total / MT_NS_PER_SEC);
    ts->tv_nsec = (long)(total % MT_NS_PER_SEC);
}

static inline int64_t mt_ts_diff_ns(const struct timespec *a, const struct timespec *b)
{
    return ((int64_t)a->tv_sec - (int64_t)b->tv_sec) * (int64_t)MT_NS_PER_SEC +
           ((int64_t)a->tv_nsec - (int64_t)b->tv_nsec);
}

#endif
