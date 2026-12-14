/* MIDAIR detection library: shared constants and types.
 * OS-free C11. The same object code runs in feederd, the host replay tool,
 * the storm-maker and the unit tests. No heap, no I/O. */
#ifndef MIDAIR_MD_TYPES_H
#define MIDAIR_MD_TYPES_H

#include <stdbool.h>
#include <stdint.h>

#define MD_FS_HZ          4000            /* samples per second per feeder */
#define MD_F0_HZ          50              /* nominal frequency */
#define MD_N              80              /* samples per cycle */
#define MD_MS_SAMPLES     4               /* protection logic runs every 4 samples (1 ms) */
#define MD_SMPCNT_WRAP    4000            /* IEC 61850-9-2LE smpCnt range 0..3999 */
#define MD_MEM_MS         64              /* memory-phasor history, ms */
#define MD_MEM_BACK_MS    40              /* pre-event reference: two cycles back */

/* Sample slot order in the SV dataset (9-2LE): Ia Ib Ic In Va Vb Vc Vn.
 * Slots In (3) and Vn (7) carry ground truth in physical mode and are never
 * read by the detector: md_feeder_step only accepts the six phase channels,
 * extracted by md_phase_channels(). */
enum { MD_IA = 0, MD_IB, MD_IC, MD_VA, MD_VB, MD_VC, MD_NCH };

#define MD_PH_A 0x1u
#define MD_PH_B 0x2u
#define MD_PH_C 0x4u
#define MD_PH_ALL 0x7u

/* Scaling (9-2LE): current 1 mA per LSB, voltage 10 mV per LSB. */
#define MD_I_SCALE_A 0.001
#define MD_V_SCALE_V 0.01

typedef struct { double re, im; } md_cplx;

/* Far-end voltage presence for one feeder, as edged publishes it. */
#define MD_MAX_FAREND 4
typedef struct {
    uint8_t n_nodes;                  /* configured far-end nodes (0 = single-ended) */
    struct {
        uint8_t phases;               /* MD_PH_* bits this node measures */
        bool fresh;                   /* last VPRES younger than the freshness limit */
        uint8_t present;              /* MD_PH_* bits present */
        uint32_t age_us;              /* age of the last VPRES */
        float rms_v[3];               /* reported RMS, volts */
        float v_thr;                  /* the node's presence threshold, volts (0 = unknown) */
    } node[MD_MAX_FAREND];
} md_farend;

/* Why a feeder process asked for a trip. */
typedef enum {
    MD_CAUSE_NONE = 0,
    MD_CAUSE_BREAK_FAREND,      /* break confirmed by far-end voltage loss, in the air */
    MD_CAUSE_BREAK_SINGLE,      /* break by single-ended scoring */
    MD_CAUSE_BREAK_DEADLINE,    /* no decision by the deadline, fire-season mode */
    MD_CAUSE_HIF_GROUND,        /* second layer: conductor arcing on the ground */
    MD_CAUSE_OC50,              /* instantaneous phase overcurrent */
    MD_CAUSE_OC51,              /* time phase overcurrent */
    MD_CAUSE_OC50N,             /* instantaneous residual overcurrent */
    MD_CAUSE_OC51N,             /* time residual overcurrent */
    MD_CAUSE_NEGSEQ_46BC,       /* baseline only: I2/I1 broken-conductor element */
    MD_CAUSE_COUNT
} md_cause;

/* Detector modes; baselines are alternate modes of the same library. */
typedef enum {
    MD_MODE_FULL = 0,           /* MIDAIR: far-end method when nodes exist, else single-ended */
    MD_MODE_SINGLE,             /* MIDAIR without far-end nodes */
    MD_MODE_BASE_51,            /* baseline 1: 50/51 + 50N/51N only */
    MD_MODE_BASE_46BC           /* baseline 2: 51 + 51N + I2/I1 element */
} md_mode;

#define MD_SINGLE_W 6

