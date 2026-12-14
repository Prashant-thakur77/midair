/* Messages between MIDAIR processes. Fixed size, no pointers.
 * On QNX these travel as devctl() payloads on /dev/breaker/Fn (feederd, crewd,
 * linecheck -> lockoutd) and as pulses (samplerd -> feederd). The host build
 * carries the same structs over a local socket. */
#ifndef MIDAIR_MSGS_H
#define MIDAIR_MSGS_H

#include <stdint.h>

#define MIDAIR_MAX_FEEDERS 8

/* Pulse codes (QNX: _PULSE_CODE_MINAVAIL + n) */
#define MIDAIR_PULSE_SAMPLES   1   /* samplerd -> feederd: new samples in the ring */
#define MIDAIR_PULSE_BKR       2   /* samplerd -> lockoutd: BKR dataset changed */
#define MIDAIR_PULSE_TICK      3   /* timer tick */
#define MIDAIR_PULSE_LINECHECK 13  /* lockoutd -> linecheck: run the pre-close test, value = feeder */

/* Who is talking to lockoutd. On QNX the security type is checked as well;
 * the role here only selects which commands the connection may send. */
typedef enum {
    MIDAIR_ROLE_NONE = 0,
    MIDAIR_ROLE_FEEDER = 1,
    MIDAIR_ROLE_CREW = 2,
    MIDAIR_ROLE_LINECHECK = 3,
    MIDAIR_ROLE_OBSERVER = 4
} midair_role;

/* DCMD_BKR_TRIP payload (feederd -> lockoutd). Reply comes after the lock file
 * is synced and the GOOSE TRIP is on the wire. */
typedef struct {
    uint8_t feeder;          /* 1..8 */
    uint8_t phases;          /* MD_PH_* */
    uint16_t cause;          /* md_cause */
    uint32_t path;           /* MD_PATH_* */
    uint64_t sample_event;
    uint64_t sample_decision;
    uint64_t cycles_decision; /* ClockCycles() at the decision */
    uint32_t evidence_id;
    int32_t span_hint;       /* -1 unknown */
} midair_trip_msg;

/* DCMD_BKR_CLOSE_REQUEST payload (crewd -> lockoutd). */
typedef struct {
    uint8_t feeder;
    uint8_t reserved[3];
    uint32_t crew_id;        /* identifies the crew member */
    uint32_t pin_hash;       /* hash of the PIN entered at the HMI */
} midair_close_msg;

/* DCMD_BKR_LINECHECK_RESULT payload (linecheck -> lockoutd). */
typedef struct {
    uint8_t feeder;
    uint8_t pass;            /* 1 = all phases present at the far end */
    uint8_t missing;         /* MD_PH_* missing at the far end */
    uint8_t reserved;
    int32_t span_hint;
    uint64_t done_ns;
} midair_linecheck_msg;

/* DCMD_BKR_PROBE payload (linecheck -> lockoutd). lockoutd publishes the
 * GOOSE PROBE dataset itself: only it and samplerd touch the network. */
typedef struct {
    uint8_t feeder;
    uint8_t on;              /* 1 = energise through the limiting resistor, 0 = release */
    uint8_t reserved[2];
} midair_probe_msg;

/* Reply to every lockoutd command: a result and, on refusal, a reason. */
typedef struct {
    int32_t result;          /* 0 accepted, otherwise a MIDAIR_REFUSE_* code */
    uint32_t state;          /* lock state after the command */
    uint64_t ack_ns;         /* when lockoutd finished (monotonic ns) */
} midair_reply;

#endif
