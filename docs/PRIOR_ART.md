# Prior art and patents

This page lists published methods and patents close to what MIDAIR does, and
states exactly which of their elements MIDAIR uses. It is a working engineering
record, **not legal advice and not a freedom-to-operate opinion**. Whether any
claim reads on MIDAIR is a decision for the project owner after reading the full
claim text at the linked sources.

## What MIDAIR claims as its own

- The crash-contained architecture: one process per feeder, one process that
  owns every breaker, and a failure of any other process cannot move a breaker
  or blind another feeder.
- The lockout that survives a process crash, a reboot and a power cut (two
  alternating CRC-checked copies, written and synced before a trip is
  acknowledged; "unknown is locked" at boot).
- The storm-maker: a search loop that proposes, optimises and shrinks
  scenarios that fool the relay, and turns each one into a permanent test.
- The evidence method: every number recomputed from recorded evidence by a
  script, on feeders the detector was never tuned on.

## What MIDAIR does not claim

Detecting a broken conductor, tripping before the conductor reaches the ground,
testing a line before closing, and blocking a reclose are all published prior
art. MIDAIR implements them; it did not invent them.

## Published methods

| Method | Source | What it does | Used in MIDAIR |
|---|---|---|---|
| Falling-conductor protection ("catching falling conductors in midair") | W. O'Brien, E. Udren, K. Garg, D. Haes, B. Sridharan, IEEE, 2016 (cited in US 12,449,465) | Detects a broken distribution conductor and trips in the window between the break and ground contact, using measurements along the feeder. | Yes, as the overall goal and the use of far-end measurements. |
| Single-ended broken-conductor detection | K. Dase, S. Harmukh, A. Chatterjee, Schweitzer Engineering Laboratories, 2019 (cited in US 12,449,465) | Detects and locates broken conductors on high-voltage lines from one end using line charging current, to prevent autoreclose onto permanent faults. | No. MIDAIR's single-ended mode uses a different set of quantities (see below). |
| Negative-sequence ratio broken-conductor element (I2/I1) | Standard element in commercial feeder relays (ANSI 46BC) | Alarms or trips when I2/I1 exceeds a setting for a time delay. | Only as a comparison baseline (`host/baselines/`). Not in the MIDAIR detector. |
| Pulse testing before closing | S&C Electric, PulseClosing technology in the IntelliRupter PulseCloser (https://www.sandc.com/en/products--services/products/intellirupter-pulsecloser-fault-interrupter/) | Confirms there is no fault on the line before closing. | The idea of a test before any close. MIDAIR's line check is a probe energisation through a limiting resistor plus far-end voltage confirmation. |
| IEC standard-inverse overcurrent (50/51, 50N/51N) | IEC 60255-151 | Time-overcurrent protection. | Yes, as the standard protection inside every feeder process and as baseline 1. |
| High-impedance fault features (third harmonic, arc randomness, V-I trajectory) | Published HIF literature; open-source V-I trajectory feature code (BSD-3) | Detects a conductor arcing on a poor ground surface. | Yes, as the second layer ("caught on the ground"). |

## Patents

### US 12,449,465 B2

- Title: "Electric distribution line ground fault prevention device using dual parameter high sensitivity monitoring small current reduction with small increase in negative sequence current".
- Assignee (as listed): Milo Group LLC; later assignment recorded to Viking Distribution Solutions, LLC. Priority 2022-12-09, granted 2025-10-21.
- Source: https://patents.google.com/patent/US12449465B2/en
- Independent claims: 1, 7 and 13. In summary (read the full text at the source):
  - Claim 1: a device for preventing ground faults on a distribution line, with a microprocessor that detects a change in undercurrent and a change in **negative-sequence** overcurrent, compares each with a stored acceptable range, and signals a line-break fault when both are outside range.
  - Claim 7: the same with **zero-sequence** overcurrent in place of negative-sequence.
  - Claim 13: two independent modules combining the two checks above.
- **MIDAIR elements compared:**
  - MIDAIR's far-end method (`qnx/detect/break_far.c`) decides on a per-phase current drop at the station **plus** the loss of that phase's voltage at the far end. It does not use a negative- or zero-sequence current rise as a decision input.
  - MIDAIR's single-ended method (`qnx/detect/break_single.c`) scores a per-phase current drop, healthy station voltages, the arc burst in the residual waveform and a per-feeder load model. It deliberately does not combine undercurrent with a negative- or zero-sequence overcurrent change.
  - Baseline 2 (the I2/I1 element) uses negative sequence; it is a comparison baseline only.

### US 12,074,424 B2

- Title: "End of line protection with trip signal engaging".
- Assignee (as listed): Viking Sentinel Technology LLC. Earliest priority 2019-02-15, granted 2024-08-27.
- Source: https://patents.google.com/patent/US12074424B2/en
- Independent claims: 1 (method) and 17 (system). In summary (read the full text at the source):
  - Claim 1: measure potential from a three-phase transformer at one end of the lines; detect a voltage unbalance and/or negative-sequence voltage unbalance; transmit a trip signal from another device to the interrupting device without use of a positive-sequence power source, blocking reclosing; detection by a tripping apparatus with four conductors (three tapping the transformer, one ground or neutral).
  - Claim 17: a corresponding system with far-end sensors, the transformer, the tripping apparatus, a transmitter and an interrupting device blocked from closing.
- **MIDAIR elements compared (this is the closer of the two):**
  - MIDAIR uses far-end voltage measurement (`firmware/farend-pico`, three phase-to-neutral voltages) and the relay blocks closing after a break. Both are elements that appear in these claims.
  - MIDAIR's far-end node reports per-phase **presence** (RMS above a threshold) and RMS values over IEC 61850 GOOSE; the trip decision is made by the relay at the station, which also requires a matching current drop. The breaker is commanded by the relay, not by the far-end device.
  - Whether these differences matter for the claims is a legal question. The far-end method is one swappable file behind `qnx/detect/break_iface.h`; the single-ended method and the second (ground) layer work without any far-end device.

## Where the detector can be swapped

`qnx/detect/break_iface.h` defines one interface (`md_break_method`). The
methods are separate files (`break_far.c`, `break_single.c`) selected per feeder
in `feeders.json`. Replacing a method touches no other module.

## Open decision for the project owner

Read the full independent claims of both patents at the links above and decide
whether the far-end method should stay enabled by default, be replaced, or be
offered only as an option. Until then the code keeps both methods and the
results report them separately.
