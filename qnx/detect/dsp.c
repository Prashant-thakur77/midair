/* Signal processing front end. See dsp.h. */
#include "dsp.h"

#include <math.h>
#include <stdatomic.h>
#include <string.h>

#define TWO_PI 6.283185307179586476925

/* Q24 basis tables, built once on first use (no heap, deterministic:
 * the rounding of every entry is fixed by the C library's cos/sin at
 * double precision, then the table is integer and shared everywhere). */
static int32_t s_cos[MD_N], s_sin[MD_N];
static atomic_int s_ready;

static void tables(void)
{
    if (atomic_load_explicit(&s_ready, memory_order_acquire))
        return;
    for (int k = 0; k < MD_N; k++) {
        double a = TWO_PI * k / MD_N;
        s_cos[k] = (int32_t)lround(cos(a) * (double)(1 << MD_DFT_Q));
        s_sin[k] = (int32_t)lround(sin(a) * (double)(1 << MD_DFT_Q));
    }
    atomic_store_explicit(&s_ready, 1, memory_order_release);
}

void md_dft_init(md_dft *d)
{
    tables();
    memset(d, 0, sizeof *d);
}

static int32_t clip(int32_t x)
{
    if (x > MD_DFT_CLIP)
        return MD_DFT_CLIP;
    if (x < -MD_DFT_CLIP)
        return -MD_DFT_CLIP;
    return x;
}

void md_dft_push(md_dft *d, int32_t x, uint64_t n)
{
    unsigned k = (unsigned)(n % MD_N);
    int64_t xn = clip(x);
    int64_t dx = xn - d->win[k];      /* the sample leaving has the same basis index */
    d->win[k] = (int32_t)xn;
    d->re += dx * s_cos[k];
    d->im -= dx * s_sin[k];
    if (d->count < MD_N)
        d->count++;
}

md_cplx md_dft_phasor(const md_dft *d, double scale)
{
    /* x = P cos(theta + phi): sum x cos = (N/2) P cos phi; -sum x sin = (N/2) P sin phi.
     * RMS phasor = (P/sqrt2) e^{j phi}. */
    const double k = scale * 1.41421356237309504880 / (MD_N * (double)(1 << MD_DFT_Q));
    md_cplx p = { (double)d->re * k, (double)d->im * k };
    return p;
}

double md_dft_fund_at(const md_dft *d, uint64_t n)
{
    unsigned k = (unsigned)(n % MD_N);
    const double q = 2.0 / (MD_N * (double)(1 << MD_DFT_Q) * (double)(1 << MD_DFT_Q));
    /* A cos(theta) - B sin(theta), with A, B the peak-scaled components */
    return q * ((double)d->re * s_cos[k] - (double)d->im * s_sin[k]);
}

double md_dft_harmonic(const md_dft *d, int h, double scale)
{
    int64_t re = 0, im = 0;
    for (unsigned k = 0; k < MD_N; k++) {
        unsigned b = (unsigned)((k * (unsigned)h) % MD_N);
        re += (int64_t)d->win[k] * s_cos[b];
        im -= (int64_t)d->win[k] * s_sin[b];
    }
    const double kk = scale * 1.41421356237309504880 / (MD_N * (double)(1 << MD_DFT_Q));
    double a = (double)re * kk, b2 = (double)im * kk;
    return sqrt(a * a + b2 * b2);
}

void md_seq(const md_cplx p[3], md_cplx *zero, md_cplx *pos, md_cplx *neg)
{
    /* a = e^{j120}, a2 = e^{j240} */
    const double c = -0.5, s = 0.86602540378443864676;
    md_cplx b = p[1], cc = p[2];
    md_cplx ab = { c * b.re - s * b.im, s * b.re + c * b.im };     /* a * Ib */
    md_cplx a2b = { c * b.re + s * b.im, -s * b.re + c * b.im };   /* a^2 * Ib */
    md_cplx ac = { c * cc.re - s * cc.im, s * cc.re + c * cc.im }; /* a * Ic */
    md_cplx a2c = { c * cc.re + s * cc.im, -s * cc.re + c * cc.im };
    if (zero) {
        zero->re = (p[0].re + b.re + cc.re) / 3.0;
        zero->im = (p[0].im + b.im + cc.im) / 3.0;
    }
    if (pos) {
        pos->re = (p[0].re + ab.re + a2c.re) / 3.0;
        pos->im = (p[0].im + ab.im + a2c.im) / 3.0;
    }
    if (neg) {
        neg->re = (p[0].re + a2b.re + ac.re) / 3.0;
        neg->im = (p[0].im + a2b.im + ac.im) / 3.0;
    }
}

void md_hp_init(md_hp *h)
{
    memset(h, 0, sizeof *h);
}

double md_hp_push(md_hp *h, int32_t x)
{
    double d2 = 0.0;
    if (h->count >= 2)
        d2 = (double)x - 2.0 * (double)h->x1 + (double)h->x2;
    h->x2 = h->x1;
    h->x1 = x;
    if (h->count < 2) {
        h->count++;
        return 0.0;
    }
    h->sq[h->pos] = d2 * d2;
    h->pos = (h->pos + 1) % MD_HP_WIN;
    if (h->count < 2 + MD_HP_WIN)
        h->count++;
    double sum = 0.0;
    for (unsigned k = 0; k < MD_HP_WIN; k++)
        sum += h->sq[k];
    return sqrt(sum / MD_HP_WIN);
}
