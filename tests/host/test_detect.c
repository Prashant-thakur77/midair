/* Detection library tests: DSP against closed-form answers, IEC curve table,
 * settings table, both break methods table-driven, and the engine on
 * synthetic three-phase waveforms. */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "feeder.h"
#include "replay.h"
#include "settings.h"

#define PI 3.14159265358979323846

/* ---------- DSP ---------- */

static void test_dft(void)
{
    md_dft d;
    md_dft_init(&d);
    const double a = 100000.0, phi = 0.7;     /* peak 100 A in mA */
    for (uint64_t n = 0; n < 80; n++)
        md_dft_push(&d, (int32_t)lround(a * cos(2 * PI * (double)n / 80 + phi)), n);
    md_cplx p = md_dft_phasor(&d, 1.0);
    CHECK_NEAR(md_abs(p), a / sqrt(2.0), a * 1e-5);
    CHECK_NEAR(atan2(p.im, p.re), phi, 1e-5);
    CHECK_NEAR(md_dft_fund_at(&d, 80), a * cos(phi), a * 1e-5);
    CHECK_NEAR(md_dft_fund_at(&d, 100), a * cos(2 * PI * 100 / 80 + phi), a * 1e-5);

    /* stationary and drift-free: after many cycles the sums are bit-identical */
    int64_t re0 = d.re, im0 = d.im;
    for (uint64_t n = 80; n < 80 + 80 * 5000; n++)
        md_dft_push(&d, (int32_t)lround(a * cos(2 * PI * (double)n / 80 + phi)), n);
    CHECK(d.re == re0 && d.im == im0);

    /* random input: the running sums equal the direct sums over the window */
    srand(7);
    for (uint64_t n = 0; n < 200000; n++)
        md_dft_push(&d, (rand() % 2000001) - 1000000, n + 1000);
    md_dft e;
    md_dft_init(&e);
    for (unsigned k = 0; k < 80; k++)
        md_dft_push(&e, d.win[k], k);
    CHECK(d.re == e.re && d.im == e.im);

    /* harmonics: 3rd harmonic of 5 % */
    md_dft_init(&d);
    for (uint64_t n = 0; n < 160; n++) {
        double th = 2 * PI * (double)n / 80;
        md_dft_push(&d, (int32_t)lround(a * cos(th) + 0.05 * a * cos(3 * th + 1.0)), n);
    }
    CHECK_NEAR(md_dft_harmonic(&d, 3, 1.0), 0.05 * a / sqrt(2.0), a * 1e-5);
    CHECK_NEAR(md_dft_harmonic(&d, 1, 1.0), a / sqrt(2.0), a * 1e-5);
    CHECK_NEAR(md_abs(md_dft_phasor(&d, 1.0)), a / sqrt(2.0), a * 1e-5);

    /* clipping keeps the int64 sums safe for any int32 input */
    md_dft_init(&d);
    for (uint64_t n = 0; n < 1000; n++)
        md_dft_push(&d, (n & 1) ? INT32_MAX : -INT32_MAX, n);
    CHECK(d.win[0] == -MD_DFT_CLIP || d.win[0] == MD_DFT_CLIP);
}

static md_cplx polar(double m, double deg)
{
    md_cplx c = { m * cos(deg * PI / 180), m * sin(deg * PI / 180) };
    return c;
}

static void test_seq(void)
{
    md_cplx z, p, n;
    md_cplx pos[3] = { polar(1, 0), polar(1, -120), polar(1, 120) };
    md_seq(pos, &z, &p, &n);
    CHECK_NEAR(md_abs(p), 1.0, 1e-12);
    CHECK_NEAR(md_abs(n), 0.0, 1e-12);
    CHECK_NEAR(md_abs(z), 0.0, 1e-12);
    md_cplx neg[3] = { polar(1, 0), polar(1, 120), polar(1, -120) };
    md_seq(neg, &z, &p, &n);
    CHECK_NEAR(md_abs(n), 1.0, 1e-12);
    CHECK_NEAR(md_abs(p), 0.0, 1e-12);
    md_cplx zer[3] = { polar(2, 30), polar(2, 30), polar(2, 30) };
    md_seq(zer, &z, &p, &n);
    CHECK_NEAR(md_abs(z), 2.0, 1e-12);
    CHECK_NEAR(md_abs(p) + md_abs(n), 0.0, 1e-12);
    /* hand example: one phase only, Ia = 3 -> I0 = I1 = I2 = 1 */
    md_cplx one[3] = { polar(3, 0), polar(0, 0), polar(0, 0) };
    md_seq(one, &z, &p, &n);
    CHECK_NEAR(z.re, 1.0, 1e-12);
    CHECK_NEAR(p.re, 1.0, 1e-12);
    CHECK_NEAR(n.re, 1.0, 1e-12);
    /* open phase A of a balanced set: I1 = 2/3, I2 = 1/3 (magnitudes) */
    md_cplx open[3] = { polar(0, 0), polar(1, -120), polar(1, 120) };
    md_seq(open, &z, &p, &n);
    CHECK_NEAR(md_abs(p), 2.0 / 3, 1e-12);
    CHECK_NEAR(md_abs(n), 1.0 / 3, 1e-12);
    CHECK_NEAR(md_abs(z), 1.0 / 3, 1e-12);
}

