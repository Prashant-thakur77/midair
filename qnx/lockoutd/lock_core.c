/* lockoutd decisions. See lock_core.h. */
#include "lock_core.h"

#include <stddef.h>
#include <string.h>

#include "crc32.h"
#include "md_types.h"

static bool feeder_ok(const lk_core *c, int feeder)
{
    return feeder >= 1 && (unsigned)feeder <= c->n_feeders;
}

void lk_init(lk_core *c, unsigned n_feeders, bool fire_season, const lk_persist *persisted, uint64_t generation,
             uint64_t wall_ns)
{
    memset(c, 0, sizeof *c);
    c->n_feeders = n_feeders > MIDAIR_MAX_FEEDERS ? MIDAIR_MAX_FEEDERS : n_feeders;
    c->fire_season = fire_season;
    c->generation = generation;
    for (unsigned k = 0; k < MIDAIR_MAX_FEEDERS; k++) {
        c->breaker_healthy[k] = true;
        if (persisted) {
            c->f[k].p = persisted[k];
            /* a close that was waiting for its test does not survive a restart */
            if (c->f[k].p.state == BKR_ST_CLOSE_PENDING_TEST)
                c->f[k].p.state = BKR_ST_LOCKED;
        } else {
            c->f[k].p.state = BKR_ST_LOCKED;
            c->f[k].p.cause = LK_CAUSE_BOOT_UNKNOWN;
            c->f[k].p.span_hint = -1;
            c->f[k].p.since_wall_ns = wall_ns;
        }
    }
}

int lk_add_crew(lk_core *c, uint32_t crew_id, uint32_t pin_hash)
{
    if (c->n_crew >= LK_MAX_CREW || crew_id == 0)
        return -1;
    c->crew[c->n_crew].crew_id = crew_id;
    c->crew[c->n_crew].pin_hash = pin_hash;
    c->n_crew++;
    return 0;
}

static bool is_break_cause(uint16_t cause)
{
    return cause == MD_CAUSE_BREAK_FAREND || cause == MD_CAUSE_BREAK_SINGLE || cause == MD_CAUSE_BREAK_DEADLINE ||
           cause == MD_CAUSE_HIF_GROUND || cause == MD_CAUSE_NEGSEQ_46BC || cause == LK_CAUSE_BLIND;
}

static void clear_close(lk_feeder *f)
{
    f->n_tok = 0;
    f->lc_pass = false;
    f->lc_requested = false;
    f->probe_until_ns = 0;
}

int lk_trip(lk_core *c, const midair_trip_msg *m, uint64_t wall_ns, unsigned *act)
{
    if (!feeder_ok(c, m->feeder))
        return MIDAIR_REFUSE_FEEDER;
    lk_feeder *f = &c->f[m->feeder - 1];
    /* A trip is always obeyed. A break locks the feeder; an overcurrent trip leaves it TRIPPED.
     * A trip never downgrades LOCKED to TRIPPED. */
    uint8_t ns = is_break_cause(m->cause) ? BKR_ST_LOCKED : BKR_ST_TRIPPED;
    if (f->p.state == BKR_ST_LOCKED)
        ns = BKR_ST_LOCKED;
    f->p.state = ns;
    f->p.cause = m->cause;
    f->p.phases = m->phases;
    f->p.span_hint = m->span_hint;
    f->p.evidence_id = m->evidence_id;
    f->p.trips++;
    f->p.since_wall_ns = wall_ns;
    clear_close(f);
    *act |= LK_ACT_PERSIST | LK_ACT_GOOSE;
    return 0;
}

static const lk_crew *find_crew(const lk_core *c, uint32_t id)
{
    for (unsigned i = 0; i < c->n_crew; i++)
        if (c->crew[i].crew_id == id)
            return &c->crew[i];
    return NULL;
}

