/* Signal processing front end: integer recursive one-cycle DFT, symmetrical
 * components, high-pass burst energy and fundamental residual. */
#ifndef MIDAIR_DSP_H
#define MIDAIR_DSP_H

#include <stdint.h>

#include "md_types.h"

/* One-cycle recursive DFT with an exact integer accumulator.
 * The basis is indexed by the absolute sample number, so a steady 50 Hz
 * signal gives a stationary phasor and the sums never drift: the same input
 * gives the same bits on every platform. */
#define MD_DFT_Q 24
#define MD_DFT_CLIP (1 << 28)

typedef struct {
    int32_t win[MD_N];
    int64_t re, im;
    uint32_t count;
} md_dft;

void md_dft_init(md_dft *d);
/* Push sample x taken at absolute index n. */
void md_dft_push(md_dft *d, int32_t x, uint64_t n);
/* RMS phasor in input units multiplied by scale (valid after MD_N samples). */
md_cplx md_dft_phasor(const md_dft *d, double scale);
/* Peak-value reconstruction of the fundamental at absolute index n. */
double md_dft_fund_at(const md_dft *d, uint64_t n);
/* Harmonic h magnitude (RMS) over the current window, computed directly. */
double md_dft_harmonic(const md_dft *d, int h, double scale);

/* Symmetrical components from three phasors (a = 1 at 120 degrees). */
void md_seq(const md_cplx p[3], md_cplx *zero, md_cplx *pos, md_cplx *neg);

static inline double md_abs(md_cplx c)
{
    double r = c.re * c.re + c.im * c.im;
    return r > 0 ? __builtin_sqrt(r) : 0.0;
}

static inline md_cplx md_sub(md_cplx a, md_cplx b)
{
    md_cplx r = { a.re - b.re, a.im - b.im };
    return r;
}

static inline md_cplx md_add(md_cplx a, md_cplx b)
{
    md_cplx r = { a.re + b.re, a.im + b.im };
    return r;
}

/* High-pass burst detector: RMS of the second difference over 1/4 cycle,
 * relative to the fundamental. Rejects 50 Hz by about 38 dB. */
#define MD_HP_WIN 20
typedef struct {
    int32_t x1, x2;
    double sq[MD_HP_WIN];
    uint32_t pos, count;
} md_hp;

void md_hp_init(md_hp *h);
/* Returns the RMS of the second difference over the last 1/4 cycle (input units). */
double md_hp_push(md_hp *h, int32_t x);

#endif
