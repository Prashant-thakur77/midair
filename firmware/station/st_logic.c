/* Station box breaker logic. See st_logic.h. */
#include "st_logic.h"

#include <string.h>

void st_init(st_state *s, const st_cfg *c, uint64_t now_us)
{
    memset(s, 0, sizeof *s);
    s->c = *c;
    if (s->c.probe_ms == 0)
        s->c.probe_ms = 200;
    s->closed = false;          /* power-up open: the relay decides when to close */
    s->hw = ST_HW_UNKNOWN;
    s->hw_level = -1;
    s->hw_last_edge_us = now_us;
    s->alarms = ST_AL_NEVER_HEARD;
    s->publish = true;
}

static bool relay_lost(const st_state *s)
{
    if (s->alarms & (ST_AL_GOOSE_LOST | ST_AL_NEVER_HEARD))
        return true;
    return s->c.hw_line_wired && s->hw == ST_HW_STATIC;
}

static void do_open(st_state *s, uint64_t now_us, uint8_t reason)
{
    if (s->closed) {
        s->closed = false;
        s->opens++;
        s->publish = true;
        if (s->tm_open && s->tm.t_open_us == 0) {
            s->tm.t_open_us = now_us;
            s->tm.open_reason = reason;
        }
    }
}

static void evaluate(st_state *s, uint64_t now_us)
{
    bool hw_trip = s->c.hw_line_wired && s->hw == ST_HW_TRIP;
    bool lost = relay_lost(s);
    if (s->closed) {
        if (s->goose_seen && s->trip_bit && !(s->alarms & ST_AL_GOOSE_LOST))
            do_open(s, now_us, ST_OPEN_GOOSE);
        else if (hw_trip)
            do_open(s, now_us, ST_OPEN_HWLINE);
        else if (s->c.fire_season && lost)
            do_open(s, now_us, ST_OPEN_RELAY_LOST);
        return;
    }
    bool alive = s->goose_seen && !(s->alarms & ST_AL_GOOSE_LOST);
    bool hw_ok = !s->c.hw_line_wired || s->hw == ST_HW_OK || (!s->c.fire_season && s->hw != ST_HW_TRIP);
    if (alive && !s->trip_bit && s->permit_bit && !hw_trip && hw_ok && !s->probing) {
        s->closed = true;
        s->closes++;
        s->publish = true;
    }
}

void st_on_trip(st_state *s, uint64_t now_us, uint8_t trip_bits, uint8_t permit_bits, uint32_t tal_ms, uint32_t stnum)
{
    unsigned bit = (unsigned)(s->c.feeder - 1u);
    bool trip = (trip_bits >> bit) & 1u;
    s->goose_seen = true;
    s->alarms &= ~(ST_AL_GOOSE_LOST | ST_AL_NEVER_HEARD);
    s->goose_deadline_us = now_us + (uint64_t)(tal_ms ? tal_ms : 2010u) * 1000u;
    if (trip && !s->trip_bit && s->tm_open && s->tm.t_trip_rx_us == 0) {
        s->tm.t_trip_rx_us = now_us;
        s->tm.trip_stnum = stnum;
    }
    s->trip_bit = trip;
    s->permit_bit = (permit_bits >> bit) & 1u;
    s->stnum = stnum;
    evaluate(s, now_us);
}

void st_on_probe(st_state *s, uint64_t now_us, uint8_t probe_bits)
{
    bool want = (probe_bits >> (s->c.feeder - 1u)) & 1u;
    if (want && !s->closed && !s->probing) {
        s->probing = true;
        s->probe_end_us = now_us + (uint64_t)s->c.probe_ms * 1000u;
        s->probes++;
    }
}

static st_hw classify(uint64_t dt_us)
{
    if (dt_us >= ST_HW_OK_HALF_US * 6 / 10 && dt_us <= ST_HW_OK_HALF_US * 16 / 10)
        return ST_HW_OK;
    if (dt_us >= ST_HW_TRIP_HALF_US * 7 / 10 && dt_us <= ST_HW_TRIP_HALF_US * 15 / 10)
        return ST_HW_TRIP;
    return ST_HW_UNKNOWN;
}

void st_on_hwline(st_state *s, uint64_t now_us, int level)
{
    level = level ? 1 : 0;
    if (level == s->hw_level)
        return;
    if (s->hw_level >= 0) {
        st_hw k = classify(now_us - s->hw_last_edge_us);
        if (k != ST_HW_UNKNOWN && k == s->hw_cand) {
            if (++s->hw_cand_n >= 2 && s->hw != k) {
                s->hw = k;
                if (k != ST_HW_STATIC)
                    s->alarms &= ~ST_AL_HW_STATIC;
            }
        } else {
            s->hw_cand = k;
            s->hw_cand_n = k == ST_HW_UNKNOWN ? 0 : 1;
        }
    }
    s->hw_level = level;
    s->hw_last_edge_us = now_us;
    evaluate(s, now_us);
}

void st_on_break(st_state *s, uint64_t now_us)
{
    if (s->tm_open || s->tm_ready)
        return;
    memset(&s->tm, 0, sizeof s->tm);
    s->tm.t_break_us = now_us;
    s->tm_open = true;
}

void st_on_current(st_state *s, uint64_t now_us, const int32_t i_ma[3])
{
    if (!s->tm_open || s->tm.t_open_us == 0 || s->tm.t_izero_us)
        return;
    for (int p = 0; p < 3; p++) {
        int32_t a = i_ma[p] < 0 ? -i_ma[p] : i_ma[p];
        if (a >= s->c.i_zero_ma)
            return;
    }
    s->tm.t_izero_us = now_us;
    s->done = s->tm;
    s->tm_open = false;
    s->tm_ready = true;
}

void st_tick(st_state *s, uint64_t now_us)
{
    if (s->goose_seen && now_us > s->goose_deadline_us)
        s->alarms |= ST_AL_GOOSE_LOST;
    if (s->c.hw_line_wired && now_us - s->hw_last_edge_us > ST_HW_STATIC_US) {
        s->hw = ST_HW_STATIC;
        s->hw_cand_n = 0;
        s->alarms |= ST_AL_HW_STATIC;
    }
    if (s->probing && now_us >= s->probe_end_us)
        s->probing = false;
    evaluate(s, now_us);
}

bool st_driver_enable(const st_state *s)
{
    return s->closed || s->probing;
}

bool st_take_timing(st_state *s, st_timing *out)
{
    if (!s->tm_ready)
        return false;
    *out = s->done;
    s->tm_ready = false;
    return true;
}