static void expire_tokens(lk_feeder *f, uint64_t now)
{
    int k = 0;
    for (int i = 0; i < f->n_tok; i++)
        if (now - f->tok[i].t_ns <= LK_TOKEN_WINDOW_NS)
            f->tok[k++] = f->tok[i];
    f->n_tok = k;
}

/* Rules 2-5 and breaker health; rule 1 is checked by the callers. */
static int close_allowed(const lk_core *c, int feeder, uint64_t now)
{
    const lk_feeder *f = &c->f[feeder - 1];
    if (f->blind)
        return MIDAIR_REFUSE_BLIND;
    if (f->feederd_conns <= 0)
        return MIDAIR_REFUSE_BLIND;
    if (f->n_tok < 2)
        return MIDAIR_REFUSE_TOKENS;
    if (!c->breaker_healthy[feeder - 1])
        return MIDAIR_REFUSE_BREAKER;   /* before the line check: no probe through an IED we cannot hear */
    if (!f->lc_pass || now - f->lc_t_ns > LK_LINECHECK_WINDOW_NS)
        return MIDAIR_REFUSE_LINECHECK;
    return 0;
}

static void do_close(lk_core *c, int feeder, uint64_t wall_ns, unsigned *act)
{
    lk_feeder *f = &c->f[feeder - 1];
    f->p.state = BKR_ST_CLOSED_OK;
    f->p.cause = 0;
    f->p.phases = 0;
    f->p.span_hint = -1;
    f->p.closes++;
    f->p.since_wall_ns = wall_ns;
    clear_close(f);
    *act |= LK_ACT_PERSIST | LK_ACT_GOOSE;
}

int lk_close_request(lk_core *c, int feeder, uint32_t crew_id, uint32_t pin_hash, uint64_t mono_ns,
                     uint64_t wall_ns, unsigned *act)
{
    if (!feeder_ok(c, feeder))
        return MIDAIR_REFUSE_FEEDER;
    lk_feeder *f = &c->f[feeder - 1];
    if (f->p.state == BKR_ST_CLOSED_OK)
        return MIDAIR_REFUSE_STATE;
    const lk_crew *cr = find_crew(c, crew_id);
    if (!cr || cr->pin_hash != pin_hash)
        return MIDAIR_REFUSE_PIN;
    expire_tokens(f, mono_ns);
    bool have = false;
    for (int i = 0; i < f->n_tok; i++)
        if (f->tok[i].crew_id == crew_id) {
            f->tok[i].t_ns = mono_ns;   /* the same person again refreshes, never counts twice */
            have = true;
        }
    if (!have) {
        if (f->n_tok == 2) {
            /* keep the newest one and this one */
            f->tok[0] = f->tok[0].t_ns > f->tok[1].t_ns ? f->tok[0] : f->tok[1];
            f->n_tok = 1;
        }
        f->tok[f->n_tok].crew_id = crew_id;
        f->tok[f->n_tok].t_ns = mono_ns;
        f->n_tok++;
    }
    if (f->blind || f->feederd_conns <= 0)
        return MIDAIR_REFUSE_BLIND;
    if (f->n_tok < 2)
        return MIDAIR_REFUSE_TOKENS;
    int r = close_allowed(c, feeder, mono_ns);
    if (r == MIDAIR_REFUSE_LINECHECK) {
        /* two people agree: run the pre-close test, close when it passes */
        if (f->p.state != BKR_ST_CLOSE_PENDING_TEST) {
            f->p.state = BKR_ST_CLOSE_PENDING_TEST;
            f->p.since_wall_ns = wall_ns;
            *act |= LK_ACT_PERSIST;
        }
        f->lc_requested = true;
        *act |= LK_ACT_LINECHECK;
        return MIDAIR_REFUSE_LINECHECK;
    }
    if (r != 0)
        return r;
    do_close(c, feeder, wall_ns, act);
    return 0;
}

