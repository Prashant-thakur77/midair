/* lockoutd's decisions, without any I/O: lock states, the close rules, the
 * refusal codes, BLIND handling and the lock-file image. lockoutd.c wraps it
 * with the resource manager, the lock file, GOOSE and the GPIO line.
 *
 * Close executes only if ALL hold (ARCHITECTURE §3):
 *   1. the feeder is LOCKED or TRIPPED (or waiting for its line check)
 *   2. two different crew members confirmed within 60 s
 *   3. linecheck reported PASS for that feeder within the last 10 s
 *   4. the feeder is not BLIND
 *   5. the feeder's feederd is connected
 * and the breaker IED is healthy. */
#ifndef MIDAIR_LOCK_CORE_H
#define MIDAIR_LOCK_CORE_H

#include <stdbool.h>
#include <stdint.h>

#include "bkr.h"
#include "msgs.h"

#define LK_TOKEN_WINDOW_NS (60ull * 1000000000ull)
#define LK_LINECHECK_WINDOW_NS (10ull * 1000000000ull)
#define LK_PROBE_MAX_NS (250ull * 1000000ull)  /* one probe energises the line for at most 250 ms */
#define LK_MAX_CREW 16

/* causes that are not detector causes */
#define LK_CAUSE_BOOT_UNKNOWN 100   /* no valid lock file at boot: unknown is locked */
#define LK_CAUSE_BLIND 101          /* fire season: the feeder's relay went blind */
#define LK_CAUSE_LINECHECK_FAIL 102 /* the pre-close test found a phase missing */

/* What lockoutd must do after a call. */
typedef enum {
    LK_ACT_NONE = 0,
    LK_ACT_PERSIST = 1,         /* write the lock file (before replying) */
    LK_ACT_GOOSE = 2,           /* publish the new TRIP dataset */
    LK_ACT_LINECHECK = 4,       /* ask linecheck to test this feeder */
    LK_ACT_ALARM = 8,           /* raise an alarm (HMI, log) */
    LK_ACT_PROBE = 16           /* publish the new PROBE dataset */
} lk_action;

/* Per-feeder state that survives a crash, a reboot and a power cut. */
typedef struct {
    uint8_t state;              /* BKR_ST_* */
    uint8_t phases;
    uint16_t cause;
    int32_t span_hint;
    uint32_t evidence_id;
    uint32_t trips, closes;
    uint64_t since_wall_ns;
} lk_persist;

typedef struct {
    uint32_t crew_id;
    uint64_t t_ns;
} lk_token;

typedef struct {
    lk_persist p;
    bool feederd_seen;          /* a feederd has connected since lockoutd started */
    int feederd_conns;          /* live feederd connections */
    bool blind;
    uint64_t blind_since_ns;
    uint64_t blind_ms_total;
    lk_token tok[2];
    int n_tok;
    bool lc_pass;
    uint8_t lc_missing;
    uint64_t lc_t_ns;
    bool lc_requested;
    uint64_t probe_until_ns;    /* probe energise request in force until (0 = none) */
} lk_feeder;

typedef struct {
    uint32_t crew_id;
    uint32_t pin_hash;
} lk_crew;

typedef struct {
    unsigned n_feeders;
    bool fire_season;
    lk_feeder f[MIDAIR_MAX_FEEDERS];
    uint64_t generation;        /* of the lock-file image last written or read */
    lk_crew crew[LK_MAX_CREW];
    unsigned n_crew;
    bool breaker_healthy[MIDAIR_MAX_FEEDERS];
    bool breaker_closed[MIDAIR_MAX_FEEDERS];   /* 52a from the breaker IED (false until heard) */
} lk_core;

/* Start-up. persisted is the image read from the lock file, or NULL when no
 * valid copy exists: then every feeder starts LOCKED (unknown is locked). */
void lk_init(lk_core *c, unsigned n_feeders, bool fire_season, const lk_persist *persisted, uint64_t generation,
             uint64_t wall_ns);
int lk_add_crew(lk_core *c, uint32_t crew_id, uint32_t pin_hash);

/* Events. Each returns a status (0 or MIDAIR_REFUSE_*) and ORs lk_action bits into *act. */
int lk_trip(lk_core *c, const midair_trip_msg *m, uint64_t wall_ns, unsigned *act);
int lk_close_request(lk_core *c, int feeder, uint32_t crew_id, uint32_t pin_hash, uint64_t mono_ns,
                     uint64_t wall_ns, unsigned *act);
int lk_linecheck(lk_core *c, const midair_linecheck_msg *m, uint64_t mono_ns, uint64_t wall_ns, unsigned *act);
void lk_feederd_connected(lk_core *c, int feeder, uint64_t mono_ns, unsigned *act);
void lk_feederd_disconnected(lk_core *c, int feeder, uint64_t mono_ns, uint64_t wall_ns, unsigned *act);
void lk_breaker_health(lk_core *c, int feeder, bool healthy);
/* The breaker IED's 52a bit, for status only: no decision reads it. */
void lk_breaker_position(lk_core *c, int feeder, bool closed);
/* linecheck asks to energise (on) or release (off) the probe contact. Only
 * while the feeder waits for the line check that lockoutd asked for, and only
 * through a healthy breaker IED. Sets LK_ACT_PROBE when the PROBE bits change. */
int lk_probe(lk_core *c, int feeder, bool on, uint64_t mono_ns, unsigned *act);
/* PROBE dataset bits now. A request older than LK_PROBE_MAX_NS, or for a
 * feeder no longer waiting for its test, is dropped. */
uint8_t lk_probe_bits(lk_core *c, uint64_t mono_ns);

/* TRIP dataset bits: trip for every feeder not CLOSED_OK; close permit for CLOSED_OK ones. */
void lk_goose_bits(const lk_core *c, uint8_t *trip, uint8_t *close_permit);
void lk_status(const lk_core *c, int feeder, uint64_t mono_ns, midair_bkr_status *out);

/* Lock-file image: one copy. */
#define LK_IMAGE_MAGIC 0x4D444C4Bu      /* "MDLK" */
#define LK_IMAGE_VERSION 1u
typedef struct {
    uint32_t magic, version;
    uint64_t generation;
    uint32_t n_feeders, reserved;
    lk_persist f[MIDAIR_MAX_FEEDERS];
    uint32_t crc;                /* CRC32 of every byte before this field */
    uint32_t pad;
} lk_image;

void lk_image_make(const lk_core *c, uint64_t generation, lk_image *img);
bool lk_image_valid(const lk_image *img);
/* Pick the newest valid of two copies; returns 0 or 1, or -1 if neither is valid. */
int lk_image_pick(const lk_image *a, const lk_image *b);

#endif
