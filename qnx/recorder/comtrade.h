/* COMTRADE (IEEE C37.111-1999) ASCII writer for MIDAIR event records.
 *
 * Eight analog channels in 9-2LE order (Ia Ib Ic In Va Vb Vc Vn) and up to 16
 * digital channels. The 1999 ASCII format limits sample values to
 * -99999..99999, so each analog channel gets the smallest integer divisor
 * that keeps the record in range, folded into the channel multiplier: the
 * values a reader computes (a * value + b) are the 9-2LE values in amperes and
 * volts, rounded to that divisor. No heap: the caller owns every buffer. */
#ifndef MIDAIR_COMTRADE_H
#define MIDAIR_COMTRADE_H

#include <stdint.h>

#define CT_MAX_DIG 16

typedef struct {
    const char *station;        /* station_name */
    const char *device;         /* rec_dev_id */
    double line_hz;             /* nominal frequency */
    unsigned fs;                /* samples per second */
    uint64_t start_wall_ns;     /* wall-clock time of the first sample */
    uint32_t trigger_index;     /* index of the trigger sample within the record */
    unsigned n_dig;
    const char *dig_name[CT_MAX_DIG];
} ct_meta;

/* Sample i of the record: its 8 raw 9-2LE values and digital bits. */
typedef void (*ct_get_fn)(void *ctx, uint32_t i, int32_t v[8], uint16_t *dig);

/* Write path_base.cfg and path_base.dat for n samples. Returns 0 or -1. */
int ct_write(const char *path_base, const ct_meta *m, uint32_t n, ct_get_fn get, void *ctx);

/* Smallest divisor that keeps max_abs / divisor within the ASCII range. */
uint32_t ct_divisor(int64_t max_abs);

#endif
