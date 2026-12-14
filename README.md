# MIDAIR

**A snapped power line is dead before it lands, and stays dead until the line proves it's whole.**

When a conductor breaks on a 9 m pole, its free end takes about 1.37 s to reach the ground
(free fall, √(2h/g)). MIDAIR is a distribution-feeder protection relay for QNX 8.0 that uses
that second. It sees the break in the first cycles, opens the breaker while the wire is still
falling, and refuses every reclose until a line check proves every phase reaches the far end
of the feeder again. That refusal holds through a process crash, a reboot and a power cut.

![The fall clock: break, decision, breaker open, and the landing the relay beat](evidence/hmi/fall-clock.png)

*The control-room fall clock during a simulated break, captured from the host build by the pipeline run (host times are functional, not a timing claim).*

**Low voltage only.** The demonstration rig runs from a current-limited 24 V DC supply. MIDAIR
is not certified and is not for use on a real network.

## See it

With no QNX installation (the host build of every process, in a network namespace):

```
make build
scripts/demo-host.sh
```

The demo closes three feeders the way a crew would (two people confirm, the line check probes
the far end), then plays a broken conductor on F1, a main-line fault on F2 and a load step on F3.
It prints each feeder's timeline from the breaker's own log. In the committed run, F1's wire is
dead <!--claim:demo.host.dead_before_ground-->1.234 s<!--/claim--> before it lands, F2 trips on
its fault, and F3 stays in service (`evidence/demo/host.json`).

