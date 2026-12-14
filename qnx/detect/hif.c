/* Second-layer ground arc detector. See hif.h. */
#include "hif.h"

#include <math.h>
#include <string.h>

#define BASE_ALPHA 0.02         /* baseline time constant about 50 cycles (1 s) */

void md_hif_init(md_hif *h)
{
    memset(h, 0, sizeof *h);
}

bool md_hif_cycle(md_hif *h, double fund_a, double h3_a, const md_settings *s)
{
    uint32_t arm_cycles = s->hif_arm_ms / 20u;
    unsigned win = s->hif_window_cycles;
    if (win == 0 || win > MD_HIF_MAX_WIN)
        win = MD_HIF_MAX_WIN;

    if (h->cycles == 0) {
        h->h3_base = h3_a;
        h->fund_base = fund_a;
        h->h3_prev = h3_a;
        h->fund_prev = fund_a;
    }
    h->cycles++;

    double rise = h3_a - h->h3_base;
    double var = fabs(h3_a - h->h3_prev) / (h3_a > 0.05 ? h3_a : 0.05);
    double frise = fabs(fund_a - h->fund_base);
    h->last_rise = rise;
    h->last_var = var;
    h->h3_prev = h3_a;
    h->fund_prev = fund_a;

    bool flag = h->cycles > arm_cycles && rise > s->hif_i3_min_a && var > s->hif_var_min &&
                (s->hif_rise_min_a <= 0.0 || frise > s->hif_rise_min_a);

    /* learn the baseline only from cycles that do not look like an arc */
    if (!flag && rise < s->hif_i3_min_a) {
        h->h3_base += BASE_ALPHA * (h3_a - h->h3_base);
        h->fund_base += BASE_ALPHA * (fund_a - h->fund_base);
    }

    h->n_flagged -= h->flags[h->pos % win];
    h->flags[h->pos % win] = flag ? 1u : 0u;
    h->n_flagged += h->flags[h->pos % win];
    h->pos = (h->pos + 1) % win;

    return h->cycles > arm_cycles && h->n_flagged >= s->hif_confirm_cycles && s->hif_confirm_cycles > 0;
}
