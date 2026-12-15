# The MIDAIR detector (`qnx/detect/`)

This is a walkthrough of the detection library: what each file computes, what
it reads, the rule it applies, the settings that steer it and where the code
is. It is written for protection and embedded engineers who want to check the
logic against the source.

The library is OS-free C11 with no heap, no I/O and no clock: time is the
sample index. The same object code runs in `feederd` (one process per feeder),
in the host replay used by every evaluation (`host/mdetect.py` over
`libmdetect.so`, see `meta.detector_library` in `evidence/dev/results.json`),
in the storm-maker, in the unit tests (`tests/host/test_detect.c`) and, built
to WebAssembly, on the project site. The site build reached the host build's
decision in <!--claim:wasm.runs_matched-->24 of 24<!--/claim--> record, mode
and link cases (`evidence/wasm/parity.json`).

**What is prior art and what is not.** The detection methods in this library
are known prior art: far-end voltage loss together with a change in station
current, single-ended scoring of station quantities, the IEC standard-inverse
overcurrent elements, a third-harmonic ground-arc detector and the I2/I1
comparison element (`docs/PRIOR_ART.md` lists the sources). MIDAIR does not
claim them. What is new in MIDAIR is the system around them: the
crash-contained architecture, the lockout that survives a crash, a reboot and
a power cut, the storm-maker, and the evidence method.

Every number in this document is either a constant in the code (named with
its file), a value in a named file under `evidence/` or `site/public/relay/`,
or a claim key checked by `tools/check_claims.py`.

## Contents

