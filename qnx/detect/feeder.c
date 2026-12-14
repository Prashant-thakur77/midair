/* Per-feeder relay engine. See feeder.h. */
#include "feeder.h"

#include <math.h>
#include <string.h>

#define WARMUP_MS 70u           /* full DFT window, full superimposed window, 40 ms of memory */
#define HP_BASE_ALPHA 0.002     /* burst baseline, about 0.5 s */

static int32_t clamp32(int64_t v)
{
    if (v > INT32_MAX)
        return INT32_MAX;
    if (v < -INT32_MAX)
        return -INT32_MAX;
    return (int32_t)v;
}

void md_phase_channels(const int32_t row8[8], int32_t x[MD_NCH])
{
    x[MD_IA] = row8[0];
    x[MD_IB] = row8[1];
    x[MD_IC] = row8[2];
    x[MD_VA] = row8[4];
    x[MD_VB] = row8[5];
    x[MD_VC] = row8[6];
}

void md_feeder_init(md_feeder *f, const md_settings *s)
{
    memset(f, 0, sizeof *f);
    f->s = *s;
    for (unsigned c = 0; c < MD_NCH; c++)
        md_dft_init(&f->dft[c]);
    md_dft_init(&f->dft_res);
    for (unsigned p = 0; p < 3; p++) {
        md_hp_init(&f->hp[p]);
        md_oc51_init(&f->oc51[p]);
    }
    md_oc51_init(&f->oc51n);
    md_hif_init(&f->hif);
    f->oc_last_ms = -1;
    f->state = MD_ST_WARMUP;
}

void md_feeder_rearm(md_feeder *f)
{
    memset(&f->trip, 0, sizeof f->trip);
    for (unsigned p = 0; p < 3; p++)
        md_oc51_init(&f->oc51[p]);
    md_oc51_init(&f->oc51n);
    md_hif_init(&f->hif);
    f->bc46_ms = 0;
    f->state = MD_ST_HOLDOFF;
    f->holdoff_until_ms = f->ms + WARMUP_MS;
}

void md_feeder_disarm(md_feeder *f)
{
    if (f->state != MD_ST_TRIPPED)
        f->state = MD_ST_OPEN;
}

static bool midair_mode(const md_feeder *f)
{
    return f->s.mode == MD_MODE_FULL || f->s.mode == MD_MODE_SINGLE;
}

static bool do_trip(md_feeder *f, md_cause cause, uint8_t phases, uint64_t sample_event,
                    float margin, uint32_t path)
{
    f->trip.trip = true;
    f->trip.cause = cause;
    f->trip.phases = phases;
    f->trip.sample_event = sample_event;
    f->trip.sample_decision = f->n - 1;
    f->trip.margin = margin;
    f->trip.path = path;
    f->state = MD_ST_TRIPPED;
    return true;
}

static uint8_t fe_lost_now(const md_feeder *f, const md_farend *fe)
{
    uint8_t lost = 0;
    if (!fe)
        return 0;
    for (unsigned i = 0; i < fe->n_nodes && i < MD_MAX_FAREND; i++)
        if (fe->node[i].fresh && f->fe_prev_valid[i])
            lost |= (uint8_t)(f->fe_prev[i] & (uint8_t)~fe->node[i].present & fe->node[i].phases);
    return lost;
}

static void fe_track(md_feeder *f, const md_farend *fe)
{
    for (unsigned i = 0; i < MD_MAX_FAREND; i++) {
        bool ok = fe && i < fe->n_nodes && fe->node[i].fresh;
        f->fe_prev_valid[i] = ok;
        f->fe_prev[i] = ok ? fe->node[i].present : 0;
    }
}

static double di_threshold(const md_settings *s, double pre)
{
    double t = s->ev_di_frac * pre;
    return t > s->ev_di_min_a ? t : s->ev_di_min_a;
}

/* Close the open event with a verdict; returns true if it trips. */
static bool close_event(md_feeder *f, bool trip, md_cause cause, uint8_t phases, float margin, uint32_t path)
{
    md_decision d = { trip, cause, phases, f->ev_sample, f->n - 1, margin, path };
    f->last_event = d;
    if (f->n_events == 0) {
        f->first_event = d;
        md_features(f, f->feat);
        f->feat_valid = true;
    }
    f->n_events++;
    if (trip)
        return do_trip(f, cause, phases, f->ev_sample, margin, path);
    f->state = MD_ST_HOLDOFF;
    f->holdoff_until_ms = f->ms + f->s.holdoff_ms;
    return false;
}