int lk_linecheck(lk_core *c, const midair_linecheck_msg *m, uint64_t mono_ns, uint64_t wall_ns, unsigned *act)
{
    if (!feeder_ok(c, m->feeder))
        return MIDAIR_REFUSE_FEEDER;
    lk_feeder *f = &c->f[m->feeder - 1];
    if (!f->lc_requested || f->p.state != BKR_ST_CLOSE_PENDING_TEST)
        return MIDAIR_REFUSE_STATE;
    f->lc_requested = false;
    if (f->probe_until_ns)
        *act |= LK_ACT_PROBE;   /* the test is over: release the probe */
    f->probe_until_ns = 0;
    f->lc_pass = m->pass != 0;
    f->lc_missing = m->missing;
    f->lc_t_ns = mono_ns;
    if (!f->lc_pass) {
        f->p.state = BKR_ST_LOCKED;
        f->p.cause = LK_CAUSE_LINECHECK_FAIL;
        f->p.phases = m->missing;
        f->p.span_hint = m->span_hint;
        f->p.since_wall_ns = wall_ns;
        clear_close(f);
        f->lc_missing = m->missing;
        *act |= LK_ACT_PERSIST | LK_ACT_ALARM;
        return 0;
    }
    expire_tokens(f, mono_ns);
    int r = close_allowed(c, m->feeder, mono_ns);
    if (r != 0) {
        /* tokens expired or the relay went blind meanwhile: stay locked */
        f->p.state = BKR_ST_LOCKED;
        f->p.since_wall_ns = wall_ns;
        *act |= LK_ACT_PERSIST;
        return r;
    }
    do_close(c, m->feeder, wall_ns, act);
    return 0;
}

void lk_feederd_connected(lk_core *c, int feeder, uint64_t mono_ns, unsigned *act)
{
    if (!feeder_ok(c, feeder))
        return;
    lk_feeder *f = &c->f[feeder - 1];
    f->feederd_conns++;
    f->feederd_seen = true;
    if (f->blind) {
        f->blind = false;
        f->blind_ms_total += (mono_ns - f->blind_since_ns) / 1000000u;
        *act |= LK_ACT_ALARM;
    }
}

void lk_feederd_disconnected(lk_core *c, int feeder, uint64_t mono_ns, uint64_t wall_ns, unsigned *act)
{
    if (!feeder_ok(c, feeder))
        return;
    lk_feeder *f = &c->f[feeder - 1];
    if (f->feederd_conns > 0)
        f->feederd_conns--;
    if (f->feederd_conns > 0 || f->blind)
        return;
    f->blind = true;
    f->blind_since_ns = mono_ns;
    clear_close(f);
    if (f->p.state == BKR_ST_CLOSE_PENDING_TEST) {
        f->p.state = BKR_ST_LOCKED;
        *act |= LK_ACT_PERSIST;
    }
    *act |= LK_ACT_ALARM;
    if (c->fire_season && f->p.state == BKR_ST_CLOSED_OK) {
        midair_trip_msg m;
        memset(&m, 0, sizeof m);
        m.feeder = (uint8_t)feeder;
        m.phases = MD_PH_ALL;
        m.cause = LK_CAUSE_BLIND;
        m.span_hint = -1;
        lk_trip(c, &m, wall_ns, act);
    }
}

int lk_probe(lk_core *c, int feeder, bool on, uint64_t mono_ns, unsigned *act)
{
    if (!feeder_ok(c, feeder))
        return MIDAIR_REFUSE_FEEDER;
    lk_feeder *f = &c->f[feeder - 1];
    if (!on) {
        if (f->probe_until_ns)
            *act |= LK_ACT_PROBE;
        f->probe_until_ns = 0;
        return 0;
    }
    if (f->p.state != BKR_ST_CLOSE_PENDING_TEST || !f->lc_requested)
        return MIDAIR_REFUSE_STATE;
    if (!c->breaker_healthy[feeder - 1])
        return MIDAIR_REFUSE_BREAKER;
    if (!f->probe_until_ns)
        *act |= LK_ACT_PROBE;
    f->probe_until_ns = mono_ns + LK_PROBE_MAX_NS;
    return 0;
}

