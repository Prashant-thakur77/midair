/* Settings defaults, names, and a by-name setter used by feederd's settings
 * file and the Python binding. */
#include "settings.h"

#include "break_iface.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

static const char *const cause_names[MD_CAUSE_COUNT] = {
    "none", "break_farend", "break_single", "break_deadline", "hif_ground",
    "oc50", "oc51", "oc50n", "oc51n", "negseq_46bc",
};

const char *md_cause_name(md_cause c)
{
    if ((unsigned)c >= MD_CAUSE_COUNT)
        return "unknown";
    return cause_names[c];
}

static const char *const path_names[MD_PATH_BITS] = {
    "drop_a", "drop_b", "drop_c", "v_healthy", "oc_recent", "farend_lost", "farend_present", "farend_stale",
    "single_ended", "burst", "deadline", "hif", "farend_event", "v_dip", "three_phase", "no_drop",
    "fault_rise"
};

const char *md_path_name(unsigned bit)
{
    return bit < MD_PATH_BITS ? path_names[bit] : NULL;
}

void md_settings_default(md_settings *s)
{
    memset(s, 0, sizeof *s);
    s->mode = MD_MODE_FULL;
    s->fire_season = false;
    s->nominal_v_ln = 0.0;          /* 0: use the pre-event voltage as 1 pu */
    s->oc51_pickup_a = 600.0;
    s->oc51_tms = 0.1;
    s->oc50_pickup_a = 0.0;
    s->oc51n_pickup_a = 0.0;
    s->oc51n_tms = 0.1;
    s->oc50n_pickup_a = 0.0;
    s->fd_frac = 1.0;
    s->fd_min_a = 50.0;
    s->ev_di_frac = 0.03;
    s->ev_di_min_a = 2.0;
    s->ev_burst = 4.0;
    s->drop_frac = 0.03;
    s->drop_min_a = 2.0;
    s->v_healthy_pu = 0.85;
    s->farend_fresh_us = 20000u;
    s->settle_ms = 25u;
    s->decide_window_ms = 60u;
    s->deadline_ms = 150u;
    s->oc_lookback_ms = 200u;
    s->holdoff_ms = 100u;
    s->fault_rise_a = 0.0;
    s->fault_rise_ms = 1000u;
    s->single_threshold = 1.0;
    s->single_w[MD_SF_DROP_FRAC] = 1.0;
    s->single_w[MD_SF_BURST] = 1.0;
    s->single_w[MD_SF_OTHERS] = -1.0;
    s->single_w[MD_SF_LOADMODEL] = 0.5;
    s->single_w[MD_SF_TWO_PHASE] = 0.0;
    s->single_w[MD_SF_BIAS] = 0.0;
    s->full_single_fallback = false;
    s->single_full_threshold = 2.0;
    s->hif_i3_min_a = 1.0;
    s->hif_var_min = 0.05;
    s->hif_rise_min_a = 0.0;
    s->hif_window_cycles = 10u;
    s->hif_confirm_cycles = 6u;
    s->hif_arm_ms = 400u;
    s->hif_block_ms = 1000u;
    s->bc46_ratio = 0.25;
    s->bc46_i1_min_a = 5.0;
    s->bc46_delay_ms = 500u;
}

typedef enum { T_DBL, T_U16, T_U32, T_BOOL, T_MODE } ftype;

typedef struct {
    const char *name;
    size_t off;
    ftype t;
} field;

#define F(n, t) { #n, offsetof(md_settings, n), t }
#define FI(n, i, t) { #n #i, offsetof(md_settings, n) + (i) * sizeof(double), t }

static const field fields[] = {
    F(mode, T_MODE), F(fire_season, T_BOOL), F(nominal_v_ln, T_DBL),
    F(oc51_pickup_a, T_DBL), F(oc51_tms, T_DBL), F(oc50_pickup_a, T_DBL),
    F(oc51n_pickup_a, T_DBL), F(oc51n_tms, T_DBL), F(oc50n_pickup_a, T_DBL),
    F(fd_frac, T_DBL), F(fd_min_a, T_DBL),
    F(ev_di_frac, T_DBL), F(ev_di_min_a, T_DBL), F(ev_burst, T_DBL),
    F(drop_frac, T_DBL), F(drop_min_a, T_DBL), F(v_healthy_pu, T_DBL),
    F(farend_fresh_us, T_U32), F(settle_ms, T_U16), F(decide_window_ms, T_U16),
    F(deadline_ms, T_U16), F(oc_lookback_ms, T_U16), F(holdoff_ms, T_U16),
    F(fault_rise_a, T_DBL), F(fault_rise_ms, T_U16),
    F(single_threshold, T_DBL),
    FI(single_w, 0, T_DBL), FI(single_w, 1, T_DBL), FI(single_w, 2, T_DBL),
    FI(single_w, 3, T_DBL), FI(single_w, 4, T_DBL), FI(single_w, 5, T_DBL),
    F(full_single_fallback, T_BOOL), F(single_full_threshold, T_DBL),
    FI(single_phase_max_a, 0, T_DBL), FI(single_phase_max_a, 1, T_DBL), FI(single_phase_max_a, 2, T_DBL),
    F(hif_i3_min_a, T_DBL), F(hif_var_min, T_DBL), F(hif_rise_min_a, T_DBL),
    F(hif_window_cycles, T_U16), F(hif_confirm_cycles, T_U16), F(hif_arm_ms, T_U16), F(hif_block_ms, T_U16),
    F(bc46_ratio, T_DBL), F(bc46_i1_min_a, T_DBL), F(bc46_delay_ms, T_U16),
};