static bool break_step(md_feeder *f, const md_farend *fe, uint8_t trig)
{
    const md_settings *s = &f->s;
    md_break_ctx *c = &f->ctx;

    if (f->state == MD_ST_NORMAL) {
        if (!trig)
            return false;
        f->state = MD_ST_EVENT;
        f->ev_ms = f->ms;
        f->ev_sample = f->n - 1;
        f->ev_trigger = trig;
        memcpy(f->pre, f->mem[(f->ms - MD_MEM_BACK_MS) % MD_MEM_MS], sizeof f->pre);
        f->burst_peak = 0.0;
        memset(f->delta_peak, 0, sizeof f->delta_peak);
        memset(c, 0, sizeof *c);
        for (unsigned i = 0; i < MD_MAX_FAREND; i++)
            c->fe_pre[i] = f->fe_prev_valid[i] ? f->fe_prev[i] : 0;
    }

    c->trigger = (uint8_t)(f->ev_trigger | trig);
    f->ev_trigger = c->trigger;
    c->ms_since_event = (uint32_t)(f->ms - f->ev_ms);
    bool steady = true;
    uint8_t dropped = 0;
    double vnom = s->nominal_v_ln;
    for (unsigned p = 0; p < 3; p++) {
        if (f->burst[p] > f->burst_peak)
            f->burst_peak = f->burst[p];
        if (f->delta_a[p] > f->delta_peak[p])
            f->delta_peak[p] = f->delta_a[p];
        c->i_pre[p] = md_abs(f->pre[MD_IA + p]);
        c->rise_pk_a[p] = f->rise_pk[p];
        c->i_now[p] = md_abs(f->ph[MD_IA + p]);
        double vp = md_abs(f->pre[MD_VA + p]), vn = md_abs(f->ph[MD_VA + p]);
        double base = vnom > 0.0 ? vnom : (vp > 1e-3 ? vp : 1e-3);
        c->v_pre_pu[p] = vp / base;
        c->v_now_pu[p] = vn / base;
        if (f->delta_a[p] > di_threshold(s, c->i_pre[p]))
            steady = false;
        double drop = c->i_pre[p] - c->i_now[p];
        double thr = s->drop_frac * c->i_pre[p];
        if (thr < s->drop_min_a)
            thr = s->drop_min_a;
        if (drop > thr)
            dropped |= (uint8_t)(1u << p);
    }
    c->burst_peak = f->burst_peak;
    c->steady = steady;
    c->dropped = dropped;
    c->v_healthy = c->v_now_pu[0] >= s->v_healthy_pu && c->v_now_pu[1] >= s->v_healthy_pu &&
                   c->v_now_pu[2] >= s->v_healthy_pu;
    c->oc_recent = f->oc_last_ms >= 0 && (int64_t)f->ms - f->oc_last_ms <= (int64_t)s->oc_lookback_ms;
    c->strict = false;
    c->farend = fe;

    bool far = s->mode == MD_MODE_FULL && fe && fe->n_nodes > 0;
    const md_break_method *m = far ? &md_break_far : &md_break_single;
    float margin = 0.0f;
    uint32_t path = 0;
    uint8_t phases = 0;
    md_bverdict v = m->judge(c, s, &margin, &path, &phases);
    md_cause cause = far ? MD_CAUSE_BREAK_FAREND : MD_CAUSE_BREAK_SINGLE;

    if (far && v == MD_BV_NOBREAK && s->full_single_fallback &&
        (path & (MD_PATH_FAREND_PRES | MD_PATH_FAREND_STALE)) &&
        !(path & (MD_PATH_OC_RECENT | MD_PATH_V_DIP))) {
        float m2 = 0.0f;
        uint32_t p2 = 0;
        uint8_t ph2 = 0;
        c->strict = true;
        md_bverdict v2 = md_break_single.judge(c, s, &m2, &p2, &ph2);
        c->strict = false;
        if (v2 == MD_BV_BREAK || v2 == MD_BV_WAIT) {
            v = v2;
            margin = m2;
            path |= p2;
            phases = ph2;
            cause = MD_CAUSE_BREAK_SINGLE;
        } else if (m2 < margin) {
            margin = m2;
        }
    }

    if (v == MD_BV_WAIT) {
        if (c->ms_since_event < s->deadline_ms)
            return false;
        path |= MD_PATH_DEADLINE;
        if (s->fire_season)
            return close_event(f, true, MD_CAUSE_BREAK_DEADLINE, dropped ? dropped : MD_PH_ALL, 0.0f, path);
        return close_event(f, false, MD_CAUSE_NONE, dropped, 0.0f, path);
    }
    if (v == MD_BV_BREAK)
        return close_event(f, true, cause, phases, margin, path);
    return close_event(f, false, MD_CAUSE_NONE, dropped, -margin, path);
}