static void test_hp(void)
{
    md_hp h;
    md_hp_init(&h);
    double out = 0, a = 100000.0, ms = 0.0;
    for (int n = 0; n < 400; n++) {
        out = md_hp_push(&h, (int32_t)lround(a * sin(2 * PI * n / 80)));
        if (n >= 320)
            ms += out * out / 80.0;    /* quarter-cycle windows averaged over a cycle */
    }
    double g = 4 * sin(PI / 80) * sin(PI / 80);   /* second-difference gain at 50 Hz */
    CHECK_NEAR(sqrt(ms), g * a / sqrt(2.0), g * a * 0.01);
    /* a 1 kHz tone passes with gain about 4 sin^2(pi/4) = 2 */
    md_hp_init(&h);
    for (int n = 0; n < 400; n++)
        out = md_hp_push(&h, (int32_t)lround(1000.0 * sin(2 * PI * n / 4 + 0.3)));
    CHECK_NEAR(out, 2.0 * 1000.0 / sqrt(2.0), 60.0);
}

/* ---------- 50/51 ---------- */

static void test_oc(void)
{
    /* IEC 60255-151 standard inverse, TMS = 1 */
    CHECK_NEAR(md_iec_si_time(2.0, 1.0), 10.029, 0.005);
    CHECK_NEAR(md_iec_si_time(5.0, 1.0), 4.279, 0.005);
    CHECK_NEAR(md_iec_si_time(10.0, 1.0), 2.971, 0.005);
    CHECK_NEAR(md_iec_si_time(20.0, 1.0), 2.267, 0.005);
    CHECK_NEAR(md_iec_si_time(40.0, 1.0), md_iec_si_time(20.0, 1.0), 1e-12);
    CHECK(md_iec_si_time(1.0, 1.0) < 0);
    CHECK(md_iec_si_time(0.5, 1.0) < 0);

    md_oc51 e;
    md_oc51_init(&e);
    int ms = 0;
    while (!md_oc51_step(&e, 200.0, 100.0, 0.1, 0.001) && ms < 5000)
        ms++;
    CHECK_NEAR(ms + 1, 1003, 2);       /* 0.1 * 10.029 s */
    /* below 95 % of pickup resets, between 95 and 100 % holds */
    md_oc51_init(&e);
    for (int i = 0; i < 500; i++)
        md_oc51_step(&e, 200.0, 100.0, 0.1, 0.001);
    double held = e.acc;
    md_oc51_step(&e, 97.0, 100.0, 0.1, 0.001);
    CHECK_NEAR(e.acc, held, 1e-12);
    md_oc51_step(&e, 90.0, 100.0, 0.1, 0.001);
    CHECK(e.acc == 0.0);
    CHECK(!md_oc51_step(&e, 1e9, 0.0, 0.1, 0.001));   /* pickup 0 disables */
}

/* ---------- settings ---------- */

static void test_settings(void)
{
    md_settings s;
    double v;
    md_settings_default(&s);
    CHECK(md_settings_set(&s, "oc51_pickup_a", 321.5) == 0 && s.oc51_pickup_a == 321.5);
    CHECK(md_settings_set(&s, "single_w3", -2.5) == 0 && s.single_w[3] == -2.5);
    CHECK(md_settings_set(&s, "single_phase_max_a2", 40.0) == 0 && s.single_phase_max_a[2] == 40.0);
    CHECK(md_settings_set(&s, "deadline_ms", 150.0) == 0 && s.deadline_ms == 150);
    CHECK(md_settings_set(&s, "deadline_ms", 70000.0) == -1);
    CHECK(md_settings_set(&s, "deadline_ms", 1.5) == -1);
    CHECK(md_settings_set(&s, "fire_season", 2.0) == -1);
    CHECK(md_settings_set(&s, "fire_season", 1.0) == 0 && s.fire_season);
    CHECK(md_settings_set(&s, "mode", 4.0) == -1);
    CHECK(md_settings_set(&s, "mode", 3.0) == 0 && s.mode == MD_MODE_BASE_46BC);
    CHECK(md_settings_set(&s, "nonexistent", 1.0) == -1);
    CHECK(md_settings_set(&s, "oc51_tms", NAN) == -1);
    CHECK(md_settings_get(&s, "single_w3", &v) == 0 && v == -2.5);
    CHECK(md_settings_get(&s, "nonexistent", &v) == -1);
    unsigned n = 0;
    while (md_settings_name(n))
        n++;
    CHECK(n == 47);
    CHECK(strcmp(md_cause_name(MD_CAUSE_BREAK_FAREND), "break_farend") == 0);
    CHECK(strcmp(md_cause_name((md_cause)99), "unknown") == 0);
}