#define NFIELDS (sizeof fields / sizeof fields[0])

static const field *find(const char *name)
{
    for (size_t i = 0; i < NFIELDS; i++)
        if (strcmp(fields[i].name, name) == 0)
            return &fields[i];
    return NULL;
}

int md_settings_set(md_settings *s, const char *name, double v)
{
    const field *f = find(name);
    if (!f || v != v)
        return -1;
    char *p = (char *)s + f->off;
    switch (f->t) {
    case T_DBL:
        *(double *)p = v;
        return 0;
    case T_U16:
        if (v < 0 || v > 65535 || v != (double)(uint16_t)v)
            return -1;
        *(uint16_t *)p = (uint16_t)v;
        return 0;
    case T_U32:
        if (v < 0 || v > 4294967295.0 || v != (double)(uint32_t)v)
            return -1;
        *(uint32_t *)p = (uint32_t)v;
        return 0;
    case T_BOOL:
        if (v != 0.0 && v != 1.0)
            return -1;
        *(bool *)p = v != 0.0;
        return 0;
    case T_MODE:
        if (v != 0.0 && v != 1.0 && v != 2.0 && v != 3.0)
            return -1;
        *(md_mode *)p = (md_mode)(int)v;
        return 0;
    }
    return -1;
}

int md_settings_get(const md_settings *s, const char *name, double *v)
{
    const field *f = find(name);
    if (!f)
        return -1;
    const char *p = (const char *)s + f->off;
    switch (f->t) {
    case T_DBL:
        *v = *(const double *)p;
        return 0;
    case T_U16:
        *v = *(const uint16_t *)p;
        return 0;
    case T_U32:
        *v = *(const uint32_t *)p;
        return 0;
    case T_BOOL:
        *v = *(const bool *)p ? 1.0 : 0.0;
        return 0;
    case T_MODE:
        *v = (double)*(const md_mode *)p;
        return 0;
    }
    return -1;
}

const char *md_settings_name(unsigned i)
{
    return i < NFIELDS ? fields[i].name : NULL;
}

/* Text settings: "name value" or "name = value" per line, '#' comments,
 * optional sections "[F1]".."[F8]". Lines before any section apply to every
 * feeder; lines inside [Fn] apply only to feeder n. */
int md_settings_parse(md_settings *s, const char *text, int feeder)
{
    int line = 0, section = 0;
    const char *p = text;
    while (p && *p) {
        line++;
        char buf[160];
        size_t n = 0;
        while (*p && *p != '\n') {
            if (n < sizeof buf - 1)
                buf[n++] = *p;
            p++;
        }
        if (*p == '\n')
            p++;
        if (n >= sizeof buf - 1)
            return -line;
        buf[n] = '\0';
        char *h = strchr(buf, '#');
        if (h)
            *h = '\0';
        char *b = buf;
        while (*b == ' ' || *b == '\t' || *b == '\r')
            b++;
        size_t len = strlen(b);
        while (len && (b[len - 1] == ' ' || b[len - 1] == '\t' || b[len - 1] == '\r'))
            b[--len] = '\0';
        if (!len)
            continue;
        if (b[0] == '[') {
            if (len < 4 || b[1] != 'F' || b[len - 1] != ']')
                return -line;
            int v = 0;
            for (size_t k = 2; k < len - 1; k++) {
                if (b[k] < '0' || b[k] > '9' || v > 99)
                    return -line;
                v = v * 10 + (b[k] - '0');
            }
            if (v < 1 || v > 8)
                return -line;
            section = v;
            continue;
        }
        char *name = b, *val = b;
        while (*val && *val != ' ' && *val != '\t' && *val != '=')
            val++;
        if (!*val)
            return -line;
        *val++ = '\0';
        while (*val == ' ' || *val == '\t' || *val == '=')
            val++;
        char *end = NULL;
        double d;
        if (strcmp(name, "mode") == 0 && strcmp(val, "full") == 0)
            d = MD_MODE_FULL;
        else if (strcmp(name, "mode") == 0 && strcmp(val, "single") == 0)
            d = MD_MODE_SINGLE;
        else if (strcmp(name, "mode") == 0 && strcmp(val, "base_51") == 0)
            d = MD_MODE_BASE_51;
        else if (strcmp(name, "mode") == 0 && strcmp(val, "base_46bc") == 0)
            d = MD_MODE_BASE_46BC;
        else {
            d = strtod(val, &end);
            if (end == val || *end != '\0')
                return -line;
        }
        if (section != 0 && section != feeder)
            continue;
        if (md_settings_set(s, name, d) != 0)
            return -line;
    }
    return 0;
}
