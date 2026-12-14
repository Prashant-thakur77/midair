/* Per-feeder sample ring in shared memory: one writer (samplerd), any number
 * of readers (feederd, recorder). Lock-free: the writer stores the sample and
 * then publishes the new head with release ordering; a reader loads the head
 * with acquire ordering, copies, and re-checks the head to detect that the
 * writer lapped it while it was copying. */
#ifndef MIDAIR_RING_H
#define MIDAIR_RING_H

#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define MIDAIR_RING_N 8192u                 /* samples, about 2 s at 4 kHz */
#define MIDAIR_RING_MASK (MIDAIR_RING_N - 1u)
#define MIDAIR_RING_MAGIC 0x4D445247u       /* "MDRG" */
#define MIDAIR_RING_VERSION 1u

typedef struct {
    uint16_t smpcnt;        /* 9-2LE sample counter 0..3999 */
    uint16_t flags;         /* MIDAIR_SF_* */
    uint32_t gap;           /* samples missing just before this one (smpCnt jump) */
    uint64_t rx_cycles;     /* receive timestamp (ClockCycles on QNX, monotonic ns on host) */
    int32_t v[8];           /* Ia Ib Ic In Va Vb Vc Vn, 9-2LE units */
} midair_sample;

#define MIDAIR_SF_TEST 0x1u         /* a channel had test quality */
#define MIDAIR_SF_SIM  0x2u         /* simulation bit set in the frame */

typedef struct {
    uint32_t magic, version, feeder, n;
    _Atomic uint64_t head;          /* samples written since start */
    _Atomic uint64_t lost;          /* samples missing on the wire (smpCnt gaps) */
    _Atomic uint64_t frames;        /* SV frames accepted for this feeder */
    _Atomic uint64_t writer_gen;    /* bumped each time a writer (re)attaches */
    uint8_t pad[64 - 4 * 4 - 4 * 8 > 0 ? 64 - 4 * 4 - 4 * 8 : 1];
    midair_sample s[MIDAIR_RING_N];
} midair_ring;

static inline void midair_ring_init(midair_ring *r, uint32_t feeder)
{
    memset(r, 0, sizeof *r);
    r->magic = MIDAIR_RING_MAGIC;
    r->version = MIDAIR_RING_VERSION;
    r->feeder = feeder;
    r->n = MIDAIR_RING_N;
}

static inline bool midair_ring_valid(const midair_ring *r)
{
    return r->magic == MIDAIR_RING_MAGIC && r->version == MIDAIR_RING_VERSION && r->n == MIDAIR_RING_N;
}

/* Writer: append one sample. */
static inline void midair_ring_put(midair_ring *r, const midair_sample *s)
{
    uint64_t h = atomic_load_explicit(&r->head, memory_order_relaxed);
    r->s[h & MIDAIR_RING_MASK] = *s;
    atomic_store_explicit(&r->head, h + 1, memory_order_release);
}

/* Reader cursor. */
typedef struct {
    uint64_t tail;          /* next sample to read */
    uint64_t overrun;       /* samples the reader lost because the writer lapped it */
} midair_ring_reader;

/* Start reading at the current head (only new samples). */
static inline void midair_ring_reader_init(midair_ring_reader *rd, const midair_ring *r)
{
    rd->tail = atomic_load_explicit(&((midair_ring *)r)->head, memory_order_acquire);
    rd->overrun = 0;
}

/* Copy up to max samples. Returns how many were copied (0 when caught up). */
static inline unsigned midair_ring_get(midair_ring_reader *rd, midair_ring *r, midair_sample *out, unsigned max)
{
    uint64_t h = atomic_load_explicit(&r->head, memory_order_acquire);
    if (h - rd->tail > MIDAIR_RING_N - 64u) {
        /* too far behind: jump to a safe distance from the writer */
        uint64_t nt = h - (MIDAIR_RING_N - 64u);
        rd->overrun += nt - rd->tail;
        rd->tail = nt;
    }
    unsigned n = 0;
    while (rd->tail < h && n < max) {
        out[n] = r->s[rd->tail & MIDAIR_RING_MASK];
        n++;
        rd->tail++;
    }
    /* any slot the writer may have overwritten while we copied is discarded */
    atomic_thread_fence(memory_order_acquire);   /* the copies above complete before the re-check */
    uint64_t h2 = atomic_load_explicit(&r->head, memory_order_relaxed);
    if (h2 + 1u > MIDAIR_RING_N && n) {
        /* the writer may be storing index h2 right now: its slot is h2 - N's */
        uint64_t oldest_safe = h2 + 1u - MIDAIR_RING_N;
        uint64_t first = rd->tail - n;
        if (first < oldest_safe) {
            unsigned bad = (unsigned)(oldest_safe - first < n ? oldest_safe - first : n);
            memmove(out, out + bad, (size_t)(n - bad) * sizeof *out);
            rd->overrun += bad;
            n -= bad;
        }
    }
    return n;
}

#endif