typedef struct {
    md_mode mode;
    bool fire_season;               /* trip undecided events at the deadline */
    double nominal_v_ln;            /* volts RMS phase-to-neutral at the relay */

    /* 50/51 phase overcurrent (amps RMS) */
    double oc51_pickup_a;
    double oc51_tms;
    double oc50_pickup_a;           /* 0 disables */
    /* 50N/51N residual (3I0) */
    double oc51n_pickup_a;
    double oc51n_tms;
    double oc50n_pickup_a;          /* 0 disables */
    /* fault detector: a sudden rise marks the event as a fault, not a break */
    double fd_frac;                 /* rise / pre-event current */
    double fd_min_a;

    /* Break detector */
    double ev_di_frac;              /* event start: |dI| / pre-event I on a phase */
    double ev_di_min_a;             /* ...and at least this many amps */
    double ev_burst;                /* event start: HF burst ratio */
    double drop_frac;               /* phase counted as dropped: I fell by this fraction */
    double drop_min_a;              /* ...and by at least this many amps */
    double v_healthy_pu;            /* station voltages healthy above this (per unit) */
    uint32_t farend_fresh_us;       /* VPRES older than this is unknown */
    uint16_t settle_ms;             /* wait after the event before judging currents */
    uint16_t decide_window_ms;      /* far-end method: wait this long for VPRES */
    uint16_t deadline_ms;           /* hard decision deadline */
    uint16_t oc_lookback_ms;        /* overcurrent within this window blocks break trip */
    uint16_t holdoff_ms;            /* after a no-break verdict, ignore new events this long */
    /* Far-end method, cleared-fault rule: a fuse or recloser that clears a
     * fault removes a node's phase as a break does, but the faulted phase's
     * current rose first. A break only removes current. Veto the break when
     * the lost or dropped phases rose by this many amps more than the other
     * phases within fault_rise_ms. 0 uses the older rule: any overcurrent or
     * rise in oc_lookback_ms vetoes. */
    double fault_rise_a;
    uint16_t fault_rise_ms;
    double single_threshold;        /* single-ended score threshold */
    double single_w[MD_SINGLE_W];   /* single-ended weights: drop, burst, others, ambiguity, two-phase, bias */
    bool full_single_fallback;      /* full mode: score uncovered drops single-ended too */
    double single_full_threshold;   /* ...against this stricter threshold */
    double single_phase_max_a[3];   /* load model: largest switchable single-phase load per phase */

    /* Second layer (on the ground) */
    double hif_i3_min_a;            /* residual 3rd-harmonic rise floor */
    double hif_var_min;             /* cycle-to-cycle variation floor */
    double hif_rise_min_a;          /* residual fundamental rise floor */
    uint16_t hif_window_cycles;     /* sliding window */
    uint16_t hif_confirm_cycles;    /* cycles in the window that must look like an arc */
    uint16_t hif_arm_ms;            /* learn the baseline this long before arming */
    uint16_t hif_block_ms;          /* no ground-arc verdict this long after an overcurrent or fault-like rise */

    /* Baseline 2 */
    double bc46_ratio;
    double bc46_i1_min_a;
    uint16_t bc46_delay_ms;
} md_settings;

/* One protection decision. */
typedef struct {
    bool trip;
    md_cause cause;
    uint8_t phases;                 /* MD_PH_* involved */
    uint64_t sample_event;          /* sample index of event start */
    uint64_t sample_decision;       /* sample index of the decision */
    float margin;                   /* signed confidence of the last break verdict */
    uint32_t path;                  /* MD_PATH_* bits explaining the decision */
} md_decision;

/* Decision-path bits, turned into words by the HMI and the recorder. */
#define MD_PATH_DROP_A        (1u << 0)
#define MD_PATH_DROP_B        (1u << 1)
#define MD_PATH_DROP_C        (1u << 2)
#define MD_PATH_V_HEALTHY     (1u << 3)
#define MD_PATH_OC_RECENT     (1u << 4)
#define MD_PATH_FAREND_LOST   (1u << 5)
#define MD_PATH_FAREND_PRES   (1u << 6)
#define MD_PATH_FAREND_STALE  (1u << 7)
#define MD_PATH_SINGLE_ENDED  (1u << 8)
#define MD_PATH_BURST         (1u << 9)
#define MD_PATH_DEADLINE      (1u << 10)
#define MD_PATH_HIF           (1u << 11)
#define MD_PATH_FAREND_EVENT  (1u << 12)
#define MD_PATH_V_DIP         (1u << 13)
#define MD_PATH_THREE_PHASE   (1u << 14)
#define MD_PATH_NO_DROP       (1u << 15)
#define MD_PATH_FAULT_RISE    (1u << 16)
#define MD_PATH_BITS          17u

const char *md_cause_name(md_cause c);
/* Name of MD_PATH_* bit number bit (0..MD_PATH_BITS-1), or NULL. */
const char *md_path_name(unsigned bit);
void md_settings_default(md_settings *s);

#endif