static bool ms_tick(md_feeder *f, const md_farend *fe)
{
    const md_settings *s = &f->s;
    f->ms++;

    for (unsigned c = 0; c < MD_NCH; c++)
        f->ph[c] = md_dft_phasor(&f->dft[c], c < 3 ? MD_I_SCALE_A : MD_V_SCALE_V);
    f->ires = md_dft_phasor(&f->dft_res, MD_I_SCALE_A);
    md_seq(&f->ph[MD_IA], &f->i0, &f->i1, &f->i2);
    for (unsigned p = 0; p < 3; p++) {
        double sum = 0.0;
        for (unsigned k = 0; k < MD_HP_WIN; k++)
            sum += f->dsq[p][k];
        f->delta_a[p] = sqrt(sum / MD_HP_WIN) * MD_I_SCALE_A;
    }
    memcpy(f->mem[f->ms % MD_MEM_MS], f->ph, sizeof f->ph);

    if (f->state == MD_ST_TRIPPED || f->state == MD_ST_OPEN)
        return false;
    if (f->ms < 20u)
        return false;   /* the DFT window is not full yet */

    /* 50/51 and 50N/51N: in every mode, a complete relay */
    bool oc_pick = false;
    for (unsigned p = 0; p < 3; p++) {
        double i = md_abs(f->ph[MD_IA + p]);
        if (md_oc51_step(&f->oc51[p], i, s->oc51_pickup_a, s->oc51_tms, 0.001))
            return do_trip(f, MD_CAUSE_OC51, (uint8_t)(1u << p), f->n - 1, 0.0f, MD_PATH_OC_RECENT);
        if (s->oc50_pickup_a > 0.0 && i > s->oc50_pickup_a)
            return do_trip(f, MD_CAUSE_OC50, (uint8_t)(1u << p), f->n - 1, 0.0f, MD_PATH_OC_RECENT);
        oc_pick |= f->oc51[p].picked;
    }
    double ir = md_abs(f->ires);
    if (md_oc51_step(&f->oc51n, ir, s->oc51n_pickup_a, s->oc51n_tms, 0.001))
        return do_trip(f, MD_CAUSE_OC51N, MD_PH_ALL, f->n - 1, 0.0f, MD_PATH_OC_RECENT);
    if (s->oc50n_pickup_a > 0.0 && ir > s->oc50n_pickup_a)
        return do_trip(f, MD_CAUSE_OC50N, MD_PH_ALL, f->n - 1, 0.0f, MD_PATH_OC_RECENT);
    oc_pick |= f->oc51n.picked;

    /* baseline 2: I2/I1 broken-conductor element */
    if (s->mode == MD_MODE_BASE_46BC) {
        double i1 = md_abs(f->i1), i2 = md_abs(f->i2);
        if (i1 > s->bc46_i1_min_a && i2 > s->bc46_ratio * i1)
            f->bc46_ms++;
        else
            f->bc46_ms = 0;
        if (f->bc46_ms >= s->bc46_delay_ms && s->bc46_delay_ms > 0)
            return do_trip(f, MD_CAUSE_NEGSEQ_46BC, MD_PH_ALL, f->n - 1, 0.0f, 0);
    }

    if (f->ms < WARMUP_MS)
        return false;

    const md_cplx *pre = f->mem[(f->ms - MD_MEM_BACK_MS) % MD_MEM_MS];
    for (unsigned p = 0; p < 3; p++) {
        double now = md_abs(f->ph[MD_IA + p]), was = md_abs(pre[MD_IA + p]);
        double thr = s->fd_frac * was;
        if (thr < s->fd_min_a)
            thr = s->fd_min_a;
        if (now - was > thr)
            oc_pick = true;
        /* largest rise in the last fault_rise_ms (restarts from now when the old peak expires) */
        double rise = now - was > 0.0 ? now - was : 0.0;
        if (rise >= f->rise_pk[p] || (int64_t)f->ms - f->rise_ms[p] > (int64_t)s->fault_rise_ms) {
            f->rise_pk[p] = rise;
            f->rise_ms[p] = (int64_t)f->ms;
        }
        /* burst ratio against a slow baseline with a floor tied to the load */
        double floor_raw = 0.002 * 1.41421356 * now / MD_I_SCALE_A + 50.0;
        double base = f->hp_base[p] > floor_raw ? f->hp_base[p] : floor_raw;
        f->burst[p] = f->hp_a[p] / base;
    }
    if (oc_pick)
        f->oc_last_ms = (int64_t)f->ms;

    if (f->state == MD_ST_WARMUP) {
        for (unsigned p = 0; p < 3; p++)
            f->hp_base[p] = f->hp_a[p];
        fe_track(f, fe);
        f->state = MD_ST_NORMAL;
        return false;
    }

    /* second layer: once per cycle */
    if (midair_mode(f) && f->ms % 20u == 0u) {
        double h3 = md_dft_harmonic(&f->dft_res, 3, MD_I_SCALE_A);
        bool blocked = f->oc_last_ms >= 0 && (int64_t)f->ms - f->oc_last_ms <= (int64_t)s->hif_block_ms;
        if (md_hif_cycle(&f->hif, ir, h3, s) && !blocked)
            return do_trip(f, MD_CAUSE_HIF_GROUND, MD_PH_ALL,
                           f->n - 1 - 20u * MD_MS_SAMPLES * s->hif_confirm_cycles, 0.0f, MD_PATH_HIF);
    }

    if (!midair_mode(f))
        return false;

    if (f->state == MD_ST_HOLDOFF && f->ms >= f->holdoff_until_ms)
        f->state = MD_ST_NORMAL;

    uint8_t trig = 0;
    for (unsigned p = 0; p < 3; p++) {
        if (f->delta_a[p] > di_threshold(s, md_abs(pre[MD_IA + p])))
            trig |= MD_TRIG_CURRENT;
        if (f->burst[p] > s->ev_burst)
            trig |= MD_TRIG_BURST;
    }
    if (fe_lost_now(f, fe))
        trig |= MD_TRIG_FAREND;

    bool tripped = false;
    /* The hold-off after a no-break verdict mutes current-triggered events
     * only: a far-end node reporting a lost phase opens an event at once, while
     * it is still fresh (a node fed by the phase it watches may go silent next). */
    if (f->state == MD_ST_HOLDOFF && (trig & MD_TRIG_FAREND)) {
        f->state = MD_ST_NORMAL;
        trig = MD_TRIG_FAREND;
    }
    if (f->state == MD_ST_NORMAL || f->state == MD_ST_EVENT) {
        tripped = break_step(f, fe, f->state == MD_ST_EVENT ? (uint8_t)(trig & MD_TRIG_FAREND) : trig);
        /* the verdict covered the far-end picture as it is now: it is consumed */
        if (!tripped && f->state == MD_ST_HOLDOFF)
            fe_track(f, fe);
    }

    if (f->state == MD_ST_NORMAL || f->state == MD_ST_HOLDOFF) {
        for (unsigned p = 0; p < 3; p++)
            f->hp_base[p] += HP_BASE_ALPHA * (f->hp_a[p] - f->hp_base[p]);
        fe_track(f, fe);
    }
    return tripped;
}

bool md_feeder_sample(md_feeder *f, const int32_t x[MD_NCH], const md_farend *fe)
{
    uint64_t n = f->n;
    int64_t r = 0;
    for (unsigned c = 0; c < MD_NCH; c++)
        md_dft_push(&f->dft[c], x[c], n);
    for (unsigned p = 0; p < 3; p++) {
        int32_t xi = x[MD_IA + p];
        r += xi;
        f->hp_a[p] = md_hp_push(&f->hp[p], xi);
        unsigned k = (unsigned)(n % MD_N);
        double d = (double)xi - (double)f->hist[p][k];
        f->hist[p][k] = xi;
        f->dsq[p][n % MD_HP_WIN] = n >= MD_N ? d * d : 0.0;
    }
    md_dft_push(&f->dft_res, clamp32(r), n);
    f->n++;
    if (f->n % MD_MS_SAMPLES != 0)
        return false;
    return ms_tick(f, fe);
}
