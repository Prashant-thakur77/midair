/* Shared-memory tables between MIDAIR processes. Each table has one writer;
 * readers never write. Records are published with a sequence counter
 * (odd while the writer is inside, even when stable). */
#ifndef MIDAIR_TABLES_H
#define MIDAIR_TABLES_H

#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "md_types.h"
#include "msgs.h"

#define MIDAIR_TABLE_MAGIC 0x4D445442u     /* "MDTB" */

/* seqlock helpers */
/* Every block has exactly one writer. A writer killed between begin and end
 * leaves the counter odd, and shared memory outlives it: if the restarted
 * writer simply added 1 it would invert the parity, and every reader would
 * fail from then on. So begin always makes the counter odd (and different),
 * and end always makes it even, whatever the last writer left. */
static inline void mt_seq_begin(_Atomic uint32_t *s)
{
    uint32_t v = atomic_load_explicit(s, memory_order_relaxed);
    atomic_store_explicit(s, (v + 1u) | 1u, memory_order_relaxed);
    atomic_thread_fence(memory_order_release);
}

static inline void mt_seq_end(_Atomic uint32_t *s)
{
    atomic_thread_fence(memory_order_release);
    uint32_t v = atomic_load_explicit(s, memory_order_relaxed);
    atomic_store_explicit(s, (v | 1u) + 1u, memory_order_relaxed);
}

/* Copy n bytes from src guarded by seq; retries while a write is in progress.
 * Returns false if it could not get a stable copy in a few tries. */
static inline bool mt_seq_read(const _Atomic uint32_t *s, void *dst, const void *src, size_t n)
{
    for (int tries = 0; tries < 64; tries++) {
        uint32_t a = atomic_load_explicit((_Atomic uint32_t *)s, memory_order_acquire);
        if (a & 1u)
            continue;
        memcpy(dst, src, n);
        atomic_thread_fence(memory_order_acquire);
        uint32_t b = atomic_load_explicit((_Atomic uint32_t *)s, memory_order_relaxed);
        if (a == b)
            return true;
    }
    return false;
}

/* samplerd -> edged: last VPRES per (feeder, node). */
typedef struct {
    _Atomic uint32_t seq;
    uint8_t present;
    uint8_t valid;
    uint8_t pad[2];
    int32_t rms_mv[3];
    uint32_t stnum, sqnum;
    uint64_t rx_ns;             /* monotonic receive time */
    uint64_t count;
} midair_vpres_slot;

typedef struct {
    uint32_t magic;
    uint32_t pad;
    midair_vpres_slot slot[MIDAIR_MAX_FEEDERS][MD_MAX_FAREND];
} midair_vpres_table;

/* edged -> feederd: far-end state per feeder, refreshed every millisecond. */
typedef struct {
    uint32_t magic;
    uint32_t pad;
    _Atomic uint64_t heartbeat_ns;  /* edged's last refresh; stale -> feeders treat every node as stale */
    struct {
        _Atomic uint32_t seq;
        uint32_t pad;
        md_farend fe;
    } f[MIDAIR_MAX_FEEDERS];
} midair_farend_table;

/* samplerd -> lockoutd: breaker IED status from GOOSE BKR. */
typedef struct {
    uint32_t magic;
    uint32_t pad;
    struct {
        _Atomic uint32_t seq;
        uint8_t closed, healthy, valid, pad;
        uint32_t stnum;
        uint64_t rx_ns;
    } b[MIDAIR_MAX_FEEDERS];
} midair_bkr_table;

/* feederd -> readers (crewd, recorder, labeller): status of one feeder. */
typedef struct {
    uint32_t magic;
    uint32_t feeder;
    _Atomic uint32_t seq;
    uint32_t state;             /* md_state */
    uint64_t heartbeat_ns;
    uint64_t samples;
    uint64_t lost_samples;      /* gaps seen in the ring */
    uint64_t deadline_misses;   /* samples processed more than 1 ms after arrival */
    uint64_t max_latency_ns;
    float i_rms[3], v_rms[3];
    float i_ang[3], v_ang[3];   /* degrees */
    float i0, i1, i2;
    uint8_t mode, farend_nodes, farend_fresh, pad;
    uint32_t n_events;
    md_decision last_event;
    md_decision trip;
    uint32_t evidence_id;
    float features[40];         /* at the last event's verdict */
    /* For the recorder: ring index (midair_ring head count) of the sample at
     * which the last trip / last event verdict was reached, and a hash of the
     * settings in force. */
    uint32_t trip_seq;          /* trips decided since feederd started */
    uint32_t settings_crc;      /* CRC-32 of "name=value" lines of every setting */
    uint64_t trip_ring_pos;
    uint64_t trip_cycles;       /* ClockCycles (host: monotonic ns) at the trip decision */
    uint64_t event_ring_pos;
    uint64_t ring_gen;          /* ring writer generation these positions belong to */
} midair_status;

#endif