uint8_t lk_probe_bits(lk_core *c, uint64_t mono_ns)
{
    uint8_t bits = 0;
    for (unsigned k = 0; k < c->n_feeders; k++) {
        lk_feeder *f = &c->f[k];
        if (f->probe_until_ns && (mono_ns >= f->probe_until_ns || f->p.state != BKR_ST_CLOSE_PENDING_TEST))
            f->probe_until_ns = 0;
        if (f->probe_until_ns)
            bits |= (uint8_t)(1u << k);
    }
    return bits;
}

void lk_breaker_health(lk_core *c, int feeder, bool healthy)
{
    if (feeder_ok(c, feeder))
        c->breaker_healthy[feeder - 1] = healthy;
}

void lk_breaker_position(lk_core *c, int feeder, bool closed)
{
    if (feeder_ok(c, feeder))
        c->breaker_closed[feeder - 1] = closed;
}

void lk_goose_bits(const lk_core *c, uint8_t *trip, uint8_t *close_permit)
{
    *trip = 0;
    *close_permit = 0;
    for (unsigned k = 0; k < c->n_feeders; k++) {
        if (c->f[k].p.state == BKR_ST_CLOSED_OK)
            *close_permit |= (uint8_t)(1u << k);
        else
            *trip |= (uint8_t)(1u << k);
    }
}

void lk_status(const lk_core *c, int feeder, uint64_t mono_ns, midair_bkr_status *out)
{
    memset(out, 0, sizeof *out);
    if (!feeder_ok(c, feeder))
        return;
    const lk_feeder *f = &c->f[feeder - 1];
    out->feeder = (uint8_t)feeder;
    out->state = f->p.state;
    out->blind = f->blind;
    out->breaker_healthy = c->breaker_healthy[feeder - 1];
    out->breaker_closed = c->breaker_closed[feeder - 1];
    int n = 0;
    for (int i = 0; i < f->n_tok; i++)
        n += mono_ns - f->tok[i].t_ns <= LK_TOKEN_WINDOW_NS;
    out->tokens = (uint8_t)n;
    out->linecheck_pass = f->lc_pass && mono_ns - f->lc_t_ns <= LK_LINECHECK_WINDOW_NS;
    out->cause = f->p.cause;
    out->phases = f->p.phases;
    out->fire_season = c->fire_season;
    out->span_hint = f->p.span_hint;
    out->evidence_id = f->p.evidence_id;
    out->since_ns = f->p.since_wall_ns;
    out->blind_ms_total = f->blind_ms_total + (f->blind ? (mono_ns - f->blind_since_ns) / 1000000u : 0u);
    out->trips = f->p.trips;
    out->closes = f->p.closes;
}

void lk_image_make(const lk_core *c, uint64_t generation, lk_image *img)
{
    memset(img, 0, sizeof *img);
    img->magic = LK_IMAGE_MAGIC;
    img->version = LK_IMAGE_VERSION;
    img->generation = generation;
    img->n_feeders = c->n_feeders;
    for (unsigned k = 0; k < MIDAIR_MAX_FEEDERS; k++)
        img->f[k] = c->f[k].p;
    img->crc = crc32_update(0, img, offsetof(lk_image, crc));
}

bool lk_image_valid(const lk_image *img)
{
    return img->magic == LK_IMAGE_MAGIC && img->version == LK_IMAGE_VERSION &&
           img->n_feeders <= MIDAIR_MAX_FEEDERS && img->crc == crc32_update(0, img, offsetof(lk_image, crc));
}

int lk_image_pick(const lk_image *a, const lk_image *b)
{
    bool va = lk_image_valid(a), vb = lk_image_valid(b);
    if (va && vb)
        return a->generation >= b->generation ? 0 : 1;
    if (va)
        return 0;
    if (vb)
        return 1;
    return -1;
}
