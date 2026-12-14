/* Far-end voltage presence. See fe_logic.h. */
#include "fe_logic.h"

#include <string.h>

uint32_t fe_isqrt64(uint64_t x)
{
    uint64_t r = 0, bit = 1ull << 62;
    while (bit > x)
        bit >>= 2;
    while (bit) {
        if (x >= r + bit) {
            x -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
        bit >>= 2;
    }
    return (uint32_t)r;
}

void fe_init(fe_state *s, const fe_cfg *c)
{
    memset(s, 0, sizeof *s);
    s->c = *c;
    if (s->c.pu_thr_milli == 0)
        s->c.pu_thr_milli = 600;
    int64_t thr = (int64_t)s->c.v_ln_nom_mv * s->c.pu_thr_milli / 1000;
    s->thr_ln_sq = thr * thr * FE_HALF;
    s->thr_ll_sq = 3 * s->thr_ln_sq;
}

static uint8_t evaluate(fe_state *s)
{
    bool ok[3];
    for (int p = 0; p < 3; p++) {
        ok[p] = ((s->c.phases >> p) & 1u) && s->sq[p] > s->thr_ln_sq;
        s->rms_mv[p] = (int32_t)fe_isqrt64((uint64_t)(s->sq[p] / FE_HALF));
    }
    /* line-to-line pairs: 0 = AB, 1 = BC, 2 = CA. Only a pair whose phases
     * both have full magnitude is tested: two healthy-looking phases with a
     * low voltage between them are an open phase back-fed in step with its
     * neighbour (either could be the open one). A phase that is simply dead
     * fails its own test and must not take its healthy neighbour with it. */
    static const int pa[3] = { 0, 1, 2 }, pb[3] = { 1, 2, 0 };
    bool mag[3] = { ok[0], ok[1], ok[2] };
    for (int k = 0; k < 3; k++) {
        int a = pa[k], b = pb[k];
        if (!mag[a] || !mag[b])
            continue;
        if (!(s->ll[k] > s->thr_ll_sq)) {
            ok[a] = false;
            ok[b] = false;
        }
    }
    uint8_t pres = 0;
    for (int p = 0; p < 3; p++)
        if (ok[p])
            pres |= (uint8_t)(1u << p);
    return pres;
}

unsigned fe_sample(fe_state *s, const int32_t v[3])
{
    unsigned out = 0;
    for (int p = 0; p < 3; p++)
        s->sq[p] += (int64_t)v[p] * v[p];
    int64_t d0 = (int64_t)v[0] - v[1], d1 = (int64_t)v[1] - v[2], d2 = (int64_t)v[2] - v[0];
    s->ll[0] += d0 * d0;
    s->ll[1] += d1 * d1;
    s->ll[2] += d2 * d2;
    if (++s->n == FE_HALF) {
        uint8_t pres = evaluate(s);
        s->evals++;
        if (s->evaluated && pres != s->present) {
            out |= FE_SEND | FE_CHANGED;
            s->changes++;
        }
        s->present = pres;
        s->evaluated = true;
        memset(s->sq, 0, sizeof s->sq);
        memset(s->ll, 0, sizeof s->ll);
        s->n = 0;
    }
    if (++s->since_send >= FE_PERIOD) {
        if (s->evaluated)
            out |= FE_SEND;
        s->since_send = 0;
    }
    return out;                 /* fixed 4 ms grid plus sends on change, as in the simulator */
}
