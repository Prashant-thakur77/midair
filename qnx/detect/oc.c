/* 50/51 overcurrent elements. See oc.h. */
#include "oc.h"

#include <math.h>

double md_iec_si_time(double m, double tms)
{
    if (!(m > 1.0))
        return -1.0;
    if (m > 20.0)
        m = 20.0;
    return tms * 0.14 / (pow(m, 0.02) - 1.0);
}

void md_oc51_init(md_oc51 *e)
{
    e->acc = 0.0;
    e->picked = false;
}

bool md_oc51_step(md_oc51 *e, double i_a, double pickup_a, double tms, double dt_s)
{
    if (!(pickup_a > 0.0)) {
        e->acc = 0.0;
        e->picked = false;
        return false;
    }
    double m = i_a / pickup_a;
    if (m > 1.0) {
        e->picked = true;
        e->acc += dt_s / md_iec_si_time(m, tms);
    } else {
        e->picked = false;
        if (m < 0.95)
            e->acc = 0.0;
    }
    return e->acc >= 1.0;
}