/* ---------- break methods, table-driven ---------- */

typedef struct {
    const char *name;
    uint32_t ms;
    uint8_t dropped;
    bool oc, vh, steady;
    uint8_t fe_pre, fe_present;
    bool fresh;
    md_bverdict want;
    uint32_t want_bits;
} far_row;

static void test_break_far(void)
{
    md_settings s;
    md_settings_default(&s);
    const far_row rows[] = {
        { "lost phase A", 20, MD_PH_A, false, true, true, 7, 6, true, MD_BV_BREAK, MD_PATH_FAREND_LOST },
        { "lost before current settles", 8, 0, false, true, false, 7, 6, true, MD_BV_BREAK, MD_PATH_FAREND_LOST },
        { "lost too early to rule out a fault", 2, 0, false, true, false, 7, 6, true, MD_BV_WAIT, 0 },
        { "lost but overcurrent", 20, MD_PH_A, true, true, true, 7, 6, true, MD_BV_NOBREAK, MD_PATH_OC_RECENT },
        { "lost but voltage dip", 20, MD_PH_A, false, false, true, 7, 6, true, MD_BV_NOBREAK, MD_PATH_V_DIP },
        { "present: wait for the window", 30, MD_PH_A, false, true, true, 7, 7, true, MD_BV_WAIT, 0 },
        { "present after window: load change", 60, MD_PH_A, false, true, true, 7, 7, true, MD_BV_NOBREAK, MD_PATH_FAREND_PRES },
        { "stale node: no coverage", 30, MD_PH_A, false, true, true, 7, 6, false, MD_BV_NOBREAK, MD_PATH_FAREND_STALE },
        { "no drop, before window", 30, 0, false, true, true, 7, 7, true, MD_BV_WAIT, 0 },
        { "no drop after window", 60, 0, false, true, true, 7, 7, true, MD_BV_NOBREAK, MD_PATH_NO_DROP },
        { "not steady yet", 30, MD_PH_A, false, true, false, 7, 7, true, MD_BV_WAIT, 0 },
        { "was not present before: not a loss", 20, MD_PH_A, false, true, true, 6, 6, true, MD_BV_WAIT, 0 },
    };
    for (size_t i = 0; i < sizeof rows / sizeof rows[0]; i++) {
        const far_row *r = &rows[i];
        md_farend fe;
        memset(&fe, 0, sizeof fe);
        fe.n_nodes = 1;
        fe.node[0].phases = MD_PH_ALL;
        fe.node[0].fresh = r->fresh;
        fe.node[0].present = r->fe_present;
        fe.node[0].v_thr = 4000.0f;
        for (int p = 0; p < 3; p++)
            fe.node[0].rms_v[p] = (r->fe_present >> p & 1) ? 7000.0f : 500.0f;
        md_break_ctx c;
        memset(&c, 0, sizeof c);
        c.ms_since_event = r->ms;
        c.dropped = r->dropped;
        c.oc_recent = r->oc;
        c.v_healthy = r->vh;
        c.steady = r->steady;
        c.fe_pre[0] = r->fe_pre;
        c.farend = &fe;
        float m = 0;
        uint32_t path = 0;
        uint8_t ph = 0;
        md_bverdict v = md_break_far.judge(&c, &s, &m, &path, &ph);
        if (v != r->want || (path & r->want_bits) != r->want_bits)
            fprintf(stderr, "far row '%s': verdict %d path 0x%x\n", r->name, v, path);
        CHECK(v == r->want);
        CHECK((path & r->want_bits) == r->want_bits);
        if (v == MD_BV_BREAK) {
            CHECK(ph == (r->fe_pre & ~r->fe_present));
            CHECK(m > 0.8f);          /* 500 V against a 4000 V threshold */
        }
    }
}

