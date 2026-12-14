#include "mlp.h"
#include "labeller_weights.h"

#include <math.h>
#include <string.h>

_Static_assert(LB_NIN == LB_IN, "the labeller takes feederd's 40 features");
_Static_assert(LB_NCLS == LB_CLASSES, "labeller_weights.h has a different class count: update mlp.h");

static void layer(const float *w, const float *b, const float *in, int nin, int nout, float *out, int relu)
{
    for (int i = 0; i < nout; i++) {
        float a = b[i];
        const float *row = w + (long)i * nin;
        for (int j = 0; j < nin; j++) {
            float p = row[j] * in[j];
            a = a + p;
        }
        out[i] = (relu && !(a > 0.0f)) ? 0.0f : a;
    }
}

void lb_infer(const float x[LB_IN], lb_out *o)
{
    float xs[LB_NIN], h1[LB_NH], h2[LB_NH];
    for (int j = 0; j < LB_NIN; j++) {
        float d = x[j] - lb_mean[j];
        xs[j] = d / lb_std[j];
    }
    layer(&lb_w1[0][0], lb_b1, xs, LB_NIN, LB_NH, h1, 1);
    layer(&lb_w2[0][0], lb_b2, h1, LB_NH, LB_NH, h2, 1);
    layer(&lb_w3[0][0], lb_b3, h2, LB_NH, LB_NCLS, o->logits, 0);
    layer(lb_wr, lb_br, h2, LB_NH, 1, &o->lost_raw, 0);
    o->lost_frac = o->lost_raw < 0.0f ? 0.0f : (o->lost_raw > 1.0f ? 1.0f : o->lost_raw);
    int best = 0;
    for (int k = 1; k < LB_NCLS; k++)
        if (o->logits[k] > o->logits[best])
            best = k;
    o->cls = best;
    float sum = 0.0f;
    for (int k = 0; k < LB_NCLS; k++) {
        o->prob[k] = expf(o->logits[k] - o->logits[best]);
        sum += o->prob[k];
    }
    for (int k = 0; k < LB_NCLS; k++)
        o->prob[k] /= sum;
}

const char *lb_class_name(int cls)
{
    return cls >= 0 && cls < LB_NCLS ? lb_classes[cls] : "unknown";
}

int lb_n_in(void)
{
    return LB_NIN;
}

int lb_n_classes(void)
{
    return LB_NCLS;
}

static uint32_t fnv(uint32_t h, const float *p, unsigned n)
{
    for (unsigned i = 0; i < n; i++) {
        uint32_t u;
        memcpy(&u, &p[i], 4);
        for (int k = 0; k < 4; k++) {
            h ^= (u >> (8 * k)) & 0xFFu;
            h *= 16777619u;
        }
    }
    return h;
}

uint32_t lb_model_id(void)
{
    uint32_t h = 2166136261u;
    h = fnv(h, lb_mean, LB_NIN);
    h = fnv(h, lb_std, LB_NIN);
    h = fnv(h, &lb_w1[0][0], LB_NH * LB_NIN);
    h = fnv(h, lb_b1, LB_NH);
    h = fnv(h, &lb_w2[0][0], LB_NH * LB_NH);
    h = fnv(h, lb_b2, LB_NH);
    h = fnv(h, &lb_w3[0][0], LB_NCLS * LB_NH);
    h = fnv(h, lb_b3, LB_NCLS);
    h = fnv(h, lb_wr, LB_NH);
    h = fnv(h, lb_br, 1);
    return h;
}
