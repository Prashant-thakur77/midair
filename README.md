<div align="center">

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/img/logo-dark.svg">
  <img src="docs/img/logo.svg" alt="MIDAIR" width="360">
</picture>

### A snapped power line is dead before it lands, and stays dead until the line proves it's whole.

[![ci](../../actions/workflows/ci.yml/badge.svg)](../../actions/workflows/ci.yml)
![QNX SDP 8.0](https://img.shields.io/badge/QNX%20SDP-8.0-141a12?style=flat-square)
![C11](https://img.shields.io/badge/C-11-2f4a78?style=flat-square)
![IEC 61850](https://img.shields.io/badge/IEC%2061850-9--2LE%20%C2%B7%20GOOSE-2f4a78?style=flat-square)
![Raspberry Pi 5](https://img.shields.io/badge/target-Raspberry%20Pi%205%20%C2%B7%20QEMU-141a12?style=flat-square)
![Claims](https://img.shields.io/badge/every%20number-checked%20by%20script-8e2f35?style=flat-square)
![Low voltage only](https://img.shields.io/badge/rig-low%20voltage%20only-8e2f35?style=flat-square)
[![Licence](https://img.shields.io/badge/licence-Apache--2.0-141a12?style=flat-square)](LICENSE)
[![Live site](https://img.shields.io/badge/live%20site-midair.prashantthakur.dev-2f4a78?style=flat-square)](https://midair.prashantthakur.dev)

**[Drop the wire on the live site →](https://midair.prashantthakur.dev)** · **[Watch the film (3 min) →](https://youtu.be/XzZ5iz7QBSk)**

[Try it](#try-it-in-your-browser) · [The problem](#the-problem) · [Results](#results) · [How it works](#how-it-works) · [Getting started](#run-it) · [Hardware](#hardware) · [Where the QNX code is](#where-the-qnx-code-is) · [Evidence method](#the-evidence-method) · [Roadmap](#roadmap) · [Troubleshooting](#troubleshooting)

</div>

<p align="center"><img src="docs/img/fall.gif" alt="The fall, recorded from the project site: the line whole, then a conductor parts, the relay trips, the breaker opens and the wire lands dead, with the time to spare shown above the span" width="100%"></p>
<p align="center"><sub>The project site's hero, replaying the committed host demo (<code>evidence/demo/host.json</code>). Simulated; host milliseconds are functional, not a timing claim.</sub></p>

A conductor that parts at the top of a 9 m pole reaches the ground in about 1.35 s (free fall,
√(2h/g)). Ordinary overcurrent protection sees it only when it lands, or not at all, because a
broken wire draws little current. **MIDAIR is a distribution-feeder protection relay for QNX 8.0
that uses that second.** It sees the break in the first cycles, opens the breaker while the wire is
still falling, and refuses every reclose until a line check proves every phase reaches the far end
of the feeder again. That refusal holds through a process crash, a reboot and a power cut.

> [!WARNING]
> **Low voltage only.** The demonstration rig runs from a current-limited, fused 24 V DC supply.
> MIDAIR is not a certified protection relay and is not for use on a real network.

## At a glance

| | MIDAIR | Our baselines | Source |
|---|---|---|---|
| Held-out breaks with a far-end node beyond them, dead before ground | **<!--claim:heldout.ieee34.full.air_covered-->192<!--/claim--> of <!--claim:heldout.ieee34.full.covered_breaks-->192<!--/claim-->** (IEEE 34) · **<!--claim:heldout.ieee123.full.air_covered-->120<!--/claim--> of <!--claim:heldout.ieee123.full.covered_breaks-->120<!--/claim-->** (IEEE 123) | 51/51N overcurrent: <!--claim:heldout.ieee34.base_51.air-->0<!--/claim--> · <!--claim:heldout.ieee123.base_51.air-->0<!--/claim--> | `evidence/heldout/` |
| False trips on held-out non-break events | **<!--claim:heldout.both.full.false_trips-->2<!--/claim-->** in <!--claim:heldout.both.nonbreak-->560<!--/claim--> | | `evidence/heldout/` |
| Median decision time, held-out | **<!--claim:heldout.ieee34.full.p50_ms-->24.8 ms<!--/claim-->** · **<!--claim:heldout.ieee123.full.p50_ms-->25.7 ms<!--/claim-->** | | detector library on recorded waves |
| Screen server crashes 50 times in the worst second | **<!--claim:faults.hmi_crash.isolated.dead-->50/50<!--/claim-->** wires dead before ground | our one-process build: <!--claim:faults.hmi_crash.monolith.dead-->44/50<!--/claim--> | `evidence/faults/` |
| Lock still held after the power is pulled | **<!--claim:faults.power_cut.isolated.lock_held-->50/50<!--/claim-->** | | `evidence/faults/` |
| On QNX 8.0 (QEMU x86_64), security policy enforced: refusals, `kill -9` under SLM, control room | **<!--claim:target.qemu.checks-->19/19<!--/claim-->** checks; falling wire dead <!--claim:target.qemu.demo.dead_s-->1.2 s<!--/claim--> before ground; after a hard reset, <!--claim:target.qemu.power_cut-->still locked<!--/claim--> | | `evidence/target/qemu/` |
| Lockout rules checked against the real processes | **<!--claim:lockout.checks-->29/29<!--/claim-->** | | `evidence/lockout/` |
| Cases the storm-maker found that fooled the relay | **<!--claim:storm.cases_found-->14<!--/claim-->**: <!--claim:storm.fixed-->7<!--/claim--> fixed, <!--claim:storm.still_failing-->7<!--/claim--> still fail, all published | | `evidence/storm/` |

Every number in this file sits between `claim` markers and is recomputed from its evidence file by
`tools/check_claims.py` on every change; CI fails if one drifts. Misses are shown in the same
tables as wins.

## Try it in your browser

Nothing to install. The workspace at **https://midair.prashantthakur.dev/app/** holds every tool in
one place, each running on the same exported evidence and, where it says so, on the relay's own C code
compiled to WebAssembly.

| Tool | What you do | What it shows |
|---|---|---|
| [A real run](https://midair.prashantthakur.dev/app/#real) | Play the control-room recording, then replay a terminal run | A screen recording of the real control room while every process runs (host build, simulated feeder), and three runs recorded by `tools/record_cast.py` (`evidence/casts/`): the demo, the lockout's checks (<!--claim:lockout.checks-->29/29<!--/claim--> in the committed run), and a crash-a-process trial on both builds, each line at the time it printed |
| [The control room](https://midair.prashantthakur.dev/control-room/) | Open any screen: network, fall clock, phasors, events, lockout | The real HMI (`hmi/`), built to replay a session recorded from the running processes by `tools/record_hmi_session.py`: every message crewd sent, the event records it served, and lockoutd's real answers to two crew asking to close a broken line |
| [Drop the wire](https://midair.prashantthakur.dev/app/#fall) | Break a conductor, slow it down 20 times, change the pole height | The committed host demo's own timeline: trip, breaker open, landing |
| [The bench](https://midair.prashantthakur.dev/app/#bench) | Release the latch, pull the Pi's power, repair and close | The table-top rig from `hardware/`, simulated board by board, with the process bus and the hardwired trip line |
| [Run the relay's code](https://midair.prashantthakur.dev/app/#records) | Pick a recorded event, a relay and a far-end link case, press run | `qnx/detect/*.c` deciding on every 4 kHz sample in your browser, checked against the host build on the page: <!--claim:wasm.runs_matched-->24 of 24<!--/claim--> cases match |
| [The labeller's second opinion](https://midair.prashantthakur.dev/app/#records) | Shown under every run | The labeller's neural network (`qnx/labeller/mlp.c`) naming the event; matches the host bit for bit on <!--claim:labeller.wasm_equivalence-->1,000 of 1,000<!--/claim--> vectors |
| [Crash a process](https://midair.prashantthakur.dev/app/#crash) | Pick a fault to inject in the worst second | Every trial of the fault campaign, isolated processes against our one-process build |
| [Try to close it](https://midair.prashantthakur.dev/app/#close) | Try every way to get a locked breaker closed | Each refusal is a rule of `lockoutd`, checked against the real processes |
| [The breaker gate](https://midair.prashantthakur.dev/app/#gate) | Send open and close requests as different callers | Who the security policy lets through `/dev/breaker` |
| [Storm-maker cases](https://midair.prashantthakur.dev/app/#storm) | Read the list | Every event that fooled the relay, fixed or not, and why |
| [Fall-time margin](https://midair.prashantthakur.dev/app/#margin) and [node planner](https://midair.prashantthakur.dev/app/#planner) | Enter your own line | Whether your breaker beats the fall; where far-end nodes are needed |

<p align="center"><img src="docs/img/workspace.png" alt="The MIDAIR workspace: a tool list on the left (watch it, the bench, check your own line, inside the relay, try to break it) and the simulated bench on the right" width="100%"></p>

## The problem

A conductor that parts does not go dead. It falls with the full feeder voltage on it, onto dry grass,
a road, a fence or a person, and on most feeders nothing opens the breaker while it falls:

| What protects a feeder today | Why it misses a falling conductor | On our held-out feeders (dead before ground) |
|---|---|---|
| Time and instantaneous overcurrent (51/51N, 50/50N) | A break removes load, so current falls instead of rising. On the ground, a high-impedance contact can draw less than the load did. | <!--claim:heldout.ieee34.base_51.air-->0<!--/claim--> of <!--claim:heldout.ieee34.full.breaks-->240<!--/claim--> (IEEE 34), <!--claim:heldout.ieee123.base_51.air-->0<!--/claim--> of <!--claim:heldout.ieee123.full.breaks-->241<!--/claim--> (IEEE 123), our 51/51N baseline |
| Broken-conductor element (negative-sequence ratio I2/I1) | Needs enough unbalance at the station and a long enough delay to ride through load changes | IEEE 34: <!--claim:heldout.ieee34.base_46bc.air-->103<!--/claim-->; IEEE 123: <!--claim:heldout.ieee123.base_46bc.air-->14<!--/claim-->; our I2/I1 baseline |
| Automatic reclosing | Built for temporary faults: it puts voltage back on the line, including on a wire that is lying on the ground | |
| A crew closing by hand | Needs to know the line is whole; nothing in the relay stops a close onto a broken phase | |

Gravity sets the deadline. From a 9 m pole the wire reaches the ground in about 1.35 s
(√(2h/g)); the relay's decision, the trip message and the breaker's own opening time all have to fit
inside it. MIDAIR is built around that one second: see the decision, open the breaker before the
landing, and then make sure nobody (no process, no crash, no power cut, no single person) puts the
voltage back until the line is proven whole.

## What MIDAIR does

- **Sees the break while the wire falls.** Far-end nodes report which phases still have voltage at
  the end of the line; a phase that is gone at the far end while the station still feeds it is a
  parted conductor, not a fault or a load step. A station-only method covers feeders without nodes.
- **Opens the breaker over two paths.** A GOOSE TRIP on the process bus and a hardwired opto line
  whose pulse spacing says "may stay closed" or "must open"; the breaker IED acts on whichever
  arrives first, and on silence.
- **Locks the feeder and keeps it locked.** `lockoutd` writes the lock to two CRC-checked copies
  and syncs them before it answers. It survives its own crash, a reboot and a power cut, and an
  unreadable lock file is treated as locked.
- **Closes only on proof.** Two different crew members, a relay that is not blind, a healthy
  breaker IED, and a line check that probes every phase through a resistor and sees it arrive at the
  far end.
- **Keeps a crash in one box.** Eight kinds of process with fixed priorities and cores; one door to
  the breaker (`/dev/breaker`, a resource manager attached under the security policy); the screen
  server, the recorder and the labeller can crash, stall or spin without touching the trip path.
- **Tries to fool itself.** The storm-maker searches for grid events that make the relay wrong
  and keeps every success as a regression test, published whether fixed or not.
- **Shows its work.** Every number in this repository and on the site is recomputed from a file in
  `evidence/` by `tools/check_claims.py`, on every change, in CI.

## Contents

- [Try it in your browser](#try-it-in-your-browser) · [The problem](#the-problem) · [What MIDAIR does](#what-midair-does)
- [Results](#results): held-out feeders, the blind zone, isolation, the lockout, the storm-maker
- [How it works](#how-it-works): the architecture, one break from the first sample to the refused close
- [What the storm-maker broke](#what-the-storm-maker-broke) · [AI in MIDAIR, and where it is not allowed](#ai-in-midair-and-where-it-is-not-allowed)
- [Why a real-time OS](#why-a-real-time-os) and [where the QNX code is](#where-the-qnx-code-is)
- [Run it](#run-it): two commands on your machine, then QEMU and the Pi 5
- [Hardware](#hardware) · [Repository](#repository) · [Documentation](#documentation)
- [Tools for engineers](#tools-for-engineers): fall-time margin, far-end node planner, record viewer, safety case, datasheet
- [The evidence method](#the-evidence-method) · [Roadmap](#roadmap) · [Troubleshooting](#troubleshooting) · [Status](#status) · [What MIDAIR does not claim](#what-midair-does-not-claim) · [Contributing](#contributing)

## Results

Every number below is filled in by `tools/check_claims.py --write` from a file under
`evidence/`, and `tools/check_claims.py` fails if any of them changes. `make evidence`
regenerates the files.

### Held-out feeders: dead before it lands

Two IEEE test feeders that were never used to tune anything (the settings were tuned on IEEE 13).
Each break is a simulated conductor falling from its pole; it counts as dead before ground when
the decision, 5 ms to the trip coil and 60 ms of breaker opening all fit inside the fall.

| | IEEE 34 | IEEE 123 |
|---|---|---|
| Breaks | <!--claim:heldout.ieee34.full.breaks-->240<!--/claim--> | <!--claim:heldout.ieee123.full.breaks-->241<!--/claim--> |
| **MIDAIR with far-end nodes:** dead before ground | <!--claim:heldout.ieee34.full.air-->192<!--/claim--> | <!--claim:heldout.ieee123.full.air-->120<!--/claim--> |
| of those, breaks with a far-end node beyond them | <!--claim:heldout.ieee34.full.air_covered-->192<!--/claim--> of <!--claim:heldout.ieee34.full.covered_breaks-->192<!--/claim--> | <!--claim:heldout.ieee123.full.air_covered-->120<!--/claim--> of <!--claim:heldout.ieee123.full.covered_breaks-->120<!--/claim--> |
| MIDAIR single-ended (station measurements only) | <!--claim:heldout.ieee34.single.air-->110<!--/claim--> | <!--claim:heldout.ieee123.single.air-->14<!--/claim--> |
| Baseline: our 51/51N overcurrent relay | <!--claim:heldout.ieee34.base_51.air-->0<!--/claim--> | <!--claim:heldout.ieee123.base_51.air-->0<!--/claim--> |
| Baseline: our I2/I1 broken-conductor element | <!--claim:heldout.ieee34.base_46bc.air-->103<!--/claim--> | <!--claim:heldout.ieee123.base_46bc.air-->14<!--/claim--> |
| Non-break events (load steps, motor starts, capacitors, fuses, cold load, DER trips) | <!--claim:heldout.ieee34.full.nonbreak-->279<!--/claim--> | <!--claim:heldout.ieee123.full.nonbreak-->281<!--/claim--> |
| MIDAIR false trips | <!--claim:heldout.ieee34.full.false_trips-->2<!--/claim--> | <!--claim:heldout.ieee123.full.false_trips-->0<!--/claim--> |
| MIDAIR decision time, median / max | <!--claim:heldout.ieee34.full.p50_ms-->24.8 ms<!--/claim--> / <!--claim:heldout.ieee34.full.max_ms-->37.3 ms<!--/claim--> | <!--claim:heldout.ieee123.full.p50_ms-->25.7 ms<!--/claim--> / <!--claim:heldout.ieee123.full.max_ms-->42.6 ms<!--/claim--> |

Across both feeders, <!--claim:heldout.both.full.covered_word-->every<!--/claim--> break with a
far-end node beyond it was dead before ground, with
<!--claim:heldout.both.full.false_trips-->2<!--/claim--> false trips in
<!--claim:heldout.both.nonbreak-->560<!--/claim--> non-break events.
Source: `evidence/heldout/RESULTS.md` (`python -m host.eval.report heldout`). The decision times
come from the detector library on recorded waves, not from a target.

**The blind zone is part of the result.** A break with no far-end node beyond it on that phase
is invisible to the far-end method, and the single-ended method alone did not save those wires:
of <!--claim:coverage.ieee34.blind_breaks-->48<!--/claim--> such breaks on IEEE 34 and
<!--claim:coverage.ieee123.blind_breaks-->121<!--/claim--> on IEEE 123,
<!--claim:coverage.ieee34.blind_air-->0<!--/claim--> and <!--claim:coverage.ieee123.blind_air-->0<!--/claim-->
were dead before ground. The coverage map (`evidence/coverage/`, and a screen in the HMI) shows
where nodes are needed.

<p align="center"><img src="docs/img/coverage.png" alt="Coverage maps of IEEE 34 and IEEE 123: covered spans in ink, blind spans dotted red, far-end nodes as circles" width="100%"></p>
<p align="center"><sub>Where MIDAIR can and cannot see. Solid: dead before ground in at least 90% of tested breaks. Dotted red: the blind zone, no far-end node on that phase. Circles: far-end nodes. From <code>evidence/coverage/</code>.</sub></p>

### Isolation: a crash in the worst second

The same fault, at a random moment in the 2 s before the wire parts, injected
<!--claim:faults.per_fault-->50<!--/claim--> times into MIDAIR as separate processes and into
our own monolith build of the same modules (all of them threads of one process). Count: wires
dead before ground.

<p align="center"><img src="docs/img/faults.png" alt="Trial squares for the screen-server crash, separate processes against the one-process build: one square per trial, filled when the wire was dead before ground" width="100%"></p>
<p align="center"><sub>One square per trial. Filled: the line was dead before the wire reached the ground. Hatched red: it landed live.</sub></p>

| Fault | isolated | monolith |
|---|---|---|
| No fault (control) | <!--claim:faults.none.isolated.dead-->50/50<!--/claim--> | <!--claim:faults.none.monolith.dead-->50/50<!--/claim--> |
| Null dereference in the HMI server | <!--claim:faults.hmi_crash.isolated.dead-->50/50<!--/claim--> | <!--claim:faults.hmi_crash.monolith.dead-->44/50<!--/claim--> |
| Record storage stalled for 5 s | <!--claim:faults.recorder_stall.isolated.dead-->50/50<!--/claim--> | <!--claim:faults.recorder_stall.monolith.dead-->50/50<!--/claim--> |
| Labeller stuck in an infinite loop | <!--claim:faults.labeller_spin.isolated.dead-->50/50<!--/claim--> | <!--claim:faults.labeller_spin.monolith.dead-->50/50<!--/claim--> |
| Relay process for the feeder killed | <!--claim:faults.feederd_kill.isolated.dead-->49/50<!--/claim--> | <!--claim:faults.feederd_kill.monolith.dead-->46/50<!--/claim--> |
| Sample receiver killed | <!--claim:faults.samplerd_kill.isolated.dead-->50/50<!--/claim--> | <!--claim:faults.samplerd_kill.monolith.dead-->42/50<!--/claim--> |
| Lockout process killed | <!--claim:faults.lockoutd_kill.isolated.dead-->50/50<!--/claim--> | <!--claim:faults.lockoutd_kill.monolith.dead-->45/50<!--/claim--> |
| GOOSE flood on the station bus | <!--claim:faults.goose_flood.isolated.dead-->50/50<!--/claim--> | <!--claim:faults.goose_flood.monolith.dead-->50/50<!--/claim--> |
| Far-end node unplugged (a coverage trial) | <!--claim:faults.farend_unplug.isolated.dead-->24/50<!--/claim--> | <!--claim:faults.farend_unplug.monolith.dead-->24/50<!--/claim--> |

Power pulled while a feeder was locked: the lock was still there after power came back in
<!--claim:faults.power_cut.isolated.lock_held-->50/50<!--/claim--> isolated and
<!--claim:faults.power_cut.monolith.lock_held-->50/50<!--/claim--> monolith trials. Every trial,
the paired view and the reasons are in `evidence/faults/RESULTS.md`. In no pair did the monolith
catch a break the isolated build missed. The isolated build's one miss is a known gap: the
feeder's relay process was killed 4 ms before the wire parted, came back after the break had begun
and did not decide on a phase that was already missing at the far end.

**Correction, 15 December 2026.** An earlier run of this table gave the one-process build 9/50 for
the HMI crash. The development host's crash reporter had held the crashed process for a second or
more before it could be restarted, which no relay would do, so that number overstated the benefit
of isolation. The campaign now skips core dumps, starts every trial from clean shared memory and
confirms that each fault took effect. The table is the full re-run.

This campaign ran on a
Linux development host under a stand-in supervisor: it compares process isolation with no
isolation and makes no timing claim. The same campaign on the QNX target under SLM is still to run
(see [Status](#status)).

### On QNX 8.0

The whole relay runs on QNX 8.0 in QEMU (x86_64), started and supervised by SLM, each process with
its own uid and security type, **with the security policy enforced**. One script
(`scripts/qemu-proof.sh`) produces everything in `evidence/target/qemu/`:

- **The falling wire.** Sampled values and far-end GOOSE reach the VM as raw Ethernet frames. The
  relay trips and the wire is dead <!--claim:target.qemu.demo.dead_s-->1.2 s<!--/claim--> before it would land; an ordinary
  fault on a second feeder trips; a load step on a third does not (`demo.txt`).
- **<!--claim:target.qemu.checks-->19/19<!--/claim--> target checks** (`target-test.txt`). A root shell is refused
  `/dev/breaker`. The labeller's type cannot reach `lockoutd`. `crewd` cannot speak as a relay
  process to send a trip, and `lockoutd` logs the attempt. Only `lockoutd` and `samplerd` can open
  `/dev/bpf`. `kill -9` on the relay processes raises BLIND until SLM restarts them, and
  `kill -9 lockoutd` comes back with the same lock.
- **A power cut.** The machine is hard-reset with F1 locked for a broken wire: F1 is
  <!--claim:target.qemu.power_cut-->still locked<!--/claim--> when it boots, and every feeder is in its recorded state
  (`power-cut.txt`).

The feeder is simulated and a virtual machine is not a place to measure time, so these are
functional results and not timing claims. The test image lets the root shell start probes under each
MIDAIR type (`qnx/image/secpol/target-test.policy`); the image built without `MIDAIR_TEST_POLICY`
does not. The Raspberry Pi 5 image has not been run.

### The lockout

<p align="center"><img src="docs/img/lockout.png" alt="The lockout: breaker F1 open and locked with a danger tag; lockoutd killed and restarted, the power pulled, a one-person close refused" width="100%"></p>

A walk through the lockout rules against the real processes (two-person close, line check, wrong
PINs, refusals by role, a killed relay process, a killed lockout process that comes back with the
same lock, both lock-file copies corrupt, fire season, a trip held while lockoutd was down and
resent):
<!--claim:lockout.checks-->29/29<!--/claim--> checks pass (`evidence/lockout/host_e2e.json`).
The full pipeline (SV in, trip out over GOOSE, breaker opens, COMTRADE record read back by an
independent reader, the labeller's advice, the HMI, a refused close afterwards):
<!--claim:pipeline.checks-->37/37<!--/claim--> (`evidence/pipeline/host_break.json`).

### The storm-maker

An AI whose job is to fool the relay. It proposes families of grid events (with an LLM and by
hand), searches their parameters for a wrong answer, and shrinks every success into a minimal
regression case that stays in the test suite. It runs on the dev feeder only and is never on
the trip path. Over <!--claim:storm.evaluations-->7,996<!--/claim--> evaluations it found
<!--claim:storm.cases_found-->14<!--/claim--> cases that fooled the relay. The detector was fixed
for <!--claim:storm.fixed-->7<!--/claim-->; <!--claim:storm.still_failing-->7<!--/claim--> still
fail and are published with the reason each one is hard (`evidence/storm/REPORT.md`).

<p align="center"><img src="docs/img/storm-loop.png" alt="The storm-maker loop: propose, validate, search, shrink and keep" width="100%"></p>
<p align="center"><img src="docs/img/storm-cases.png" alt="The storm-maker cases, each marked fixed or still fails" width="78%"></p>

### Also measured

- Lost samples, svpub to feederd through real sockets: <!--claim:lost.8f.lost-->0<!--/claim--> of
  <!--claim:lost.8f.sent-->1,920,000<!--/claim--> at 8 feeders over 60 s (host, functional:
  `evidence/lost/`).
- Detector soak on the dev feeder's settings: <!--claim:soak.feeder_hours-->192<!--/claim-->
  simulated feeder-hours of load steps, capacitor switching, motor starts, cold-load pickup, DER
  trips, fuse operations and the storm-maker's no-trip events
  (<!--claim:soak.clips_played-->20,430<!--/claim--> events played, none of them a break or a fault):
  <!--claim:soak.false_trips-->0<!--/claim--> false trips (by the break detector:
  <!--claim:soak.false_trips_break_detector-->0<!--/claim-->). Another
  <!--claim:soak.overload_trips-->1,001<!--/claim--> trips were the 51/51N overcurrent element on the
  <!--claim:soak.overload_clips-->5<!--/claim--> of <!--claim:soak.n_clips-->402<!--/claim--> clips whose
  steady load is above that element's pickup: the soak holds that load between events for tens of
  seconds, which is an overload, and timing out is what the element is set to do. They are listed
  apart in `evidence/soak/RESULTS.md`.
- The labeller's C inference matches an independent reference bit for bit on
  <!--claim:labeller.equivalence-->1,000 of 1,000<!--/claim--> vectors. It is advice for the
  crew only: it carries over partly to IEEE 34 and poorly to IEEE 123
  (`evidence/labeller/heldout.md`), so the crew ticket shows the relay's own cause first.
- Static check of the security policy and the SLM configuration:
  <!--claim:policy.checks-->21/21<!--/claim--> (`evidence/policy/static_check.json`).

## How it works

### Architecture

```text
 Station box (STM32H743)                     Far-end node(s) (RP2040 + W5500)
 samples Ia Ib Ic Va Vb Vc at 4 kHz           RMS per half cycle, Va Vb Vc present?
   │ IEC 61850-9-2LE sampled values             │ GOOSE VPRES: every 4 ms and on change
   └───────────────┬────────────────────────────┘
                   │ process bus (Ethernet switch)
 ┌─────────────────┴──────────────────── MIDAIR relay, QNX 8.0 (Pi 5 or QEMU) ─────────────────┐
 │  samplerd  (52, cores 1-3)  /dev/bpf → per-feeder ring in shared memory, ClockCycles stamp   │
 │      │ pulse per batch                                                                       │
 │  feederd ×N (50, cores 1-3)  phasors every sample; elements and break detector every 1 ms    │
 │      │ devctl on /dev/breaker/F1 (the only door)        edged (46): VPRES freshness ──┐      │
 │  lockoutd  (54, cores 1-3)  lock file ×2 + CRC + fsync → GOOSE TRIP + hardwired line │      │
 │      │                       close rules: 2 crew, line check, not blind, IED healthy ◄┘      │
 │  linecheck (40, core 0)     probe each phase through 100 ohm, ask the far end                 │
 │  recorder  (20, core 0)     COMTRADE record of every event                                    │
 │  crewd     (12, core 0)     control-room server, crew tickets, two-person close               │
 │  labeller  (8, core 0)      neural-network advice for the crew ticket; no path to the breaker │
 │  SLM restarts each one; the security policy decides who may open /dev/breaker               │
 └──────────────────────────────────────────────────────────────────────────────────────────────┘
          │ GOOSE TRIP (retransmitted)            │ hardwired line: an edge every 5 ms = may stay
          ▼                                       ▼ closed, every 20 ms = must open, none = Pi down
 Breaker IED in the station box: opens on the first of the two, and on silence in fire season
```

Numbers in brackets are SCHED_FIFO priorities ([docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) §1).
The detector itself, module by module with a worked example, is in
[docs/DETECTOR.md](docs/DETECTOR.md); the frames on the wire, byte by byte, in
[docs/PROTOCOL.md](docs/PROTOCOL.md).

### From the first sample to the refused close

<p align="center"><img src="docs/img/one-break.png" alt="One-line diagram: the station relay's processes, breaker 52 on feeder F1, the break at span 12, the far-end node and the control room; lockoutd is opening the breaker" width="88%"></p>

1. **The station box samples the feeder.** IEC 61850-9-2LE sampled values, 4,000 a second per
   feeder, arrive on the process bus. `samplerd` takes them off raw Ethernet (`/dev/bpf`), stamps
   them with `ClockCycles()`, writes each feeder's ring in shared memory and pulses its relay.
2. **The far end reports which phases are still live.** Small nodes at the end of the line publish
   voltage presence every 4 ms and on every change; `edged` keeps that picture fresh.
3. **`feederd` decides.** One process per feeder updates the phasors and, once a millisecond, runs
   the overcurrent elements and the break detector: a phase that goes missing at the far end while
   the station still feeds it is a parted conductor, not a fault or a load step.
4. **One door to the breaker.** The trip goes through `/dev/breaker/F1`, a resource manager owned by
   `lockoutd` and attached under the security policy. `lockoutd` writes and syncs the two-copy lock
   file, publishes GOOSE TRIP, drives the hardwired trip line, then replies.
5. **The breaker opens while the wire falls.** The breaker IED opens on whichever arrives first.
6. **Nobody closes it by accident.** A close needs two different crew members, a relay that is not
   blind, a healthy breaker IED, and a line check that proves every phase reaches the far end. The
   recorder writes COMTRADE, the labeller suggests the likely span for the crew, and the control
   room shows the fall clock and the ticket.

<p align="center"><img src="docs/img/gate.png" alt="The gate: callers feederd, crewd as crew, crewd as observer, linecheck and labeller; a trip from a crew connection is refused at /dev/breaker" width="100%"></p>
<p align="center"><sub>Only one process can move a breaker. The security policy decides who may open <code>/dev/breaker</code>; the caller's role, read from the kernel with <code>ConnectClientInfo</code>, decides what it may ask for.</sub></p>

| Control room: the fall clock | Control room: the lockout | Crew ticket on a phone |
|---|---|---|
| <img src="evidence/hmi/fall-clock.png" alt="Fall clock" width="100%"> | <img src="evidence/hmi/lockout.png" alt="Lockout screen" width="100%"> | <img src="evidence/hmi/ticket-phone.png" alt="Crew ticket" width="60%"> |

<sub>Captured from the host build by the pipeline run (`evidence/hmi/`).</sub>

The detection methods are prior art (far-end voltage loss with a current change, and the
standard overcurrent elements; see [docs/PRIOR_ART.md](docs/PRIOR_ART.md)). MIDAIR's own work is
the system around them: the crash-contained architecture, the lockout that survives a crash, a
reboot and a power cut, the storm-maker, and the evidence method.

## What the storm-maker broke

The first detector passed the development set. Then the storm-maker, a search built to make the
relay wrong, found <!--claim:storm.cases_found-->14<!--/claim--> events that fooled it. Four of
the lessons, all from `evidence/storm/REPORT.md`:

1. **A break hidden inside a motor start (R001, R002).** A large motor started, its inrush raised
   the current, and the detector's hold-off after that "no break" verdict muted the break that
   followed. Fix: a far-end node reporting a lost phase now opens an event at once, even in the
   hold-off (`qnx/detect/feeder.c`).
2. **A fuse that looked like a break (R005, R006).** A high-impedance fault cleared by a fuse also
   makes a phase vanish at the far end. The first rule vetoed a break on any recent current rise,
   which also vetoed real breaks. Fix: veto only when the missing phases rose more than the others,
   with one setting tuned on the development feeder (`qnx/detect/break_far.c`, `fault_rise_pu`).
3. **A bug in our own simulator (R003, R004).** During a cold-load pickup the simulator painted
   over the break. The relay was not wrong; the test was. Fix in `host/sim/`, and the case stays in
   the suite.
4. **What is still wrong (R007, R013, R014).** A single-phase load switching on with a break on the
   same phase looks, at the station, like the fuse case above. The rule cannot tell them apart and
   its setting leans toward not tripping. These cases still fail and are published with the reason;
   so are the four where the standard 51 element times out on an overload, which is the protection
   engineer's setting to change, not ours.

<!--claim:storm.fixed-->7<!--/claim--> fixed, <!--claim:storm.still_failing-->7<!--/claim-->
still failing, every one a regression test (`tests/`), and the held-out results above were run after
the fixes with the same hashed held-out set.

## AI in MIDAIR, and where it is not allowed

| Part | What it is | Where it runs | What it may touch |
|---|---|---|---|
| Storm-maker | A language model proposes families of grid events; a parameter search looks for a wrong answer; a shrinker cuts each success to a minimal case (`host/storm/`) | Development host, development feeder only, offline | Nothing on the relay: its output is test cases |
| Labeller | A small neural network, 40 features → 32 → 32 → 7 event classes plus the share of current lost, in fixed-order float32 C (`qnx/labeller/mlp.c`) | On the target at priority 8, core 0; also in your browser | Writes advice for the crew ticket. No channel to `lockoutd`: not linked with the breaker client, refused by the security policy |
| The detector | Signal processing and rules, no learned weights (`qnx/detect/`) | `feederd`, priority 50 | The only part that can ask for a trip |

The labeller's accuracy on held-out feeders is <!--claim:labeller.heldout.ieee34.accuracy-->65%<!--/claim-->
on IEEE 34 and <!--claim:labeller.heldout.ieee123.accuracy-->26%<!--/claim--> on IEEE 123
(`evidence/labeller/heldout.md`). That is why it is advice: a crew ticket shows the relay's own
cause first, and nothing learned sits between a falling wire and the breaker.

## Why a real-time OS

- **A deadline on every sample.** 4,000 samples per second per feeder, each processed before the
  next one is due, so the decision lands inside the fall and not after it.
- **Isolation in the worst second.** Each feeder's relay, the sample receiver, the lockout, the
  recorder, the HMI server and the labeller are separate processes with their own priorities and
  cores. One of them crashing, stalling or spinning must not take the trip path with it.
- **A lock nothing else on the box can override.** Only lockoutd can move a breaker: `/dev/breaker`
  is a resource manager attached under the security policy, every caller is checked by its
  credentials, and the lock is persisted in two CRC-checked copies before any close.

<p align="center"><img src="docs/img/priorities.png" alt="SCHED_FIFO priorities: lockoutd 54, samplerd 52, feederd 50, edged 46 on cores 1 to 3; linecheck 40, recorder 20, crewd 12, labeller 8 on core 0" width="80%"></p>

## Where the QNX code is

The full table, with line numbers, is [docs/WHERE_QNX.md](docs/WHERE_QNX.md). Both are written
by `tools/where_qnx.py` from the source.

<!--where-qnx-->
| QNX API | where (file:function) |
|---|---|
| Security and the breaker | `secpol_resmgr_attach` qnx/lockoutd/lockoutd_qnx.inc:qnx_serve()<br>`ChannelCreate` qnx/lockoutd/lockoutd_qnx.inc:qnx_serve()<br>`_NTO_CHF_DISCONNECT` qnx/lockoutd/lockoutd_qnx.inc:qnx_serve()<br>`io_close_ocb` qnx/lockoutd/lockoutd_qnx.inc:io_close_ocb()<br>`ConnectClientInfo` qnx/common/ipc.c:ipc_server_wait()<br>`iofunc_func_init` qnx/lockoutd/lockoutd_qnx.inc:qnx_serve()<br>`devctl` qnx/common/bkr.c:bkr_cmd()<br>`timer_create` qnx/lockoutd/lockoutd_qnx.inc:qnx_serve() |
| Messages between processes | `name_attach` qnx/common/ipc.c:ipc_server_open()<br>`name_open` qnx/common/ipc.c:ipc_connect()<br>`MsgReceive` qnx/common/ipc.c:ipc_server_wait()<br>`MsgReply` qnx/common/ipc.c:ipc_server_wait()<br>`MsgError` qnx/common/ipc.c:ipc_server_wait()<br>`MsgSendPulse` qnx/common/ipc.c:ipc_pulse() |
| Raw Ethernet (/dev/bpf) | `BIOCSETIF` qnx/common/ethio.c:ethio_open()<br>`BIOCSBLEN` qnx/samplerd/samplerd.c:rx_open()<br>`BIOCIMMEDIATE` qnx/samplerd/samplerd.c:rx_open()<br>`BIOCSETF` qnx/samplerd/samplerd.c:rx_open() |
| Real time | `pthread_setschedparam` qnx/common/rt.c:rt_setup()<br>`ThreadCtl` qnx/common/rt.c:rt_setup()<br>`mlockall` qnx/common/rt.c:rt_setup()<br>`ClockCycles` qnx/common/timeutil.h:mt_cycles()<br>`SYSPAGE_ENTRY` qnx/common/timeutil.h:mt_cycles_per_sec()<br>`clock_nanosleep` qnx/edged/edged.c:edged_main()<br>`shm_open` qnx/common/shm.c:midair_shm_map() |
| Logging | `slog2_register` qnx/common/mlog.c:mlog_init()<br>`slog2c` qnx/common/mlog.c:mlog() |
<!--/where-qnx-->

Processes, priorities and cores ([architecture §1](docs/ARCHITECTURE.md)): lockoutd 54, samplerd 52, feederd 50 (one per
feeder), edged 46, linecheck 40, recorder 20, crewd 12, labeller 8; protection on cores 1 to 3,
services on core 0. Supervision is SLM (`qnx/image/slm-*.xml`), the security policy is
`qnx/image/secpol/midair.policy`. Architecture: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

## Run it

### On your machine, no QNX needed

The host build of every process, in a network namespace, talking over real sockets:

```sh
make build
scripts/demo-host.sh
```

The demo closes three feeders the way a crew would (two people confirm, the line check probes
the far end), then plays a broken conductor on F1, a main-line fault on F2 and a load step on F3.
It prints each feeder's timeline from the breaker's own log. In the committed run, F1's wire is
dead <!--claim:demo.host.dead_before_ground-->1.234 s<!--/claim--> before it lands, F2 trips on
its fault, and F3 stays in service (`evidence/demo/host.json`).

To watch it in the control room, run `scripts/demo-host.sh --stay`: the relay keeps running after the
timeline, with F1's wire still broken, and its control room opens at `http://127.0.0.1:8080/` on your
machine until Ctrl-C. On F1's Lockout screen, ask to close it as two crew members (the demo crew and
their test PINs are in `host/eval/target_conf.py`, and the demo prints them): the line check refuses.

```sh
make build test            # every process and tool, ctest and pytest
make evidence              # regenerate every number (several hours; scripts/make-evidence.sh --quick skips the longest)
python3 tools/check_claims.py
```

Needs CMake 3.20+, a C11 compiler, Python 3.10+ with `requirements.txt`, and `unshare` for the
network-namespace runs.

### On QNX 8.0 (QEMU x86_64 and Raspberry Pi 5)

You need QNX SDP 8.0 (installed with the QNX Software Center; we used qcc 12.2.0), QEMU with KVM, and
Node 22 for the control-room screen. No `sudo`: QEMU and its network live in a private namespace.

```sh
source <sdp>/qnxsdp-env.sh
(cd hmi && npm ci && npm run build)                       # the control room the image carries
cmake -S . -B build && cmake --build build -j             # svpub, which plays the feeder at the VM
mkdir -p build-image/qemu && ssh-keygen -q -t ed25519 -N '' -f build-image/qemu/id_ed25519
MIDAIR_TEST_POLICY=1 scripts/build-qemu-image.sh --ip=10.77.0.2 --root=yes \
    --ssh-ident=$PWD/build-image/qemu/id_ed25519.pub
scripts/run-qemu-ns.sh                                    # boot QNX, close the feeders, drop the wire
scripts/run-qemu-ns.sh scripts/qemu-proof.sh              # the demo, the refusals, kill -9, a power cut
```

Expected output of the demo (`evidence/target/qemu/demo.txt`): `F1 break ... Feeder locked.`,
`F2 fault ... Feeder tripped.`, `F3 quiet ... no trip (correct).` Details and the other way to boot
(`scripts/run-qemu.sh`, with `sudo`) are in [docs/QUICKSTART.md](docs/QUICKSTART.md).

Pi 5 (not run yet): `scripts/build-qnx.sh aarch64`, then `scripts/build-rpi5-image.sh --bsp-build <bsp>/images/<rpi5>.build` (or `scripts/deploy.sh <pi>` onto the Quick Start Target
   Image), then `scripts/target-test.sh <pi>`. It runs the security-policy refusals, kills
   feederd and lockoutd under SLM and checks the lock, writing its output to `evidence/target/`.

## Hardware

The table-top rig is a scaled feeder at low voltage. **Its only energy source is a fused,
current-limited 24 V DC bench supply; nothing in it connects to mains.**

<p align="center"><img src="hardware/img/rig-block.svg" alt="Block diagram of the rig: 24 V supply, DRV8313 driver and LC filters, the station box with its main and probe contacts and sensing, the three-phase line with a breakable span over a ground plate, the far-end node, the process-bus switch, the Pi 5 relay and the hardwired trip line" width="100%"></p>

| Board | Part | Job |
|---|---|---|
| Relay | Raspberry Pi 5 running the QNX 8.0 image | Every MIDAIR process; GPIO17 drives the hardwired trip line |
| Station box | STM32 NUCLEO-H743ZI2 | Drives the three-phase line (DRV8313 SPWM + LC filter, 50 Hz), samples it at 4 kHz, publishes sampled values, opens its main contact on TRIP or on the hardwired line |
| Far-end node | W5500-EVB-Pico (RP2040) | Measures phase voltages at the end of the line and publishes voltage presence |
| The span | Wooden poles with printed crossarms and insulators, and a latch over a ground plate | A conductor that really parts and falls; a shunt on the plate return is the ground truth |
| Process bus | 5-port gigabit switch | All boards |

| Signal | Station box pin | Notes |
|---|---|---|
| SPWM to the driver | PE9 / PE11 / PE13 (TIM1 CH1-3) | 20 kHz, filtered to a 50 Hz sine |
| Main contact ("the breaker") | PD14 | high = closed |
| Probe contact (line check) | PD15 | through 100 ohm per phase |
| Hardwired line from the Pi | PF14 (EXTI) | opto-coupled; edge spacing carries the command |
| Break wire | PF15 (EXTI) | thin loop through the span clamp: the moment the wire parts |
| Phase currents / plate current | PA3, PC0, PB1 / PA6 | INA240A2 on 50 mOhm shunts |

Full tables: [hardware/WIRING.md](hardware/WIRING.md). Parts: [hardware/BOM.md](hardware/BOM.md).
Build it step by step: [hardware/ASSEMBLY.md](hardware/ASSEMBLY.md). Printed parts (OpenSCAD):
[hardware/cad/](hardware/cad/). What to probe and what you should see:
[hardware/TEST_POINTS.md](hardware/TEST_POINTS.md). Staged power-up and first drop:
[docs/BRINGUP.md](docs/BRINGUP.md). Safety: [hardware/SAFETY.md](hardware/SAFETY.md).
Firmware: `firmware/`, built with `scripts/build-fw.sh` (pinned, checksummed toolchain; built in CI).
The workspace's [bench](https://midair.prashantthakur.dev/app/#bench) runs this rig as a
simulation until photos of the built rig are in `hardware/photos/`.

## Repository

```text
qnx/                      the relay, C11, one directory per process
  common/                 codecs (9-2LE SV, GOOSE, BER), shared-memory ring, IPC, real-time setup, logging
  detect/                 the detection library: phasors, far-end and station-only break methods,
                          overcurrent, ground-arc detector, features, replay (built for QNX, host and WebAssembly)
  samplerd/               raw Ethernet capture (/dev/bpf), APPID routing, per-feeder rings
  feederd/                one relay per feeder: runs detect/ on its ring, asks lockoutd to trip
  edged/                  far-end voltage presence: freshness, lost and late counters
  lockoutd/               /dev/breaker resource manager, the lock file, GOOSE TRIP, the hardwired line
  linecheck/              the pre-close probe of every phase
  recorder/               COMTRADE event records
  crewd/                  control-room server, crew tickets, two-person close
  labeller/               the advice network and the span ranking for the crew ticket
  monolith/               the same modules as threads of one process: the isolation baseline
  image/                  QNX image build files, SLM configuration, the security policy
  tools/                  bkrctl and other shell tools for talking to the relay
host/                     Python and C on the development host
  sim/                    IEEE 13/34/123 feeders (OpenDSS), scenarios, 4 kHz waveform synthesis
  svpub/                  the simulated process bus: sampled values, VPRES, probe answers
  eval/                   held-out evaluation, coverage, fault campaign, soak, reports
  storm/                  the storm-maker: propose, search, shrink, keep
  ml/                     the labeller's training and its numpy reference
  baselines/              our 51/51N and I2/I1 relays
  hmi/, tools/            host stand-ins and frame capture tools
firmware/                 station box (STM32H743) and far-end node (RP2040 + W5500), shared codecs
hmi/                      the control-room screens and the crew ticket
hardware/                 BOM, wiring, assembly, test points, CAD, safety
tests/                    C unit tests (ctest), Python tests (pytest), fuzzers, storm regressions
evidence/                 every result file the documents quote, regenerated by `make evidence`
tools/                    claims registry and check, claims export, QNX API table writer
data/                     dev and held-out scenario sets with SHA-256 manifests
site/                     the website and workspace (Vite, TypeScript), the WebAssembly build
docs/                     architecture, detector, protocol, requirements, hazards, quickstart, more
third_party/              vendored permissive code, each with its licence
```

## Documentation

| Document | What it covers |
|---|---|
| [docs/QUICKSTART.md](docs/QUICKSTART.md) | clone to every result, with the output you should see |
| [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) | processes, the path of one sample, the lock, failure of each part |
| [docs/DETECTOR.md](docs/DETECTOR.md) | the detection library module by module, settings, a worked example |
| [docs/PROTOCOL.md](docs/PROTOCOL.md) | wire formats: sampled values, GOOSE TRIP, PROBE, BKR, VPRES, byte by byte |
| [docs/REQUIREMENTS.md](docs/REQUIREMENTS.md) | every requirement and the test that proves it |
| [docs/HAZARDS.md](docs/HAZARDS.md) | hazards and how each is controlled |
| [docs/CLAIMS.md](docs/CLAIMS.md) | every claim, its script and its evidence file |
| [docs/PRIOR_ART.md](docs/PRIOR_ART.md) | what is published already, and what is ours |
| [docs/WHERE_QNX.md](docs/WHERE_QNX.md) | every QNX call with file and line |
| [docs/TROUBLESHOOTING.md](docs/TROUBLESHOOTING.md) | symptom, cause, check and fix, by area; every refusal code |
| [docs/BRINGUP.md](docs/BRINGUP.md) | staged power-up of the rig, with pass criteria |
| [docs/DEMO_RUNBOOK.md](docs/DEMO_RUNBOOK.md) | checklists, demo order, failure modes and recovery |
| [hardware/ASSEMBLY.md](hardware/ASSEMBLY.md) | building the rig, step by step, with a check after each step |
| [docs/PROGRESS.md](docs/PROGRESS.md) | each build step, done or blocked and why |

## The evidence method

1. A script writes a file under `evidence/`.
2. `tools/claims_registry.py` has one function per claim key that reads that file and returns the
   exact text a document must show.
3. Documents mark each number as `<!--claim:KEY-->VALUE<!--/claim-->`; `tools/check_claims.py`
   fails when any value differs from its evidence, and CI runs it on every change.
4. The held-out feeders are hashed (`evidence/HELDOUT.sha256`) and guarded: the tuning code, the
   labeller's training and the storm-maker cannot open them.

The project site and the figures in this README are built from the same registry
(`tools/export_claims.py`), so they cannot show a number the evidence does not.

## The project site

Live at **https://midair.prashantthakur.dev**, with every tool together in the workspace at
**https://midair.prashantthakur.dev/app/**. `site/` is the project's website: twelve pages that tell the same story with plays you can try
(drop the wire, crash a process, try to get a locked breaker closed, knock on `/dev/breaker`),
plus the engineering pages below. Press <kbd>/</kbd> on any page to search every page, term,
requirement, hazard, storm case and number.

```sh
cd site && npm ci
npm run dev                # http://localhost:5173
npm run build              # writes the claims, type-checks, builds dist/
npm run readme-images      # recaptures docs/img/ from a running preview
```

## Tools for engineers

The site's "For engineers" pages turn the evidence into things a protection engineer can use on
their own line. All of them run in the browser from the same exported data; nothing is sent anywhere.

**Fall-time margin.** Conductor height (m or ft), relay decision time, trip message time and breaker
opening cycles at 50 or 60 Hz give the margin before the wire lands, the lowest height that setup
beats, and a sweep across heights. The relay time starts at MIDAIR's held-out median; a link
carries your numbers.

<p align="center"><img src="docs/img/tool-margin.png" alt="Fall-time margin calculator: height, relay, network and breaker inputs on the left; the margin, a time bar against the landing, the breakdown and a sweep across heights on the right" width="100%"></p>

**Far-end node planner.** Place or remove far-end nodes on the IEEE 34 and IEEE 123 drawings and see
which spans become covered, or let it suggest the node that covers the most line still blind. It
warns past the relay's limit of nodes per feeder (read from `qnx/common/feconf.h`), and for the
placement that was tested it checks its own rule against the measured coverage map.

<p align="center"><img src="docs/img/tool-planner.png" alt="Far-end node planner on IEEE 34: covered spans in ink, blind spans dotted red, nodes as circles, with the share of line covered" width="100%"></p>

**Event record viewer.** The station's own currents, voltages and far-end presence around a
conductor break and a motor start on the development feeder, with the moment the replayed detector
first saw the event and decided. Read any sample with the pointer, or download the samples as CSV.

**The relay's own code, in your browser.** Under the viewer, the detection library (`qnx/detect/*.c`,
the files the relay process is built from) runs as WebAssembly on every 4 kHz sample of the record.
Pick MIDAIR, MIDAIR station-only or either baseline, and a far-end link that works, arrives 50 ms
late or is lost at the break; each answer is checked on the page against the host build's run of
the same input. `site/wasm/build.sh` builds it; `node site/scripts/check-wasm.mjs` runs every case
against the host replay (`evidence/wasm/parity.json`).

<p align="center"><img src="docs/img/tool-wasm.png" alt="The relay's own detector run in the browser on a recorded break: relay and far-end link choices on the left; the decision at +18.45 ms, a timeline to the landing at +1,314 ms, the samples read and a check that the host build reached the same decision on the same sample" width="100%"></p>

<p align="center"><img src="docs/img/tool-records.png" alt="Record viewer: phase currents, phase voltages and far-end presence lanes around a break on phase A, with the break and the trip decision marked" width="100%"></p>

**Safety case, datasheet, FAQ.** The hazard log and the requirements matrix with the test behind
each line, filterable and linkable (`docs/HAZARDS.md`, `docs/REQUIREMENTS.md`); a printable one-page
datasheet whose capacity figures are read from the C headers; plain answers to the questions a
utility asks first (certification, the blind zone, lost communications, crashes, closing after a
lockout), with a glossary; and on the Evidence page, every published figure with its key and the
evidence folder it is recomputed from.

## Roadmap

Done, on the development host:

- [x] Codecs for 9-2LE sampled values and GOOSE, fuzzed with sanitizers, decoded by an independent implementation
- [x] Simulator for IEEE 13/34/123 with breaks, faults, load steps, motor starts, capacitors, fuses, cold load and DER trips
- [x] Detection library, baselines, held-out evaluation and coverage maps
- [x] Every relay process, the lock file, `/dev/breaker` with its security policy, SLM files, the HMI
- [x] Fault campaign (isolated against monolith), soak, lost-sample test, the storm-maker
- [x] Station box and far-end node firmware, built in CI
- [x] The website and workspace, with the detector and the labeller in WebAssembly, checked against the host

- [x] The relay on QNX 8.0 in QEMU: falling wire, security refusals, SLM restarts, lock kept through a hard reset

Waiting on hardware or target time (each with its exact next command in `docs/PROGRESS.md`):

- [ ] The same on a Raspberry Pi 5
- [ ] Lost samples and the real-time soak on the target
- [ ] The fault campaign on the target under SLM
- [ ] Flash and bench-test both boards; build the table-top line; physical drops
- [ ] Replay real vegetation high-impedance fault recordings in the held-out set

Next:

- [ ] Tell the far-end method and the fuse case apart (the storm-maker's still-failing R007, R013, R014)
- [ ] A station-only fallback for stale far-end nodes, measured on a feeder where the link fails, before it ships on
- [ ] More than one far-end node per phase per feeder in the planner and the evaluation

## Troubleshooting

| Problem | Fix |
|---|---|
| `scripts/demo-host.sh` fails at `unshare` | It needs user namespaces; see [docs/TROUBLESHOOTING.md](docs/TROUBLESHOOTING.md) for the sysctl and the fallback |
| `tools/check_claims.py` reports a drift | A script changed an evidence file; rerun `python3 tools/check_claims.py --write` only if the new evidence is right, and commit both |
| `qcc: command not found` | Source the SDP: `source <sdp>/qnxsdp-env.sh` |
| A close is refused | Every refusal names its rule; the table of `MIDAIR_REFUSE_*` codes is in [docs/TROUBLESHOOTING.md](docs/TROUBLESHOOTING.md) |
| Station box yellow LED | TRIP dataset lost, hardwired line static, or the relay never heard: [docs/BRINGUP.md](docs/BRINGUP.md) |
| The in-browser run says it differs from the host | Rebuild with `site/wasm/build.sh` and run `node site/scripts/check-wasm.mjs`; it should never differ |

More, area by area: [docs/TROUBLESHOOTING.md](docs/TROUBLESHOOTING.md).

## Status

Built and tested on the development host: every process, the firmware images, the HMI, the
simulator, the storm-maker, the evaluations above and the project site. Run on QNX 8.0 in QEMU: the
whole relay with its security policy enforced, the falling wire, the refusals, the SLM restarts and
a hard reset with a feeder locked. Still to do: the Pi 5, the fault campaign under SLM, the
real-time soak, and the physical drops. `docs/PROGRESS.md` lists each item
and what it needs.

## What MIDAIR does not claim

- It is not a certified protection relay and is not for live networks.
- Detecting a broken conductor, testing a line before closing and blocking a reclose are
  published prior art ([docs/PRIOR_ART.md](docs/PRIOR_ART.md)). MIDAIR's own work is the system
  around them: the crash-contained architecture, the lockout that survives a crash, a reboot and a
  power cut, the storm-maker, and the evidence method.
- The held-out results are simulated feeders. The physical rig is a scale model at low voltage.
- Host results (fault campaign, soak, lost samples) are functional tests, not timing claims.

## Contributing

Issues and pull requests are welcome, especially:

- **Protection engineers:** cases where the detector should trip and does not, or should not and
  does. A scenario file that reproduces it is the most useful form; the storm-maker will keep it.
- **Feeder data:** recorded events (breaks, high-impedance faults, motor starts) that can be
  converted with `host/sim/` and added to a new held-out set.
- **QNX targets:** results of `scripts/target-test.sh` on hardware we do not have.

Rules that keep the numbers honest: never tune on `data/heldout/`; every number in a document comes
from a file in `evidence/` through `tools/claims_registry.py`; `make build test` and
`python3 tools/check_claims.py` pass before a pull request; C is C11 with `-Wall -Wextra -Werror`.

## Licence

Apache-2.0 ([LICENSE](LICENSE)). Code under `third_party/` keeps its own licence
([third_party/README.md](third_party/README.md)).