static void test_break_single(void)
{
    md_settings s;
    md_settings_default(&s);
    md_break_ctx c;
    memset(&c, 0, sizeof c);
    c.ms_since_event = 40;
    c.steady = true;
    c.v_healthy = true;
    c.i_pre[0] = c.i_pre[1] = c.i_pre[2] = 100.0;
    c.i_now[0] = 10.0;
    c.i_now[1] = c.i_now[2] = 100.0;
    c.dropped = MD_PH_A;
    c.burst_peak = 20.0;
    float m;
    uint32_t path;
    uint8_t ph;
    double f[MD_SINGLE_W];
    md_single_features(&c, &s, f);
    CHECK_NEAR(f[MD_SF_DROP_FRAC], 0.9, 1e-12);
    CHECK_NEAR(f[MD_SF_BURST], log10(20.0), 1e-12);
    CHECK_NEAR(f[MD_SF_OTHERS], 0.0, 1e-12);
    CHECK(f[MD_SF_BIAS] == 1.0);
    /* default weights: 0.9 + 1.30 > 1.0 */
    CHECK(md_break_single.judge(&c, &s, &m, &path, &ph) == MD_BV_BREAK);
    CHECK(ph == MD_PH_A && (path & MD_PATH_SINGLE_ENDED) && (path & MD_PATH_BURST));
    CHECK_NEAR(m, 0.9 + log10(20.0) - 1.0, 1e-5);
    /* strict fallback threshold 2.0 refuses the same evidence */
    c.burst_peak = 5.0;     /* 0.9 + 0.70 = 1.6: above 1.0, below the strict 2.0 */
    CHECK(md_break_single.judge(&c, &s, &m, &path, &ph) == MD_BV_BREAK);
    c.strict = true;
    CHECK(md_break_single.judge(&c, &s, &m, &path, &ph) == MD_BV_NOBREAK);
    c.strict = false;
    /* small drop, no burst: load change */
    c.i_now[0] = 80.0;
    c.burst_peak = 1.0;
    c.strict = false;
    md_bverdict v = md_break_single.judge(&c, &s, &m, &path, &ph);
    if (v != MD_BV_NOBREAK)
        fprintf(stderr, "single small drop: verdict %d margin %g path 0x%x\n", v, (double)m, path);
    CHECK(v == MD_BV_NOBREAK);
    /* three-phase drop is never a single conductor */
    c.i_now[0] = c.i_now[1] = c.i_now[2] = 5.0;
    c.dropped = MD_PH_ALL;
    c.burst_peak = 50.0;
    CHECK(md_break_single.judge(&c, &s, &m, &path, &ph) == MD_BV_NOBREAK && (path & MD_PATH_THREE_PHASE));
    /* overcurrent and voltage dip refuse; too early waits */
    c.dropped = MD_PH_A;
    c.oc_recent = true;
    CHECK(md_break_single.judge(&c, &s, &m, &path, &ph) == MD_BV_NOBREAK && (path & MD_PATH_OC_RECENT));
    c.oc_recent = false;
    c.v_healthy = false;
    CHECK(md_break_single.judge(&c, &s, &m, &path, &ph) == MD_BV_NOBREAK && (path & MD_PATH_V_DIP));
    c.v_healthy = true;
    c.ms_since_event = 10;
    CHECK(md_break_single.judge(&c, &s, &m, &path, &ph) == MD_BV_WAIT);
}

/* Cleared-fault rule: a rise on the lost phase beyond the other phases vetoes;
 * a rise shared by every phase (a motor starting) does not, nor does a bare
 * overcurrent flag once the rule is on. */