On QNX 8.0 in QEMU (needs the QNX SDP 8.0; see [Build and run](#build-and-run)):

```
scripts/run-qemu.sh
```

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

### Isolation: a crash in the worst second

The same fault, at a random moment in the 2 s before the wire parts, injected
<!--claim:faults.per_fault-->50<!--/claim--> times into MIDAIR as separate processes and into
our own monolith build of the same modules (all of them threads of one process). Count: wires
dead before ground.

| Fault | isolated | monolith |
|---|---|---|
| No fault (control) | <!--claim:faults.none.isolated.dead-->50/50<!--/claim--> | <!--claim:faults.none.monolith.dead-->50/50<!--/claim--> |
| Null dereference in the HMI server | <!--claim:faults.hmi_crash.isolated.dead-->50/50<!--/claim--> | <!--claim:faults.hmi_crash.monolith.dead-->9/50<!--/claim--> |
| Record storage stalled for 5 s | <!--claim:faults.recorder_stall.isolated.dead-->50/50<!--/claim--> | <!--claim:faults.recorder_stall.monolith.dead-->50/50<!--/claim--> |
| Labeller stuck in an infinite loop | <!--claim:faults.labeller_spin.isolated.dead-->50/50<!--/claim--> | <!--claim:faults.labeller_spin.monolith.dead-->50/50<!--/claim--> |
| Relay process for the feeder killed | <!--claim:faults.feederd_kill.isolated.dead-->49/50<!--/claim--> | <!--claim:faults.feederd_kill.monolith.dead-->46/50<!--/claim--> |
| Sample receiver killed | <!--claim:faults.samplerd_kill.isolated.dead-->49/50<!--/claim--> | <!--claim:faults.samplerd_kill.monolith.dead-->42/50<!--/claim--> |
| Lockout process killed | <!--claim:faults.lockoutd_kill.isolated.dead-->50/50<!--/claim--> | <!--claim:faults.lockoutd_kill.monolith.dead-->46/50<!--/claim--> |
| GOOSE flood on the station bus | <!--claim:faults.goose_flood.isolated.dead-->50/50<!--/claim--> | <!--claim:faults.goose_flood.monolith.dead-->50/50<!--/claim--> |
| Far-end node unplugged (a coverage trial) | <!--claim:faults.farend_unplug.isolated.dead-->24/50<!--/claim--> | <!--claim:faults.farend_unplug.monolith.dead-->24/50<!--/claim--> |

Power pulled while a feeder was locked: the lock was still there after power came back in
<!--claim:faults.power_cut.isolated.lock_held-->50/50<!--/claim--> isolated and
<!--claim:faults.power_cut.monolith.lock_held-->50/50<!--/claim--> monolith trials. Every trial,
the paired view and the reasons are in `evidence/faults/RESULTS.md`. In no pair did the monolith
catch a break the isolated build missed. The isolated build's two misses are a known gap: the
feeder's relay process was killed 4 ms before the wire parted in one trial, and the sample receiver
51 ms before in the other; each came back after the break had begun and did not decide on a phase
that was already missing at the far end. This campaign ran on a
Linux development host under a stand-in supervisor: it compares process isolation with no
isolation and makes no timing claim. The same campaign on the QNX target under SLM is still to run
(see [Status](#status)).

### The lockout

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

## Why a real-time OS

- **A deadline on every sample.** 4,000 samples per second per feeder, each processed before the
  next one is due, so the decision lands inside the fall and not after it.
- **Isolation in the worst second.** Each feeder's relay, the sample receiver, the lockout, the
  recorder, the HMI server and the labeller are separate processes with their own priorities and
  cores. One of them crashing, stalling or spinning must not take the trip path with it.
- **A lock nothing else on the box can override.** Only lockoutd can move a breaker: `/dev/breaker`
  is a resource manager attached under the security policy, every caller is checked by its
  credentials, and the lock is persisted in two CRC-checked copies before any close.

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

Processes, priorities and cores (PLAN 6.1): lockoutd 54, samplerd 52, feederd 50 (one per
feeder), edged 46, linecheck 40, recorder 20, crewd 12, labeller 8; protection on cores 1 to 3,
services on core 0. Supervision is SLM (`qnx/image/slm-*.xml`), the security policy is
`qnx/image/secpol/midair.policy`. Architecture: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

## Build and run

### Host (Linux, no QNX needed)

```
make build test            # every process and tool, ctest and pytest
scripts/demo-host.sh       # the demo above
make evidence              # regenerate every number (several hours; scripts/make-evidence.sh --quick skips the longest)
python3 tools/check_claims.py
```

Needs CMake 3.20+, a C11 compiler, Python 3.10+ with `requirements.txt`, and `unshare` for the
network-namespace runs.

### QNX 8.0 (QEMU x86_64 and Raspberry Pi 5)

1. Install QNX SDP 8.0 with the QNX Software Center and `source <sdp>/qnxsdp-env.sh`.
2. `scripts/build-qnx.sh x86_64` (QEMU) or `scripts/build-qnx.sh aarch64` (Pi 5). The qcc version
   line is written to `build-qnx-<arch>/qcc-version.txt`.
3. QEMU: `scripts/build-qemu-image.sh`, then `scripts/run-qemu.sh`. It boots the image, waits for
   the relay, closes the demo feeders, plays the falling wire at the VM from the host and prints
   the timeline. The control room is at `http://<VM IP>:8080/`.
4. Pi 5: `scripts/build-rpi5-image.sh` (or `scripts/deploy.sh <pi>` onto the Quick Start Target
   Image), then `scripts/target-test.sh <pi>`. It runs the security-policy refusals, kills
   feederd and lockoutd under SLM and checks the lock, writing its output to `evidence/target/`.

## Hardware

The table-top rig is a scaled feeder: a station box (STM32H743) that drives the line and samples
it at 4 kHz, far-end nodes (RP2040 with W5500) that report voltage presence, and a conductor that
really drops. Parts: [hardware/BOM.md](hardware/BOM.md); wiring:
[hardware/WIRING.md](hardware/WIRING.md); safety: [hardware/SAFETY.md](hardware/SAFETY.md).
Firmware: `firmware/`, built with `scripts/build-fw.sh`.

## Status

Built and tested on the development host: every process, the firmware images, the HMI, the
simulator, the storm-maker, the evaluations above. Waiting on the QNX SDP and hardware: running
the image on QEMU and the Pi 5, the on-target security refusals, the fault campaign under SLM,
the real-time soak, and the physical drops. `docs/PROGRESS.md` lists each item and what it needs.

## What MIDAIR does not claim

- It is not a certified protection relay and is not for live networks.
- Detecting a broken conductor, testing a line before closing and blocking a reclose are
  published prior art ([docs/PRIOR_ART.md](docs/PRIOR_ART.md)). MIDAIR's own work is the system
  around them: the crash-contained architecture, the lockout that survives a crash, a reboot and a
  power cut, the storm-maker, and the evidence method.
- The held-out results are simulated feeders. The physical rig is a scale model at low voltage.

Claims, sources and the scripts behind them: [docs/CLAIMS.md](docs/CLAIMS.md). Hazards:
[docs/HAZARDS.md](docs/HAZARDS.md). Requirements and their tests:
[docs/REQUIREMENTS.md](docs/REQUIREMENTS.md). Wire formats: [docs/PROTOCOL.md](docs/PROTOCOL.md).

## Licence

Apache-2.0 ([LICENSE](LICENSE)). Code under `third_party/` keeps its own licence
([third_party/README.md](third_party/README.md)).
