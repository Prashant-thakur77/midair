/* labeller: names each event feederd saw and, for a break, lists the likely
 * spans for the crew ticket. Advice only: it reads feederd's status blocks,
 * writes a labels file for crewd, and has no channel to lockoutd (it is not
 * linked with the breaker client and the security policy refuses it). */
#ifndef MIDAIR_LABELLER_H
#define MIDAIR_LABELLER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "mlp.h"
#include "msgs.h"
#include "tables.h"

#define LB_MAX_SPANS 512
#define LB_TOP_SPANS 3

typedef struct {
    char name[24];
    uint8_t phase;          /* 1=A 2=B 3=C */
    float lost;             /* fraction of the phase's station current lost when it opens */
} lb_span;

typedef struct {
    uint32_t count;         /* labels made for this feeder since start */
    uint32_t n_events, trip_seq, evidence_id;
    bool tripped;
    md_cause cause;
    uint8_t phases;
    lb_out out;
    int top[LB_TOP_SPANS];  /* indices into the feeder's span table, best first */
    unsigned n_top;
} lb_label;

typedef struct {
    int feeder;
    const midair_status *st;
    const char *spans_path;
    lb_span spans[LB_MAX_SPANS];
    unsigned n_spans;
    bool seen_any;
    uint32_t seen_events, seen_trips;
    bool labelled;
    lb_label lab;           /* the newest verdict, trip or not */
    bool have_trip;
    lb_label trip_lab;      /* the newest trip: kept for the crew ticket when later events arrive */
} lb_feeder;

/* Parse a span table ("span phase lost" per line, '#' comments). Returns the
 * number of rows, or -1 on a malformed line or too many rows. */
int lb_spans_parse(const char *text, lb_span *s, unsigned max);
/* As lb_spans_parse, from a file; -2 if the file does not exist. */
int lb_spans_load(const char *path, lb_span *s, unsigned max);
/* The k spans on the given phases (MD_PH_* bits) whose lost fraction is
 * closest to lost; ties keep table order. Returns how many were found. */
unsigned lb_rank_spans(const lb_span *s, unsigned n, uint8_t phases, float lost, int *top, unsigned k);
/* Label a stable copy of a status block if it shows a new verdict. Returns
 * true if F->lab was replaced. */
bool lb_label_status(lb_feeder *F, const midair_status *c);
/* The labels file for n feeders. Returns its length, or -1 if cap is too small. */
int lb_json(const lb_feeder *fs, unsigned n, char *buf, size_t cap);
/* Re-run the inference on a vectors file made on the host and compare bit
 * for bit. Prints one JSON line; returns 0 if every logit and lost fraction
 * is identical. */
int lb_check_vectors(const char *path);

int labeller_main(int argc, char **argv);

#endif