static void test_fault_rise(void)
{
    md_settings s;
    md_settings_default(&s);
    s.fault_rise_a = 50.0;
    md_farend fe;
    memset(&fe, 0, sizeof fe);
    fe.n_nodes = 1;
    fe.node[0].phases = MD_PH_ALL;
    fe.node[0].fresh = true;
    fe.node[0].present = MD_PH_B | MD_PH_C;
    fe.node[0].v_thr = 4000.0f;
    fe.node[0].rms_v[0] = 300.0f;
    fe.node[0].rms_v[1] = fe.node[0].rms_v[2] = 7000.0f;
    md_break_ctx c;
    memset(&c, 0, sizeof c);
    c.ms_since_event = 20;
    c.dropped = MD_PH_A;
    c.v_healthy = true;
    c.steady = true;
    c.fe_pre[0] = MD_PH_ALL;
    c.farend = &fe;
    float m = 0;
    uint32_t path = 0;
    uint8_t ph = 0;
    /* fault on A cleared by a fuse: A rose 250 A, the others did not */
    c.rise_pk_a[0] = 250.0;
    CHECK(md_break_far.judge(&c, &s, &m, &path, &ph) == MD_BV_NOBREAK);
    CHECK((path & MD_PATH_FAULT_RISE) != 0 && m > 0.0f);
    /* motor inrush on every phase, then A breaks: shared rise, still a break */
    c.rise_pk_a[1] = c.rise_pk_a[2] = 240.0;
    CHECK(md_break_far.judge(&c, &s, &m, &path, &ph) == MD_BV_BREAK && ph == MD_PH_A);
    CHECK((path & MD_PATH_FAULT_RISE) == 0);
    /* the overcurrent flag alone no longer vetoes; with the rule off it does */
    c.rise_pk_a[0] = c.rise_pk_a[1] = c.rise_pk_a[2] = 0.0;
    c.oc_recent = true;
    CHECK(md_break_far.judge(&c, &s, &m, &path, &ph) == MD_BV_BREAK);
    s.fault_rise_a = 0.0;
    CHECK(md_break_far.judge(&c, &s, &m, &path, &ph) == MD_BV_NOBREAK && (path & MD_PATH_OC_RECENT));
    /* a small excess is a break, with a margin that shows how near the rule came */
    s.fault_rise_a = 50.0;
    c.oc_recent = false;
    c.rise_pk_a[0] = 40.0;
    CHECK(md_break_far.judge(&c, &s, &m, &path, &ph) == MD_BV_BREAK);
    CHECK(m > 0.15f && m < 0.25f);
    /* a two-phase node: C went with the fuse before the event, B follows now;
     * the fault rise on C still counts */
    c.rise_pk_a[0] = c.rise_pk_a[1] = 0.0;
    c.rise_pk_a[2] = 900.0;
    c.dropped = MD_PH_B;
    fe.node[0].phases = MD_PH_B | MD_PH_C;
    fe.node[0].present = 0;
    c.fe_pre[0] = MD_PH_B;
    CHECK(md_break_far.judge(&c, &s, &m, &path, &ph) == MD_BV_NOBREAK && (path & MD_PATH_FAULT_RISE));
    CHECK(strcmp(md_path_name(16), "fault_rise") == 0 && md_path_name(MD_PATH_BITS) == NULL);
}

/* ---------- engine on synthetic waveforms ---------- */

typedef struct {
    double i_pre[3], i_post[3];     /* RMS A */
    double v_post_pu[3];
    double t_event, t_end;
    double burst_a;                 /* HF burst on dropped phases at the event, peak A */
    int fe_nodes;
    uint8_t fe_lost;                /* bits lost at the far end after the event */
    double fe_delay_s;
    bool fe_silent_after;           /* node stops sending at the event */
    double hif_a;                   /* random clipped arc on phase A after t_event, A RMS approx */
    double open_at, close_at;       /* breaker reported open / closed again (s), 0 = never */
} scen;

static const double VLN = 2400.0;

static int run_scen(const md_settings *s, const scen *sc, md_decision *out, md_feeder *fo)
{
    static md_feeder f;
    md_farend fe;
    memset(&fe, 0, sizeof fe);
    fe.n_nodes = (uint8_t)sc->fe_nodes;
    for (int k = 0; k < sc->fe_nodes; k++) {
        fe.node[k].phases = MD_PH_ALL;
        fe.node[k].v_thr = (float)(0.6 * VLN);
    }
    md_feeder_init(&f, s);
    uint64_t n_end = (uint64_t)(sc->t_end * MD_FS_HZ);
    double last_msg = -1.0;
    unsigned seed = 12345;
    double arc_scale = 1.0;
    bool switched[3] = { false, false, false };
    double prev_c[3] = { 0, 0, 0 };
    for (uint64_t n = 0; n < n_end; n++) {
        double t = (double)n / MD_FS_HZ;
        bool after = t >= sc->t_event;
        int32_t x[MD_NCH];
        for (int p = 0; p < 3; p++) {
            double th = 2 * PI * 50 * t - p * 2 * PI / 3;
            /* currents change at their next zero crossing, as a switch or a break interrupts */
            double cz = cos(th - 0.3);
            if (after && !switched[p] && (cz == 0.0 || (cz > 0) != (prev_c[p] > 0)))
                switched[p] = true;
            prev_c[p] = cz;
            double irms = switched[p] ? sc->i_post[p] : sc->i_pre[p];
            double i = sqrt(2.0) * irms * cos(th - 0.3);
            if (after && sc->burst_a > 0 && sc->i_post[p] < sc->i_pre[p] && t < sc->t_event + 0.005)
                i += sc->burst_a * sin(2 * PI * 900 * t) * exp(-(t - sc->t_event) / 0.002);
            if (p == 0 && after && sc->hif_a > 0) {
                if (fmod(t, 0.02) < 1.0 / MD_FS_HZ) {
                    seed = seed * 1103515245u + 12345u;
                    arc_scale = 0.8 + 0.4 * (double)((seed >> 16) & 0x7fff) / 32767.0;
                }
                double vc = sqrt(2.0) * cos(th);
                double clip_ = 0.3 * arc_scale;
                double ia = vc > clip_ ? vc - clip_ : (vc < -clip_ ? vc + clip_ : 0.0);
                i += sc->hif_a * 1.6 * ia * arc_scale;
            }
            double vpu = after ? sc->v_post_pu[p] : 1.0;
            x[MD_IA + p] = (int32_t)lround(i / MD_I_SCALE_A);
            x[MD_VA + p] = (int32_t)lround(sqrt(2.0) * VLN * vpu * cos(th) / MD_V_SCALE_V);
        }
        /* far-end: a message every 4 ms */
        bool silent = sc->fe_silent_after && after;
        if (sc->fe_nodes && !silent && t - last_msg >= 0.004) {
            last_msg = t;
            for (int k = 0; k < sc->fe_nodes; k++) {
                uint8_t pres = MD_PH_ALL;
                if (t >= sc->t_event + sc->fe_delay_s && k == 0)
                    pres = (uint8_t)(MD_PH_ALL & ~sc->fe_lost);
                fe.node[k].present = pres;
                for (int p = 0; p < 3; p++)
                    fe.node[k].rms_v[p] = (pres >> p & 1) ? (float)VLN : 100.0f;
                fe.node[k].fresh = true;
            }
        }
        for (int k = 0; k < sc->fe_nodes; k++)
            fe.node[k].fresh = (t - last_msg) * 1e6 <= s->farend_fresh_us;
        if (sc->open_at > 0 && t >= sc->open_at && !(sc->close_at > 0 && t >= sc->close_at))
            md_feeder_disarm(&f);
        if (sc->close_at > 0 && n == (uint64_t)(sc->close_at * MD_FS_HZ))
            md_feeder_rearm(&f);
        if (md_feeder_sample(&f, x, sc->fe_nodes ? &fe : NULL)) {
            *out = f.trip;
            if (fo)
                *fo = f;
            return 1;
        }
    }
    memset(out, 0, sizeof *out);
    if (fo)
        *fo = f;
    return 0;
}