1. [Data flow, sample to `md_decision`](#1-data-flow-sample-to-md_decision)
2. [File by file](#2-file-by-file)
3. [Worked example: the development-feeder break](#3-worked-example-the-development-feeder-break)
4. [Why non-break events do not trip](#4-why-non-break-events-do-not-trip)
5. [Known gap: the far-end link lost at the break](#5-known-gap-the-far-end-link-lost-at-the-break)
6. [Settings reference](#6-settings-reference)

## 1. Data flow, sample to `md_decision`

```text
 process bus: 9-2LE frame, one per 250 us per feeder
        |  samplerd: sv_decode_92le_fast(), ring_F<n> in shared memory, pulse to feederd
        v
 row8 = Ia Ib Ic In Va Vb Vc Vn            int32, 1 mA and 10 mV per LSB (md_types.h)
        |
 md_phase_channels()  feeder.c             keeps Ia Ib Ic Va Vb Vc; In and Vn are never read
        |  x[6]
        v
 md_feeder_sample()  feeder.c              EVERY SAMPLE
   |-- md_dft_push() x6, and on Ia+Ib+Ic   dsp.c   one-cycle integer DFT (80 samples)
   |-- md_hp_push() x3                     dsp.c   second difference, RMS over 20 samples
   `-- x[n] - x[n-80] x3                   feeder.c superimposed current, RMS over 20 samples
        |  every 4th sample (MD_MS_SAMPLES)
        v
 ms_tick()  feeder.c                       EVERY MILLISECOND
   |-- phasors, 3I0, I0/I1/I2, memory phasors (MD_MEM_MS = 64 ms of history)
   |-- 51 / 50 per phase, 51N / 50N on 3I0     oc.c  ------------------> trip oc51 oc50 oc51n oc50n
   |-- [base_46bc only] I2/I1 timer                  ------------------> trip negseq_46bc
   |-- fault detector: |I| rise vs 40 ms ago  -> oc_last_ms, rise_pk[]
   |-- burst ratio against a slow baseline
   |-- [every 20 ms] md_hif_cycle(|3I0|, 3rd harmonic)  hif.c  -------> trip hif_ground
   |-- triggers: superimposed current, burst, far-end phase lost
   `-- break_step(): builds md_break_ctx, asks the feeder's method
          |  full mode and far-end nodes configured -> md_break_far    (break_far.c)
          |  otherwise                              -> md_break_single (break_single.c)
          |  optional fallback in full mode         -> md_break_single, strict threshold
          v
        WAIT | BREAK | NOBREAK
          BREAK -----------------------------------------------------> trip break_farend / break_single
          WAIT past deadline_ms, fire_season on ---------------------> trip break_deadline
          NOBREAK, or WAIT past deadline_ms otherwise -> event closed, HOLDOFF

 far end: VPRES GOOSE -> samplerd vpres table -> edged: md_fe_track_*() (farend.c)
          -> shm "farend" -> feederd read_farend(), once per ms before the tick -> const md_farend *fe

 md_decision { trip, cause, phases, sample_event, sample_decision, margin, path }
        |  md_feeder_sample() returns true exactly once, on the sample the trip is decided
        v
 feederd send_trip(): midair_trip_msg -> devctl BKR_CMD_TRIP on /dev/breaker/F<n> (docs/PROTOCOL.md)
```

Time inside the engine is counted in samples (`f->n`) and protection ticks
(`f->ms`). `MD_FS_HZ` is 4000, `MD_N` is 80 samples per 50 Hz cycle and
`MD_MS_SAMPLES` is 4 (`md_types.h`). Nothing runs before the DFT window is
full (`f->ms < 20` in `ms_tick()`); the overcurrent elements start then, the
break detector and the ground-arc layer after `WARMUP_MS` (70 ms, `feeder.c`).

## 2. File by file

### 2.1 Types: `md_types.h`, `break_iface.h`

- `md_settings`: every setting, one struct per feeder (section 6).
- `md_farend`: the far-end view of one feeder: up to `MD_MAX_FAREND` (4)
  nodes, each with the phases it measures, `fresh`, the present bits, the age
  of its last message, the reported RMS and its presence threshold `v_thr`.
- `md_decision`: one protection decision: `trip`, `cause` (`md_cause`),
  `phases` (`MD_PH_*` bits), `sample_event`, `sample_decision`, `margin` (signed
  confidence of the last break verdict) and `path` (`MD_PATH_*` bits that the
  HMI and the recorder turn into words with `md_path_name()`).
- `md_break_ctx`: everything a break method may read, built once per
  millisecond while an event is open (2.8).
- `md_break_method`: `{ name, judge }`. A method is one file; replacing it
  touches nothing else. `judge()` returns `MD_BV_WAIT`, `MD_BV_BREAK` or
  `MD_BV_NOBREAK` and fills `margin`, `path` and `phases`.

Causes (`md_cause`, names from `md_cause_name()` in `settings.c`):
`break_farend`, `break_single`, `break_deadline`, `hif_ground`, `oc50`,
`oc51`, `oc50n`, `oc51n` and, in baseline 2 only, `negseq_46bc`.

### 2.2 Signal front end: `dsp.c`

**Computes.** One-cycle phasors of every channel, the residual current
phasor, harmonic magnitudes, symmetrical components, and a high-pass burst
measure.

- `md_dft_push()` / `md_dft_phasor()`: a recursive one-cycle DFT with an exact
  integer accumulator. The basis is a Q24 table (`MD_DFT_Q`) built once by
  `tables()`, indexed by the absolute sample number modulo `MD_N`, so the
  sample leaving the window has the same basis index as the one arriving and a
  steady 50 Hz signal gives a stationary phasor. Inputs are clipped at
  `MD_DFT_CLIP` (2^28 LSB). Because the sums are integers the same input gives
  the same bits on every platform (comment in `dsp.h`); `evidence/wasm/parity.json`
  is the cross-build check. `md_dft_phasor()` returns the RMS phasor in amps or
  volts (scale `MD_I_SCALE_A` 0.001 or `MD_V_SCALE_V` 0.01).
- `md_dft_harmonic()`: harmonic h over the current window, computed directly
  (used for the 3rd harmonic of the residual current).
- `md_seq()`: zero, positive and negative sequence from three phasors.
- `md_hp_push()`: RMS of the second difference x[n] - 2x[n-1] + x[n-2] over
  `MD_HP_WIN` (20 samples, a quarter cycle); `dsp.h` notes it rejects 50 Hz by
  about 38 dB. It sees the high-frequency burst of a conductor parting.

**Inputs.** Raw 9-2LE integers. **Settings.** None. **Decision.** None; this
file only measures.

### 2.3 Far-end view: `farend.c`

**Computes.** The `md_farend` struct from VPRES messages.

- `md_fe_track_init()`: number of nodes, the phases each node measures and its
  presence threshold (from the far-end configuration, `qnx/common/feconf.h`).
- `md_fe_track_msg()`: a VPRES from node i: present bits masked by the node's
  phases, RMS converted from mV to V, receive time kept.
- `md_fe_track_tick()`: a node is fresh when it has been heard from and its
  last message is no older than the freshness limit. A node never heard from
  is not fresh. Unknown is never read as present.

**Where it runs.** In the relay, `edged` runs these functions for every feeder
with its own freshness limit (`--fresh-ms`, default 20 in `qnx/edged/edged.c`)
and publishes `md_farend` in the `farend` shared-memory table. `feederd` reads
it once per millisecond, just before the protection tick
(`read_farend()` in `qnx/feederd/feederd.c`), and marks every node stale if
`edged` itself has not published for `EDGED_STALE_NS` (50 ms, `feederd.c`).
In the host replay (`replay.c`) the same functions run with the
`farend_fresh_us` setting.

### 2.4 Far-end method: `break_far.c` (`md_break_far`)

**Rule in one line.** A phase that a fresh far-end node saw before the event
and no longer sees, with every station voltage healthy and no fault current on
the missing phases first, is a parted conductor; if the far end still sees the
phases whose current dropped, it was a load change.

**Inputs** (`md_break_ctx`): `fe_pre[]` (far-end present bits on the last tick
before the event), the current `md_farend`, `dropped`, `v_healthy`,
`oc_recent`, `rise_pk_a[]`, `steady`, `ms_since_event`, `trigger`.

**Decision, in the order `judge()` applies it:**

1. If `fault_rise_a` is 0 (the older rule) and `oc_recent`: NOBREAK
   (`oc_recent`).
2. If any station voltage is below `v_healthy_pu`: NOBREAK (`v_dip`). A fault
   pulls voltage down; a broken conductor with the source still behind the
   relay does not.
3. For every node: not fresh -> its phases are `stale`; fresh -> its phases
   are `covered`, and `lost |= fe_pre & ~present & phases`. A node that lost a
   phase also contributes every phase it now lacks to `missing`.
4. Cleared-fault rule (`fault_rise_a` > 0): take the largest current rise in
   the last `fault_rise_ms` on the suspect phases (`lost | missing | dropped`)
   and on the others. If the suspect phases rose more than the others by more
   than `fault_rise_a`: NOBREAK (`fault_rise`, `oc_recent`). A fuse or recloser
   that clears a fault removes a node's phase just as a break does, but the
   faulted phase's current rose first; a break only removes current.
5. If any phase is `lost`: wait until 5 ms after the event (a constant in
   `judge()`: "a far-end loss is only trusted once a fault would have shown
   itself"), then BREAK. Tripped phases: `lost & dropped` if that is not empty
   (a two-phase node can lose both phases of a collapsed pair; the station
   drop names the phase), else `lost`. Path: `farend_lost`, `v_healthy`, the
   `drop_x` bits, and `farend_event` if the far-end loss itself was a trigger.
   Margin: how far below its threshold the lost phase's RMS fell,
   (v_thr - rms) / v_thr, lowered to the cleared-fault margin if that is smaller.
6. No phase lost: wait until `settle_ms` has passed and the currents are
   `steady`, or `decide_window_ms` has passed.
7. No phase dropped: wait to `decide_window_ms`, then NOBREAK (`no_drop`).
8. Dropped phases, but no fresh node measures any of them: NOBREAK
   (`farend_stale`), margin 0. This is the known gap of section 5.
9. Dropped phases that a fresh node still sees: wait to `decide_window_ms`,
   then NOBREAK (`farend_present`).

**Settings.** `v_healthy_pu`, `settle_ms`, `decide_window_ms`,
`fault_rise_a`, `fault_rise_ms`, `oc_lookback_ms` (through `oc_recent`), and
through the context `drop_frac`, `drop_min_a`, `ev_di_frac`, `ev_di_min_a`;
the node thresholds come from the far-end configuration.

### 2.5 Station-only method: `break_single.c` (`md_break_single`)

Used in `single` mode, in `full` mode on a feeder with no far-end node, and as
the optional fallback inside `full` mode (2.8). It scores station evidence. By
design it does not use a rise in negative- or zero-sequence current (comment
at the top of the file).

**Features** (`md_single_features()`, indices `MD_SF_*` in `break_iface.h`):

| index | feature | value |
|---|---|---|
| 0 `MD_SF_DROP_FRAC` | largest fall on a dropped phase / its pre-event current | capped at 1 |
| 1 `MD_SF_BURST` | log10 of the burst-ratio peak since the event | 0 when the peak is 1 or less |
| 2 `MD_SF_OTHERS` | largest relative change on a phase that did not drop | capped at 2 |
| 3 `MD_SF_LOADMODEL` | largest fall / largest switchable single-phase load on that phase (`single_phase_max_aN`) | capped at 10; 0 when the load model is not set |
| 4 `MD_SF_TWO_PHASE` | 1 when exactly two phases dropped | 0 or 1 |
| 5 `MD_SF_BIAS` | always 1 | 1 |

**Decision.** `oc_recent` -> NOBREAK; any station voltage below
`v_healthy_pu` -> NOBREAK (`v_dip`); wait for `settle_ms` and steady currents
(or `decide_window_ms`); no drop -> NOBREAK at `decide_window_ms`; all three
phases dropped -> NOBREAK (`three_phase`, a whole-feeder load change); else
score = sum of `single_w0..5` times the features. BREAK when the score exceeds
`single_threshold` (or `single_full_threshold` when it runs as the fallback);
the margin is the score minus the threshold, the tripped phases are the
dropped ones. The `burst` path bit is set when the burst peak reached
`ev_burst`.

**Settings.** `single_threshold`, `single_w0..5`, `single_full_threshold`,
`single_phase_max_a0..2`, `v_healthy_pu`, `settle_ms`, `decide_window_ms`,
`ev_burst`, and the drop and event settings through the context. The weights
are tuned on the development feeder only (`host/eval/tuned.json`, section
"single").

### 2.6 Overcurrent: `oc.c`

**Computes.** IEC 60255-151 standard inverse operate time,
t = TMS x 0.14 / (M^0.02 - 1), M = I / pickup clamped at 20
(`md_iec_si_time()`). `md_oc51_step()` integrates dt / t(M) every
millisecond and operates when the sum reaches 1; below 95 % of pickup it
resets at once, between 95 % and 100 % it holds.

**Where it runs.** `ms_tick()` in `feeder.c`, in every mode (each feeder
process is a complete overcurrent relay as well): 51 and 50 on each phase
current magnitude, 51N and 50N on the residual current phasor (the DFT of
Ia + Ib + Ic). A 51 or 50 trip names the phase; a residual trip names all
three. Trips here are immediate (`do_trip()`), they do not go through the
break state machine.

**Fault detector.** In the same tick, a phase whose magnitude rose more than
max(`fd_frac` x its value 40 ms earlier, `fd_min_a`) counts as a fault-like
rise. Any pickup or fault-like rise stamps `oc_last_ms`; `oc_recent` is true
for `oc_lookback_ms` after it. `rise_pk[]` keeps the largest rise per phase
over `fault_rise_ms` for the cleared-fault rule.

**Settings.** `oc51_pickup_a`, `oc51_tms`, `oc50_pickup_a`,
`oc51n_pickup_a`, `oc51n_tms`, `oc50n_pickup_a`, `fd_frac`, `fd_min_a`,
`oc_lookback_ms`, `fault_rise_ms`. On the evaluated feeders the pickups come
from a setting study of the feeder model (1.2 x peak load for 51,
`study()` in `host/eval/settings.py`), not from tuning.

### 2.7 Conductor on the ground: `hif.c`

A second layer for a conductor that is already down and arcing on a poor
surface. It runs once per cycle (`f->ms % 20 == 0`) in MIDAIR modes, on the
residual current: fundamental magnitude and 3rd harmonic
(`md_dft_harmonic(&f->dft_res, 3, ...)`).

**Rule** (`md_hif_cycle()`): a baseline of both quantities is learned with a
time constant of about 50 cycles (`BASE_ALPHA` 0.02), only from cycles that
do not look like an arc. A cycle is flagged when the element is armed
(`hif_arm_ms`), the 3rd harmonic rose over its baseline by more than
`hif_i3_min_a`, its cycle-to-cycle variation exceeds `hif_var_min`, and (if
`hif_rise_min_a` > 0) the residual fundamental moved by more than that. The
element confirms when at least `hif_confirm_cycles` of the last
`hif_window_cycles` cycles are flagged. `ms_tick()` blocks the trip for
`hif_block_ms` after an overcurrent pickup or a fault-like rise. Cause
`hif_ground`; `sample_event` is set back by the confirmation window.

### 2.8 The engine and its state machine: `feeder.c`

`md_feeder` holds one feeder's whole state: DSP blocks, per-millisecond
quantities, 64 ms of memory phasors, the overcurrent integrators, the break
state machine, the ground-arc state and the latched trip. Public calls:
`md_feeder_init()`, `md_feeder_sample()`, `md_feeder_rearm()`,
`md_feeder_disarm()`, `md_phase_channels()`, `md_features()`.

**Per sample** (`md_feeder_sample()`): DFT of the six channels and the
residual, the high-pass measure of the three currents, and the one-cycle
difference x[n] - x[n-80] whose quarter-cycle RMS is the superimposed
current `delta_a`. Every fourth sample it calls `ms_tick()`.

**Per millisecond** (`ms_tick()`): phasors, sequence currents and the memory
phasor; overcurrent (2.6) and baseline 2; once warmed up, the fault detector
and the burst ratio, burst = high-pass RMS / max(slow baseline,
0.002 x sqrt(2) x |I| in LSB + 50 LSB), with the baseline following at
`HP_BASE_ALPHA` 0.002 per millisecond (about 0.5 s) only while no event is
open; the ground-arc layer (2.7); then the triggers and the break state
machine.

**Triggers.**

| trigger | condition | setting |
|---|---|---|
| `MD_TRIG_CURRENT` | superimposed current on a phase > max(`ev_di_frac` x the phase current 40 ms earlier, `ev_di_min_a`) | `ev_di_frac`, `ev_di_min_a` |
| `MD_TRIG_BURST` | burst ratio on a phase > `ev_burst` | `ev_burst` |
| `MD_TRIG_FAREND` | a fresh node, fresh on the previous tick too, no longer reports a phase it reported | node freshness |

**States** (`md_state`):

```text
 WARMUP --(ms >= 70: learn burst baseline, take far-end picture)--> NORMAL
 NORMAL --(any trigger)--> EVENT
 EVENT  --(judge: BREAK, or WAIT past deadline_ms in fire season)--> TRIPPED   (latched)
 EVENT  --(judge: NOBREAK, or WAIT past deadline_ms)--> HOLDOFF for holdoff_ms --> NORMAL
 HOLDOFF --(far-end phase lost)--> NORMAL, event opened at once on MD_TRIG_FAREND
 any but TRIPPED --(md_feeder_disarm(): breaker reported open)--> OPEN
 TRIPPED / OPEN --(md_feeder_rearm(): breaker closed again)--> HOLDOFF for 70 ms --> NORMAL
```

The hold-off mutes current-triggered events only: a far-end node that reports
a lost phase opens an event at once, while it is still fresh, because a node
fed by the phase it watches may go silent next. After a no-break verdict the
far-end picture that verdict covered is marked as seen (`fe_track()`), so the
same loss does not reopen an event.

**`break_step()`.** When an event opens it records `ev_sample`, takes the
pre-event phasors from 40 ms back (`MD_MEM_BACK_MS`) and the far-end present
bits of the last tick (`fe_pre`). Every millisecond while it is open it fills
`md_break_ctx`:

- `i_pre`, `i_now`: phase current magnitudes before and now;
- `v_pre_pu`, `v_now_pu`: station voltages per unit of `nominal_v_ln` (or of
  the pre-event voltage when `nominal_v_ln` is 0);
- `dropped`: phases whose current fell by more than
  max(`drop_frac` x `i_pre`, `drop_min_a`);
- `steady`: every superimposed current is back below the event threshold;
- `v_healthy`: every `v_now_pu` at or above `v_healthy_pu`;
- `oc_recent`: a pickup or fault-like rise within `oc_lookback_ms`;
- `burst_peak`, `rise_pk_a`, `trigger`, `ms_since_event`.

It then picks the method: `md_break_far` when `mode` is full and the feeder
has far-end nodes, else `md_break_single`. With `full_single_fallback` on, a
far-end NOBREAK that ended in `farend_present` or `farend_stale` (and not in
`oc_recent` or `v_dip`) is scored again by `md_break_single` against
`single_full_threshold`; a BREAK or WAIT from that scoring replaces the
verdict, with cause `break_single`. A verdict closes the event through
`close_event()`, which also stores the first event's verdict and feature
vector for the labeller.

`md_feeder_sample()` returns true exactly once, on the sample where a trip is
decided; `f->trip` then holds the `md_decision`, with `sample_decision` set to
that sample's index. `feederd` sends it as `BKR_CMD_TRIP` and later calls
`md_feeder_disarm()` / `md_feeder_rearm()` from the breaker IED's BKR reports
(`check_breaker()` in `qnx/feederd/feederd.c`).

### 2.9 Features for the labeller: `features.c`

`md_features()` fills `MD_NFEAT` (40) floats from the engine state at a
verdict: currents before and now and their relative change, station voltages
per unit and their change, log burst, sequence currents now and before, the
number of dropped phases, `oc_recent`, the far-end trigger, the share of live
far-end phases lost, whether far-end data was present, the time since the
event, the angle change per phase, the ground-arc rise and flagged cycles, the
superimposed-current peaks, the largest overcurrent integrator, the load per
unit of the 51 pickup and the residual current. Every entry is a ratio, a per
unit value, a flag or a time, so nothing depends on the feeder's size. The
labeller only names events for the crew ticket; it has no path to a trip. The
recorder writes three groups of it into `event.json` as `measures`
(`qnx/recorder/recorder.c`).

### 2.10 Settings by name: `settings.c`

`md_settings_default()` sets the defaults (section 6). One table of
`{name, offset, type}` drives `md_settings_set()`, `md_settings_get()` and
`md_settings_name()`, so a setting has one name in `feederd`'s settings
file, the Python binding and the tuner. `md_settings_set()` refuses an
unknown name, NaN, an out-of-range or non-integer counter, a boolean other
than 0 or 1 and a mode other than 0 to 3. `md_settings_parse()` reads
`name value` or `name = value` lines with `#` comments; `mode` also takes the
words `full`, `single`, `base_51`, `base_46bc`; lines before any section apply
to every feeder and lines under `[F1]` to `[F8]` to one feeder; the first bad
line stops parsing and its number is returned negated. `feederd` hashes the
settings in force as CRC-32 over `name=value` lines (`settings_crc()` in
`qnx/feederd/feederd.c`), and the recorder writes that hash into every
`event.json`.

### 2.11 Offline replay: `replay.c`

`md_replay()` runs one feeder's recorded rows (8 int32 per sample; In and Vn
ignored) and its VPRES messages through a fresh engine. Sample i is at
i x 250,000 ns; every message whose arrival time is at or before that is
applied with `md_fe_track_msg()`, then `md_fe_track_tick()` ages the nodes
against `farend_fresh_us`. It stops at the first trip and returns the trip,
the first event's verdict, the number of events, the feature vector, the
samples read, and the non-trip verdict that came closest to a trip.
`md_abi_size()` lets a foreign-function binding check the struct sizes it
assumes. Every number in `evidence/dev/` and `evidence/heldout/` and both
JSON files of section 3 come from this function.

## 3. Worked example: the development-feeder break

The record the project site replays is `dev-ieee13-brk-00000`: a conductor
break on the IEEE 13 development feeder. Its input is
`site/public/relay/dev-ieee13-brk-00000.bin.gz`; the host replay's decisions
for each relay mode and far-end link are in `site/public/relay/records.json`
(written by `site/scripts/export_record.py`), and the browser build's check
against them is `evidence/wasm/parity.json`.

### 3.1 The record

| quantity | value | source |
|---|---|---|
| sample rate `fs` | 4000 | `site/public/relay/records.json` |
| time of the break `t_evt_s` | 0.6043 s | `site/public/relay/records.json` |
| samples in the record `n` | 19672 | `site/public/relay/records.json` |
| far-end messages `nv` | 4915 | `site/public/relay/records.json` |
| far-end nodes, phases each (`farend_phases`) | 7, 6, 7, 7 (node 1 measures B and C; the others A, B, C) | `site/public/relay/records.json` |
| fall time of the conductor `fall_ms` | 1313.6 ms | `site/public/relay/records.json` |
| conductor height | 8.464 m | `evidence/dev/rows.jsonl` (`height_m`, mode full) |

### 3.2 MIDAIR, far-end link working

| quantity | value | source |
|---|---|---|
| trip, cause | true, `break_farend` | `records.json` `modes.full.runs.working`; `evidence/wasm/parity.json` |
| `sample_event` | 2427 | same |
| `sample_decision` | 2491 | same |
| `decision_ms` (decision after the break) | 18.45 | same |
| `path` | `drop_a`, `v_healthy`, `farend_lost`, `farend_event` | same |
| samples read | 2492 | same |
| margin | 0.31862443685531616 | `evidence/dev/rows.jsonl` (`margin`, mode full) |
| line dead after the break (decision + 5 ms + 60 ms breaker model) | 83.45 ms | `evidence/dev/rows.jsonl` (`dead_ms`) |
| height of the conductor when the line is dead | 8.4298420582375 m | `evidence/dev/rows.jsonl` (`height_at_dead_m`) |

Step by step, with the arithmetic shown so it can be checked against the
values above:

1. **The break.** At `t_evt_s` = 0.6043 s, i.e. sample 0.6043 x 4000 =
   2417.2, the conductor parts on phase A (span 650632, phase 1 in
   `evidence/pipeline/host_break.json`).
2. **The event opens at sample 2427** (`sample_event`): 2427 / 4000 -
   0.6043 = 2.45 ms after the break, on a station trigger (superimposed
   current or burst, table in 2.8); the far-end trigger joins later. The
   engine freezes the pre-event phasors from 40 ms earlier and the far-end
   present bits of the last tick (`fe_pre`), and calls `md_break_far` every
   millisecond.
3. **The method waits.** No node has lost a phase yet, and `settle_ms` (32 in
   the dev settings, `records.json`) has not passed, so `judge()` returns WAIT
   at every tick (rule 6 of 2.4).
4. **The far end reports the loss.** The first change of a node's present
   bits after the break is node 2 reporting present bits 6 (B and C, phase A
   gone), with RMS 113297 / 284085 / 289785 mV, arriving 0.622728 s into the
   record. This message is the VPRES example in
   `evidence/protocol/frames.txt`, written by `tools/frame_dump.py` from the
   same `.bin.gz`.
5. **The decision at sample 2491** (`sample_decision`), the first protection
   tick after that message: 2491 / 4000 = 0.62275 s; minus 0.6043 s =
   18.45 ms, the `decision_ms` above. It is 2491 - 2427 = 64 samples, 16 ms,
   after the event opened, past the 5 ms rule of 2.4 rule 5. The loss itself
   is also a trigger (`farend_event`); `lost` = A, `dropped` includes A, so
   the trip names phase A (`drop_a`). Station voltages stayed healthy
   (`v_healthy`), and the cleared-fault rule (`fault_rise_a` 99.18 A in the
   dev settings) did not veto: the missing phase had not risen more than the
   other phases by that much.
6. **Margin.** 0.3186 is (v_thr - rms) / v_thr for node 2's phase A (2.4
   rule 5): node 2's threshold is 166.27687752661222 V (`farend_vthr[2]` in
   `site/public/relay/records.json`) and its phase A RMS 113297 mV, so
   (166.2769 - 113.297) / 166.2769 = 0.3186.
7. **The rest is the breaker model** used by every evaluation (`T_IO_S` and
   `T_BREAKER_S` in `host/eval/metrics.py`): 18.45 + 5 + 60 = 83.45 ms
   (`dead_ms`), long before the 1313.6 ms fall. The relay's own measurements at
   that verdict, recorded by the real host processes in
   `evidence/pipeline/host_break.json` (`record.event.measures`): phase A
   current changed by -0.4929 per unit of its pre-event value, B by -0.0089,
   C by -0.0835; station voltages 1.0536, 1.0399, 1.0563 pu; 0.091 of the live
   far-end phases lost (one of the eleven phases the four nodes measure).

The same break played through the real host processes over sockets
(`svpub`, `samplerd`, `edged`, `feederd`, `lockoutd`) was decided at sample
2495 with the same cause, path and margin (`record.event.decision` in
`evidence/pipeline/host_break.json`), one protection tick after the replay.
That run is a functional test on a development host, not a timing
measurement.

### 3.3 The other relay modes and far-end links

From `site/public/relay/records.json` (and matched by the browser build in
`evidence/wasm/parity.json`):

| mode | far-end link | trip | cause | `sample_decision` | `decision_ms` | path | samples read |
|---|---|---|---|---|---|---|---|
| full | working | yes | `break_farend` | 2491 | 18.45 | drop_a, v_healthy, farend_lost, farend_event | 2492 |
| full | every message 50 ms late (`late50`) | yes | `break_farend` | 2691 | 68.45 | drop_a, drop_c, v_healthy, farend_lost, farend_event | 2692 |
| full | lost at the break (`lost`) | no | | | | | 19672 |
| single | any of the three | yes | `break_single` | 2563 | 36.45 | drop_a, drop_c, v_healthy, single_ended, burst | 2564 |
| base_51 | any | no | | | | | 19672 |
| base_46bc | any | yes | `negseq_46bc` | 5831 | 853.45 | | 5832 |

Reading the rows:

- **late50.** The loss report arrives 50 ms later, so the far-end method keeps
  waiting inside `decide_window_ms` (80 ms in the dev settings) and trips when
  it arrives. By then phase C's current also meets the drop rule (`drop_c`);
  the tripped phase is still `lost & dropped`.
- **single.** The station-only method needs `settle_ms` and steady currents
  before it scores: 2563 - 2427 = 136 samples, 34 ms after the event. Its
  margin on the dev run is 3.311232805252075 (`first_event_margin`, mode
  single, `evidence/dev/rows.jsonl`). It does not read the far end, so the link
  makes no difference.
- **base_51.** A broken conductor removes current; the 51/51N relay never
  picks up.
- **base_46bc.** The I2/I1 element needs the ratio above `bc46_ratio` for
  `bc46_delay_ms` (829 ms in `records.json`); it trips at 853.45 ms and names
  no phase. With the breaker model the line is dead 918.45 ms after the break
  (`dead_ms`, mode base_46bc, `evidence/dev/rows.jsonl`), still inside this
  conductor's 1313.6 ms fall. On the held-out feeders this element was dead before ground on
  <!--claim:heldout.ieee34.base_46bc.air-->103<!--/claim--> of
  <!--claim:heldout.ieee34.base_46bc.breaks-->240<!--/claim--> breaks on IEEE 34
  and <!--claim:heldout.ieee123.base_46bc.air-->14<!--/claim--> of
  <!--claim:heldout.ieee123.base_46bc.breaks-->241<!--/claim--> on IEEE 123
  (`evidence/heldout/RESULTS.md`).
- **full, lost.** See section 5.

## 4. Why non-break events do not trip

The far-end method trips only on a phase that a fresh node stops seeing
(2.4 rule 5). Most non-break events never remove voltage at the far end, so
they end in `farend_present`, `no_drop` or `v_dip`. The single-ended method
relies on its score and on the three-phase and voltage rules. Per kind:

| event | what the station sees | what stops a break trip |
|---|---|---|
| Motor start | all three currents rise, voltage sags | no phase drops: `no_drop` at `decide_window_ms`; a deep sag: `v_dip`; the far end keeps every phase. The inrush is a rise, not a drop, so `MD_SF_DROP_FRAC` is 0 |
| Load step (load off) | one or more currents fall | the far end still sees the phase: `farend_present` at `decide_window_ms`; three phases falling together: `three_phase` in the single-ended method; otherwise the single-ended score (2.5) must clear its threshold |
| Fault | currents rise sharply, voltage collapses | `v_dip`; the fault detector sets `oc_recent`; the 50/51 elements handle the fault and trip with an `oc*` cause. If a fuse then clears it and a node loses the phase, the cleared-fault rule vetoes (`fault_rise`) because that phase rose first |
| Capacitor switching | a high-frequency burst, a step in reactive current | the burst opens an event, but the far end keeps every phase (`farend_present` or `no_drop`); a three-phase bank changes all three currents together (`three_phase` in the single-ended method) |
| Ground-arc layer during any of these | residual 3rd harmonic may rise | blocked for `hif_block_ms` after any overcurrent or fault-like rise; needs `hif_confirm_cycles` flagged cycles |

What the evidence shows:

- **The motor start the site replays** (`dev-ieee13-motor_start-00350`) does
  not trip in any mode with any far-end link: every run reads all 21248
  samples with `trip: false` (`site/public/relay/records.json`,
  `evidence/wasm/parity.json`).
- **Development feeder, tuning split:** 342 non-break events (load_step 129,
  motor_start 58, cap_switch 48, der_trip 45, cold_load 39, fuse_blow 23), 0
  false trips; and 18 overcurrent events, all 18 tripped
  (`summary["ieee13/full"]` in `evidence/dev/results.json`). These are
  tuning numbers, not claims.
- **Soak on the dev settings:** no trip by the break detector over every kind
  played; the trips that did occur were the 51/51N element timing out on
  clips whose steady load is above its pickup (`evidence/soak/RESULTS.md`,
  table "kind" and section "Overload trips").
- **Held-out feeders, never tuned on:**
  <!--claim:heldout.both.full.false_trips-->2<!--/claim--> false trips in
  <!--claim:heldout.both.nonbreak-->560<!--/claim--> non-break events
  (`evidence/heldout/RESULTS.md`).

**Still failing.** The storm-maker found
<!--claim:storm.cases_found-->14<!--/claim--> cases that fooled the relay on
the development feeder; <!--claim:storm.still_failing-->7<!--/claim--> still
fail, each published with the reason in `evidence/storm/REPORT.md`. In short:
R007, R013 and R014 are breaks masked by a single-phase load switching on just
before the break on the same phase, which the cleared-fault rule cannot tell
from a fuse clearing a high-resistance fault, so the relay misses them; R009
to R012 are trips by the standard 51 element on heavy load at the
setting-study pickup, not by the break detector.

## 5. Known gap: the far-end link lost at the break

If nothing from the far end arrives once the wire parts, the full-mode relay
does not trip on the break. In `site/public/relay/records.json` the
`full / lost` run of `dev-ieee13-brk-00000` reads all 19672 samples with
`trip: false`, and the browser build agrees (`evidence/wasm/parity.json`).

Why, in the code: the nodes' last messages arrive before the break and age
past the freshness limit (`farend_fresh_us` in the replay, `edged --fresh-ms`
on the relay) before the method judges the currents at `settle_ms`. With no
fresh node, no phase can be `lost`, and the dropped phases are not `covered`,
so `judge()` in `break_far.c` returns NOBREAK with `farend_stale` and margin 0
(2.4 rule 8). The event is recorded, the feeder keeps its overcurrent
protection, and an event still undecided at `deadline_ms` trips only in fire
season (`fire_season`).

The station-only fallback for exactly this case exists
(`full_single_fallback`, scored against `single_full_threshold`), but it
**ships off**: the default in `settings.c` is false, and the dev tuning left
it off because on the development feeder, where the far-end link never
failed, no fallback threshold improved the result (stage 3 of
`host/eval/tune.py`; the `full` section of `host/eval/tuned.json` holds only
`fault_rise_pu`). The same record in `single` mode, which never reads the far
end, trips at 36.45 ms with the link lost (section 3.3). The project FAQ says
the same (`site/faq/index.html`, "What if the far-end radio or network goes
quiet?").

The wider blind zone, a break with no far-end node beyond it on that phase,
is measured in `evidence/coverage/`: of
<!--claim:coverage.ieee34.blind_breaks-->48<!--/claim--> such breaks on IEEE 34
and <!--claim:coverage.ieee123.blind_breaks-->121<!--/claim--> on IEEE 123,
<!--claim:coverage.ieee34.blind_air-->0<!--/claim--> and
<!--claim:coverage.ieee123.blind_air-->0<!--/claim--> were dead before ground.

## 6. Settings reference

Generated from `md_settings_default()` and the name table in
`qnx/detect/settings.c` (order as in the table); units from the field comments
in `qnx/detect/md_types.h`. "Dev feeder" is the value the host replay used for
the records of section 3 (`site/public/relay/records.json`; `single_w*` from
the `single` mode, `bc46_*` from `base_46bc`, everything else from `full`),
rounded to four significant figures; "default" means the feeder uses the
`settings.c` default. Those values are tuned on the development split only
(`host/eval/tuned.json`, amps stored per unit of the feeder's peak load) or
come from the setting study (`host/eval/settings.py`).

| setting | default | unit | meaning | dev feeder |
|---|---|---|---|---|
| `mode` | 0 (full) | - | 0 full (far-end method where nodes exist, else single-ended), 1 single, 2 base_51, 3 base_46bc | 0 |
| `fire_season` | false | bool | trip an event still undecided at `deadline_ms` (cause `break_deadline`) | default |
| `nominal_v_ln` | 0.0 | V RMS | 1 pu for the station voltage checks; 0 uses the pre-event voltage | 2402 |
| `oc51_pickup_a` | 600.0 | A RMS | 51 phase time-overcurrent pickup (IEC standard inverse) | 793.4 |
| `oc51_tms` | 0.1 | - | 51 time multiplier | 0.1 |
| `oc50_pickup_a` | 0.0 | A RMS | 50 instantaneous phase pickup; 0 disables | default |
| `oc51n_pickup_a` | 0.0 | A RMS | 51N residual (3I0) pickup; 0 disables | 396.7 |
| `oc51n_tms` | 0.1 | - | 51N time multiplier | 0.1 |
| `oc50n_pickup_a` | 0.0 | A RMS | 50N instantaneous residual pickup; 0 disables | default |
| `fd_frac` | 1.0 | ratio | fault detector: rise over the value 40 ms earlier, as a fraction of it | 1.6 |
| `fd_min_a` | 50.0 | A RMS | fault detector: smallest rise counted | 171.9 |
| `ev_di_frac` | 0.03 | ratio | event start: superimposed current over the current 40 ms earlier | 0.08 |
| `ev_di_min_a` | 2.0 | A RMS | event start: smallest superimposed current | 6.777 |
| `ev_burst` | 4.0 | ratio | event start: high-frequency burst ratio | 16 |
| `drop_frac` | 0.03 | ratio | phase counted as dropped: fall as a fraction of its pre-event current | 0.155 |
| `drop_min_a` | 2.0 | A RMS | phase counted as dropped: smallest fall | 10.08 |
| `v_healthy_pu` | 0.85 | pu | every station phase voltage must stay at or above this | default |
| `farend_fresh_us` | 20000 | us | a VPRES older than this is unknown (replay; on the relay `edged --fresh-ms` sets the limit) | default |
| `settle_ms` | 25 | ms | wait after the event before judging currents | 32 |
| `decide_window_ms` | 60 | ms | far-end method: wait this long for a far-end loss | 80 |
| `deadline_ms` | 150 | ms | hard deadline: an open event is closed here | default |
| `oc_lookback_ms` | 200 | ms | an overcurrent pickup or fault-like rise within this window sets `oc_recent` | default |
| `holdoff_ms` | 100 | ms | after a no-break verdict, current-triggered events are muted this long | default |
| `fault_rise_a` | 0.0 | A RMS | cleared-fault rule: veto when the missing phases rose this much more than the rest; 0 uses `oc_recent` instead | 99.18 |
| `fault_rise_ms` | 1000 | ms | window for the largest rise per phase | default |
| `single_threshold` | 1.0 | score | single-ended method trips above this | default |
| `single_w0` | 1.0 | weight | feature: drop fraction | 3.752 |
| `single_w1` | 1.0 | weight | feature: log10 burst ratio | 1.761 |
| `single_w2` | -1.0 | weight | feature: largest relative change on a phase that did not drop | -0.9975 |
| `single_w3` | 0.5 | weight | feature: drop / largest switchable single-phase load | -0.1252 |
| `single_w4` | 0.0 | weight | feature: exactly two phases dropped | -0.4792 |
| `single_w5` | 0.0 | weight | bias | -1.082 |
| `full_single_fallback` | false | bool | full mode: also score drops that no fresh node covers, single-ended | default (off) |
| `single_full_threshold` | 2.0 | score | threshold for that fallback | default |
| `single_phase_max_a0` | 0 (not set by `md_settings_default`) | A RMS | largest switchable single-phase load, phase A | 238.6 |
| `single_phase_max_a1` | 0 (not set) | A RMS | largest switchable single-phase load, phase B | 96.64 |
| `single_phase_max_a2` | 0 (not set) | A RMS | largest switchable single-phase load, phase C | 164.5 |
| `hif_i3_min_a` | 1.0 | A RMS | ground-arc layer: residual 3rd-harmonic rise floor | 6.777 |
| `hif_var_min` | 0.05 | ratio | ground-arc layer: cycle-to-cycle variation floor | 0.31 |
| `hif_rise_min_a` | 0.0 | A RMS | ground-arc layer: residual fundamental rise floor; 0 disables | default |
| `hif_window_cycles` | 10 | cycles | ground-arc layer: sliding window (at most `MD_HIF_MAX_WIN`, 32) | 19 |
| `hif_confirm_cycles` | 6 | cycles | ground-arc layer: flagged cycles needed in the window | 16 |
| `hif_arm_ms` | 400 | ms | ground-arc layer: learn the baseline this long before arming | default |
| `hif_block_ms` | 1000 | ms | ground-arc layer: blocked this long after an overcurrent or fault-like rise | 2100 |
| `bc46_ratio` | 0.25 | ratio | baseline 2: I2/I1 pickup | 0.3787 |
| `bc46_i1_min_a` | 5.0 | A RMS | baseline 2: smallest I1 | 21.52 |
| `bc46_delay_ms` | 500 | ms | baseline 2: I2/I1 above pickup this long | 829 |

Counters (`_ms`, `_us`, `_cycles`) must be whole numbers in range; booleans
are 0 or 1 (`md_settings_set()`). In full mode with the fallback switched on,
the fallback uses whatever `single_w*` the full-mode settings carry; in the
dev settings of `records.json` those are the defaults, because the tuned
weights are stored under the `single` mode only.
