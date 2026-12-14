/* Labeller inference: 40 features -> 32 -> 32 -> class logits, plus one
 * linear unit for the fraction of the phase current a break removed.
 *
 * The arithmetic is fixed so that every build gives the same bits: float32
 * only, each sum starts from the bias and adds input 0, 1, 2 ... in order, and
 * the file is compiled with -ffp-contract=off (no fused multiply-add). The
 * logits and the lost fraction are therefore bit-identical on any IEEE-754
 * CPU; the probabilities go through expf and are compared with a tolerance. */
#ifndef MIDAIR_MLP_H
#define MIDAIR_MLP_H

#include <stdint.h>

/* Sizes; mlp.c checks them against labeller_weights.h. */
#define LB_IN 40
#define LB_CLASSES 7

typedef struct {
    float logits[LB_CLASSES];
    float prob[LB_CLASSES];
    float lost_raw;         /* regression output before clipping */
    float lost_frac;        /* clipped to 0..1 */
    int cls;                /* argmax of the logits (lowest index on a tie) */
} lb_out;

void lb_infer(const float x[LB_IN], lb_out *o);
const char *lb_class_name(int cls);
int lb_n_in(void);
int lb_n_classes(void);
/* FNV-1a over every weight's bits: names the model in the labels file. */
uint32_t lb_model_id(void);

#endif
