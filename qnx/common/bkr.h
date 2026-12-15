/* /dev/breaker client and command codes.
 *
 * QNX: lockoutd is a resource manager at /dev/breaker/F1..F8; commands are
 * devctl() calls on an open file descriptor. Host: the same commands travel
 * over the "lockoutd" IPC server, with the feeder number in the request.
 * Either way a request returns only after lockoutd has finished: for a trip,
 * after the lock file is synced and the GOOSE TRIP is on the wire. */
#ifndef MIDAIR_BKR_H
#define MIDAIR_BKR_H

/* How lockoutd is reached: on QNX as the resource manager /dev/breaker/Fn. The host build and the monolith use
 * a named channel; QNX does not let a process open() a path it serves itself, and the monolith is one process. */
#if defined(__QNX__) && !defined(MIDAIR_MONOLITH)
#define BKR_RESMGR 1
#else
#define BKR_RESMGR 0
#endif

#include <stdint.h>

#include "msgs.h"

/* command codes (on QNX wrapped in __DIOT/__DIOTF, see lockoutd) */
#define BKR_CMD_TRIP 1           /* feederd: midair_trip_msg */
#define BKR_CMD_CLOSE_REQUEST 2  /* crewd: midair_close_msg */
#define BKR_CMD_STATUS 3         /* anyone: reply midair_bkr_status */
#define BKR_CMD_LINECHECK 4      /* linecheck: midair_linecheck_msg */
#define BKR_CMD_HELLO 5          /* client says which role it speaks for */
#define BKR_CMD_PROBE 6          /* linecheck: midair_probe_msg, energise or release the probe contact */

/* refusal codes (negative statuses) */
#define MIDAIR_REFUSE_ROLE        (-1)  /* this connection may not send this command */
#define MIDAIR_REFUSE_STATE       (-2)  /* close asked but the feeder is not tripped or locked */
#define MIDAIR_REFUSE_TOKENS      (-3)  /* fewer than two different crew confirmations in 60 s */
#define MIDAIR_REFUSE_LINECHECK   (-4)  /* no line-check PASS in the last 10 s */
#define MIDAIR_REFUSE_BLIND       (-5)  /* the feeder's relay is blind */
#define MIDAIR_REFUSE_FEEDER      (-6)  /* bad feeder number or not this connection's feeder */
#define MIDAIR_REFUSE_STORAGE     (-7)  /* lock file could not be written: nothing changed */
#define MIDAIR_REFUSE_BAD         (-8)  /* malformed request */
#define MIDAIR_REFUSE_PIN         (-9)  /* crew PIN does not match */
#define MIDAIR_REFUSE_BREAKER     (-10) /* breaker IED unhealthy or not answering */

/* lock states */
#define BKR_ST_CLOSED_OK 0
#define BKR_ST_TRIPPED 1
#define BKR_ST_LOCKED 2
#define BKR_ST_CLOSE_PENDING_TEST 3

typedef struct {
    uint8_t feeder, state, blind, breaker_closed;
    uint8_t breaker_healthy, tokens, linecheck_pass, reserved;
    uint16_t cause;
    uint8_t phases, fire_season;
    int32_t span_hint;
    uint32_t evidence_id;
    uint64_t since_ns;          /* wall clock of the last state change */
    uint64_t blind_ms_total;
    uint32_t trips, closes;
} midair_bkr_status;

typedef struct {
    uint8_t role;               /* midair_role */
    uint8_t feeder;             /* for feederd: the feeder it protects */
    uint8_t reserved[2];
} midair_hello_msg;

/* PIN hash kept in the crew file and sent in a close request: FNV-1a over the
 * crew id (4 bytes, little endian) then the PIN digits. Not a password store:
 * the HMI and lockoutd are on the same box; it keeps PINs out of logs. */
uint32_t midair_pin_hash(uint32_t crew_id, const char *pin);

typedef struct bkr_conn bkr_conn;

/* Open a connection for one feeder in a role. NULL if lockoutd is not there. */
bkr_conn *bkr_open(int feeder, midair_role role);
/* Send a command; returns 0 or a MIDAIR_REFUSE_* code, or -1000 if lockoutd is gone. */
int bkr_cmd(bkr_conn *c, int cmd, const void *req, unsigned len, void *reply, unsigned rlen);
void bkr_close(bkr_conn *c);

#endif