static scen base_scen(void)
{
    scen sc;
    memset(&sc, 0, sizeof sc);
    for (int p = 0; p < 3; p++) {
        sc.i_pre[p] = sc.i_post[p] = 100.0;
        sc.v_post_pu[p] = 1.0;
    }
    sc.t_event = 0.5;
    sc.t_end = 1.2;
    return sc;
}

static double dec_ms(const md_decision *d, const scen *sc)
{
    return ((double)d->sample_decision / MD_FS_HZ - sc->t_event) * 1000.0;
}

static void test_engine(void)
{
    md_settings s;
    md_decision d;
    md_settings_default(&s);
    s.oc51_pickup_a = 300.0;

    /* steady load: nothing happens, in every mode */
    scen sc = base_scen();
    sc.fe_nodes = 1;
    for (int mode = 0; mode < 4; mode++) {
        md_settings sm = s;
        sm.mode = (md_mode)mode;
        CHECK(run_scen(&sm, &sc, &d, NULL) == 0);
    }

    /* broken conductor on phase A, far end loses A 15 ms later: trip in the air */
    sc = base_scen();
    sc.i_post[0] = 30.0;
    sc.fe_nodes = 2;
    sc.fe_lost = MD_PH_A;
    sc.fe_delay_s = 0.015;
    CHECK(run_scen(&s, &sc, &d, NULL) == 1);
    CHECK(d.cause == MD_CAUSE_BREAK_FAREND);
    CHECK(d.phases == MD_PH_A);
    CHECK((d.path & MD_PATH_FAREND_LOST) != 0);
    CHECK(dec_ms(&d, &sc) > 14.0 && dec_ms(&d, &sc) < 30.0);

    /* the same current drop with the far end still present: load change, no trip */
    sc.fe_lost = 0;
    md_feeder fo;
    CHECK(run_scen(&s, &sc, &d, &fo) == 0);
    CHECK(fo.n_events >= 1 && !fo.first_event.trip);
    CHECK((fo.first_event.path & MD_PATH_FAREND_PRES) != 0);
    CHECK(fo.feat_valid);

    /* a far-end loss with no current change still trips (light load behind the break) */
    sc = base_scen();
    sc.fe_nodes = 1;
    sc.fe_lost = MD_PH_B;
    sc.fe_delay_s = 0.0;
    CHECK(run_scen(&s, &sc, &d, NULL) == 1 && d.cause == MD_CAUSE_BREAK_FAREND && d.phases == MD_PH_B);
    CHECK((d.path & MD_PATH_FAREND_EVENT) != 0);

    /* breaker reported open before the far end changes: held off, no trip */
    sc.open_at = 0.3;
    CHECK(run_scen(&s, &sc, &d, &fo) == 0 && fo.state == MD_ST_OPEN);
    /* closed again: re-armed, and the same change after the hold-off trips */
    sc.close_at = 0.35;
    sc.t_event = 1.0;
    sc.t_end = 1.5;
    CHECK(run_scen(&s, &sc, &d, NULL) == 1 && d.cause == MD_CAUSE_BREAK_FAREND);
    /* a latched trip stays latched when the breaker opens */
    md_feeder lt;
    md_feeder_init(&lt, &s);
    lt.state = MD_ST_TRIPPED;
    md_feeder_disarm(&lt);
    CHECK(lt.state == MD_ST_TRIPPED);

    /* a fault: current x5, far end sags on A; 51 trips, the break detector does not */
    sc = base_scen();
    sc.i_post[0] = 500.0;
    sc.v_post_pu[0] = 0.7;
    sc.fe_nodes = 1;
    sc.fe_lost = MD_PH_A;
    sc.fe_delay_s = 0.01;
    sc.t_end = 3.0;
    CHECK(run_scen(&s, &sc, &d, NULL) == 1);
    CHECK(d.cause == MD_CAUSE_OC51);
    /* IEC SI at M = 500/300, TMS 0.1: 1.34 s */
    CHECK_NEAR(dec_ms(&d, &sc), 1000.0 * md_iec_si_time(500.0 / 300.0, 0.1), 25.0);

    /* stale far end (node silent): no far-end trip; fallback off -> no trip */
    sc = base_scen();
    sc.i_post[0] = 30.0;
    sc.fe_nodes = 1;
    sc.fe_silent_after = true;
    CHECK(run_scen(&s, &sc, &d, &fo) == 0);
    CHECK((fo.first_event.path & MD_PATH_FAREND_STALE) != 0);
    /* with the strict single-ended fallback and a burst it trips, marked single-ended */
    md_settings sf = s;
    sf.full_single_fallback = true;
    sc.burst_a = 400.0;
    CHECK(run_scen(&sf, &sc, &d, NULL) == 1 && d.cause == MD_CAUSE_BREAK_SINGLE);
    CHECK((d.path & MD_PATH_SINGLE_ENDED) != 0);

    /* single-ended mode, no far-end nodes */
    md_settings ss = s;
    ss.mode = MD_MODE_SINGLE;
    sc = base_scen();
    sc.i_post[0] = 10.0;
    sc.burst_a = 400.0;
    CHECK(run_scen(&ss, &sc, &d, NULL) == 1 && d.cause == MD_CAUSE_BREAK_SINGLE && d.phases == MD_PH_A);
    CHECK(dec_ms(&d, &sc) < 60.0);
    sc.i_post[0] = 85.0;    /* 15 % drop, no burst */
    sc.burst_a = 0.0;
    CHECK(run_scen(&ss, &sc, &d, NULL) == 0);

    /* a phase lost at the far end during the hold-off after a no-break verdict
     * opens an event at once (the hold-off swallowed it before) */
    sc = base_scen();
    sc.i_post[0] = 30.0;
    sc.fe_nodes = 1;
    sc.fe_lost = MD_PH_A;
    sc.fe_delay_s = 0.10;       /* verdict FAREND_PRES at 60 ms, hold-off to 160 ms */
    CHECK(run_scen(&s, &sc, &d, &fo) == 1 && d.cause == MD_CAUSE_BREAK_FAREND && d.phases == MD_PH_A);
    CHECK((fo.first_event.path & MD_PATH_FAREND_PRES) != 0);
    CHECK((d.path & MD_PATH_FAREND_EVENT) != 0);
    CHECK(dec_ms(&d, &sc) > 100.0 && dec_ms(&d, &sc) < 130.0);

    /* deadline: window longer than the deadline keeps the verdict open */
    md_settings sd = s;
    sd.decide_window_ms = 400;
    sd.deadline_ms = 150;
    sc = base_scen();
    sc.i_post[0] = 30.0;
    sc.fe_nodes = 1;
    CHECK(run_scen(&sd, &sc, &d, &fo) == 0);
    CHECK((fo.first_event.path & MD_PATH_DEADLINE) != 0);
    sd.fire_season = true;
    CHECK(run_scen(&sd, &sc, &d, NULL) == 1 && d.cause == MD_CAUSE_BREAK_DEADLINE);
    CHECK_NEAR((double)(d.sample_decision - d.sample_event) / 4.0, 150.0, 1.0);
    CHECK(dec_ms(&d, &sc) < 170.0);

    /* baseline modes never use the break detector */
    md_settings b1 = s;
    b1.mode = MD_MODE_BASE_51;
    sc = base_scen();
    sc.i_post[0] = 30.0;
    sc.fe_nodes = 1;
    sc.fe_lost = MD_PH_A;
    CHECK(run_scen(&b1, &sc, &d, &fo) == 0 && fo.n_events == 0);

    /* baseline 2: open phase gives I2/I1 = 0.5 > 0.25 for 500 ms */
    md_settings b2 = s;
    b2.mode = MD_MODE_BASE_46BC;
    sc = base_scen();
    sc.i_post[0] = 0.0;
    sc.t_end = 1.5;
    CHECK(run_scen(&b2, &sc, &d, NULL) == 1 && d.cause == MD_CAUSE_NEGSEQ_46BC);
    CHECK_NEAR(dec_ms(&d, &sc), 520.0, 15.0);

    /* second layer: a randomly varying clipped arc on phase A */
    sc = base_scen();
    sc.hif_a = 15.0;
    sc.t_event = 0.6;
    sc.t_end = 2.0;
    md_settings sh = s;
    sh.mode = MD_MODE_SINGLE;
    CHECK(run_scen(&sh, &sc, &d, NULL) == 1);
    CHECK(d.cause == MD_CAUSE_HIF_GROUND || d.cause == MD_CAUSE_BREAK_SINGLE);
    CHECK(d.cause == MD_CAUSE_HIF_GROUND);
    CHECK(run_scen(&b1, &sc, &d, NULL) == 0);

    /* determinism: same input, same decision */
    sc = base_scen();
    sc.i_post[0] = 30.0;
    sc.fe_nodes = 1;
    sc.fe_lost = MD_PH_A;
    sc.fe_delay_s = 0.02;
    md_decision d1, d2;
    run_scen(&s, &sc, &d1, NULL);
    run_scen(&s, &sc, &d2, NULL);
    CHECK(memcmp(&d1, &d2, sizeof d1) == 0);
}

