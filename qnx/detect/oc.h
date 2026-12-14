/* 50/51 overcurrent elements, IEC 60255-151 standard inverse. */
#ifndef MIDAIR_OC_H
#define MIDAIR_OC_H

#include <stdbool.h>

/* IEC standard inverse operate time in seconds for multiple m of pickup.
 * Returns a negative value when m <= 1 (no operation). m is clamped at 20. */
double md_iec_si_time(double m, double tms);

/* Integrating time-overcurrent element. */
typedef struct {
    double acc;         /* fraction of the operate time used so far (operates at 1) */
    bool picked;        /* current above pickup on the last step */
} md_oc51;

void md_oc51_init(md_oc51 *e);
/* Advance by dt_s with current i_a. Returns true when the element operates.
 * Below 95 % of pickup the element resets at once; between 95 % and 100 % it holds. */
bool md_oc51_step(md_oc51 *e, double i_a, double pickup_a, double tms, double dt_s);

#endif
