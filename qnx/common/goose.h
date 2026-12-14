/* IEC 61850-8-1 GOOSE for the MIDAIR datasets. Ethertype 0x88B8,
 * dst 01-0C-CD-01-00-xx. Zero allocation. */
#ifndef MIDAIR_GOOSE_H
#define MIDAIR_GOOSE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "sv.h"

#define GOOSE_ETHERTYPE   0x88B8u
#define GOOSE_STR_MAX     64
#define GOOSE_MAX_DATA    16

/* MIDAIR APPIDs */
#define GOOSE_APPID_TRIP   0x0001u
#define GOOSE_APPID_BKR    0x0002u
#define GOOSE_APPID_PROBE  0x0003u
#define GOOSE_APPID_VPRES(feeder, node) ((uint16_t)(0x1000u + ((unsigned)(feeder) << 4) + (unsigned)(node)))

typedef enum { GD_BOOL = 0, GD_BITS, GD_INT, GD_UINT, GD_RAW } goose_dtype;
#define GOOSE_RAW_MAX 16

typedef struct {
    goose_dtype type;
    uint8_t nbits;          /* GD_BITS: number of bits (1..32) */
    union {
        bool b;
        uint32_t bits;      /* GD_BITS: bit i (0 = first transmitted bit) */
        int32_t i;
        uint32_t u;
        struct {
            uint8_t tag;        /* GD_RAW: any other primitive Data element, kept as bytes */
            uint8_t len;
            uint8_t bytes[GOOSE_RAW_MAX];
        } raw;
    } v;
} goose_data;

typedef struct {
    eth61850_hdr hdr;
    char gocbref[GOOSE_STR_MAX + 1];
    char datset[GOOSE_STR_MAX + 1];
    char goid[GOOSE_STR_MAX + 1];
    uint32_t tal_ms;
    uint8_t t[8];               /* UtcTime */
    uint32_t stnum;
    uint32_t sqnum;
    bool test;
    uint32_t confrev;
    bool ndscom;
    uint8_t n_data;
    goose_data data[GOOSE_MAX_DATA];
} goose_frame;

enum {
    GOOSE_OK = 0,
    GOOSE_ERR_SHORT = -1,
    GOOSE_ERR_ETHERTYPE = -2,
    GOOSE_ERR_LENGTH = -3,
    GOOSE_ERR_BER = -4,
    GOOSE_ERR_TAG = -5,
    GOOSE_ERR_FIELD = -6,
    GOOSE_ERR_COUNT = -7,
    GOOSE_ERR_SPACE = -8,
    GOOSE_ERR_DATASET = -9
};

int goose_encode(const goose_frame *f, uint8_t *buf, size_t cap);
int goose_decode(const uint8_t *buf, size_t len, goose_frame *out);

void goose_mac(uint8_t low, uint8_t mac[6]);
/* UtcTime from nanoseconds since the Unix epoch (24-bit fraction, quality 0x0A = 10 bits accuracy). */
void goose_utc_from_ns(uint64_t ns, uint8_t t[8]);
uint64_t goose_utc_to_ns(const uint8_t t[8]);

/* ---- MIDAIR datasets ---- */
#define MIDAIR_FEEDERS 8

/* TRIP (relay -> breaker IED): [trip bits F1..F8, close-permit bits F1..F8] */
typedef struct { uint8_t trip; uint8_t close_permit; } ds_trip;
/* BKR (breaker IED -> relay): [52a bits F1..F8 (1 = closed), IED healthy] */
typedef struct { uint8_t closed; bool healthy; } ds_bkr;
/* VPRES (far end -> relay): [Va, Vb, Vc present, RMS Va, Vb, Vc in mV] */
typedef struct { uint8_t present; int32_t rms_mv[3]; } ds_vpres;
/* PROBE (relay -> breaker IED): [probe-energise request bits F1..F8] */
typedef struct { uint8_t probe; } ds_probe;

void ds_trip_put(goose_frame *f, const ds_trip *d);
int ds_trip_get(const goose_frame *f, ds_trip *d);
void ds_bkr_put(goose_frame *f, const ds_bkr *d);
int ds_bkr_get(const goose_frame *f, ds_bkr *d);
void ds_vpres_put(goose_frame *f, const ds_vpres *d);
int ds_vpres_get(const goose_frame *f, ds_vpres *d);
void ds_probe_put(goose_frame *f, const ds_probe *d);
int ds_probe_get(const goose_frame *f, ds_probe *d);

/* ---- Retransmission schedule ----
 * On change: stNum+1, sqNum 0, send at once, then after 2, 4, 8, 16 ... ms
 * up to the heartbeat. Each repeat increments sqNum. TAL is twice the time to
 * the next frame plus 10 ms. */
typedef struct {
    uint32_t stnum;
    uint32_t sqnum;
    uint32_t interval_ms;       /* time from the frame just sent to the next one */
    uint32_t heartbeat_ms;
    uint64_t next_due_ns;
} goose_retx;

void goose_retx_init(goose_retx *r, uint32_t heartbeat_ms, uint64_t now_ns);
/* State changed: returns with r ready to send immediately. */
void goose_retx_change(goose_retx *r, uint64_t now_ns);
/* True if a frame is due at now_ns. */
bool goose_retx_due(const goose_retx *r, uint64_t now_ns);
/* Fill stnum/sqnum/tal for the frame being sent now and schedule the next. */
void goose_retx_sent(goose_retx *r, goose_frame *f, uint64_t now_ns);

#endif