static void test_replay(void)
{
    /* 1 s of balanced load, phase C opens at 0.5 s; far end loses C at 0.52 s */
    enum { N = 4000 };
    static int32_t rows[N * 8];
    for (int n = 0; n < N; n++) {
        double t = (double)n / MD_FS_HZ;
        for (int p = 0; p < 3; p++) {
            double th = 2 * PI * 50 * t - p * 2 * PI / 3;
            double irms = (p == 2 && t >= 0.5) ? 0.0 : 80.0;
            rows[n * 8 + p] = (int32_t)lround(sqrt(2.0) * irms * cos(th) / MD_I_SCALE_A);
            rows[n * 8 + 4 + p] = (int32_t)lround(sqrt(2.0) * VLN * cos(th) / MD_V_SCALE_V);
        }
        rows[n * 8 + 3] = 123456;   /* ground truth slots must be ignored */
        rows[n * 8 + 7] = 1;
    }
    static md_vpres_msg msgs[300];
    uint32_t nv = 0;
    for (double t = 0.001; t < 1.0 && nv < 300; t += 0.004) {
        md_vpres_msg *m = &msgs[nv++];
        m->t_ns = (uint64_t)(t * 1e9);
        m->node = 0;
        m->present = t >= 0.52 ? 3 : 7;
        for (int p = 0; p < 3; p++)
            m->rms_mv[p] = (m->present >> p & 1) ? 2400000 : 0;
    }
    md_settings s;
    md_settings_default(&s);
    md_farend_cfg cfg = { 1, { 7, 0, 0, 0 }, { 1440.0f, 0, 0, 0 } };
    md_replay_result r;
    CHECK(md_replay(&s, &cfg, rows, N, msgs, nv, &r) == 0);
    CHECK(r.trip.trip && r.trip.cause == MD_CAUSE_BREAK_FAREND && r.trip.phases == MD_PH_C);
    CHECK(r.trip.sample_decision >= 2080 && r.trip.sample_decision < 2120);
    CHECK(r.feat_valid && r.n_events == 1);
    CHECK(r.n_closed == 0);   /* the only event tripped: nothing nearer a trip to report */
    CHECK(r.samples == r.trip.sample_decision + 1);
    /* In/Vn slots carry anything: same result with them zeroed */
    for (int n = 0; n < N; n++)
        rows[n * 8 + 3] = rows[n * 8 + 7] = 0;
    md_replay_result r2;
    CHECK(md_replay(&s, &cfg, rows, N, msgs, nv, &r2) == 0);
    CHECK(memcmp(&r.trip, &r2.trip, sizeof r.trip) == 0);
    /* bad arguments */
    CHECK(md_replay(NULL, &cfg, rows, N, msgs, nv, &r) == -1);
    md_farend_cfg bad = cfg;
    bad.n_nodes = 5;
    CHECK(md_replay(&s, &bad, rows, N, msgs, nv, &r) == -1);
}

int main(void)
{
    test_dft();
    test_seq();
    test_hp();
    test_oc();
    test_settings();
    test_break_far();
    test_break_single();
    test_engine();
    test_replay();
    test_fault_rise();
    return check_report("test_detect");
}
