/* WebAssembly entry points for the site's in-browser replay. The page writes one
 * record's samples and far-end messages into these static buffers, sets the
 * relay settings by name, and calls md_replay: the same engine sources feederd
 * builds from. No heap, no I/O. */
#include <stdint.h>

#include "mlp.h"
#include "replay.h"
#include "settings.h"

#define EXPORT(n) __attribute__((export_name(n)))
#define MAX_ROWS 32768u
#define MAX_MSGS 8192u

static int32_t rows[MAX_ROWS * 8u];
static md_vpres_msg msgs[MAX_MSGS];
static md_farend_cfg cfg;
static md_settings st;
static md_replay_result res;
static char name_buf[64];

EXPORT("rows_ptr") int32_t *rows_ptr(void) { return rows; }
EXPORT("rows_max") uint32_t rows_max(void) { return MAX_ROWS; }
EXPORT("msgs_max") uint32_t msgs_max(void) { return MAX_MSGS; }
EXPORT("name_ptr") char *name_ptr(void) { return name_buf; }
EXPORT("abi_size") uint32_t abi_size(int which) { return (uint32_t)md_abi_size(which); }

EXPORT("defaults") void defaults(void) { md_settings_default(&st); }

/* Set the field named in name_buf. Returns 0, or -1 for an unknown name or value. */
EXPORT("set_setting") int set_setting(double v) {
    name_buf[sizeof name_buf - 1] = '\0';
    return md_settings_set(&st, name_buf, v);
}

EXPORT("put_msg") void put_msg(uint32_t i, double t_s, uint32_t node, uint32_t present,
                               int32_t r0, int32_t r1, int32_t r2) {
    if (i >= MAX_MSGS) return;
    msgs[i].t_ns = (uint64_t)(t_s * 1e9 + 0.5);
    msgs[i].node = (uint8_t)node;
    msgs[i].present = (uint8_t)present;
    msgs[i].rms_mv[0] = r0;
    msgs[i].rms_mv[1] = r1;
    msgs[i].rms_mv[2] = r2;
}

EXPORT("set_node") void set_node(uint32_t i, uint32_t phases, double v_thr) {
    if (i >= MD_MAX_FAREND) return;
    cfg.phases[i] = (uint8_t)phases;
    cfg.v_thr[i] = (float)v_thr;
}

/* Run n rows and nv messages with n_nodes far-end nodes. Returns md_replay's code. */
EXPORT("run") int run(uint32_t n, uint32_t nv, uint32_t n_nodes) {
    if (n > MAX_ROWS || nv > MAX_MSGS || n_nodes > MD_MAX_FAREND) return -1;
    cfg.n_nodes = (uint8_t)n_nodes;
    return md_replay(&st, &cfg, rows, n, msgs, nv, &res);
}

static const md_decision *pick(int which) {
    return which == 0 ? &res.trip : which == 1 ? &res.first_event : &res.closest;
}

/* Result fields; which: 0 trip, 1 first event, 2 closest non-trip verdict. */
EXPORT("r_trip") int r_trip(int which) { return pick(which)->trip; }
EXPORT("r_cause") int r_cause(int which) { return (int)pick(which)->cause; }
EXPORT("r_phases") int r_phases(int which) { return pick(which)->phases; }
EXPORT("r_event") double r_event(int which) { return (double)pick(which)->sample_event; }
EXPORT("r_decision") double r_decision(int which) { return (double)pick(which)->sample_decision; }
EXPORT("r_margin") double r_margin(int which) { return pick(which)->margin; }
EXPORT("r_path") uint32_t r_path(int which) { return pick(which)->path; }
EXPORT("r_events") uint32_t r_events(void) { return res.n_events; }
EXPORT("r_samples") double r_samples(void) { return (double)res.samples; }
EXPORT("r_closed") uint32_t r_closed(void) { return res.n_closed; }

EXPORT("cause_name") const char *cause_name(int c) { return md_cause_name((md_cause)c); }
EXPORT("path_name") const char *path_name(uint32_t bit) { return md_path_name(bit); }

/* The labeller's model, the same mlp.c the labeller process links: advice only, never on the trip path. */
static float lbx[LB_IN];
static lb_out lbo;
EXPORT("lb_x_ptr") float *lb_x_ptr(void) { return lbx; }
EXPORT("lb_run_x") int lb_run_x(void) { lb_infer(lbx, &lbo); return lbo.cls; }
/* On the replay's own features: at the trip, else at the first event's verdict. -1 if it saw no event. */
EXPORT("lb_run_replay") int lb_run_replay(void) {
    if (!res.feat_valid) return -1;
    lb_infer(res.feat, &lbo);
    return lbo.cls;
}
EXPORT("lb_logit") float lb_logit(int i) { return i >= 0 && i < LB_CLASSES ? lbo.logits[i] : 0.0f; }
EXPORT("lb_prob") float lb_prob(int i) { return i >= 0 && i < LB_CLASSES ? lbo.prob[i] : 0.0f; }
EXPORT("lb_lost_raw") float lb_lost_raw(void) { return lbo.lost_raw; }
EXPORT("lb_lost") float lb_lost(void) { return lbo.lost_frac; }
EXPORT("lb_name") const char *lb_name(int i) { return lb_class_name(i); }
EXPORT("lb_model") uint32_t lb_model(void) { return lb_model_id(); }
