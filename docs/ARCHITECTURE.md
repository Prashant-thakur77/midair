# MIDAIR architecture

MIDAIR is a feeder relay that opens the breaker while a broken overhead
conductor is still falling, so the wire is dead before it lands. It runs on
QNX 8.0 (Raspberry Pi 5, or QEMU x86_64 for reviewers), reads IEC 61850-9-2LE
sampled values and GOOSE from the process bus, and moves breakers only through
one small process that keeps the lock on disk.

The design rule: **the process that decides is never the process that can be
talked into closing, and nothing that draws a screen, writes a file or runs a
model shares an address space with protection.**

## 1. Processes

Each box is its own QNX process with its own security type, started and
restarted by SLM (`qnx/image/slm-rpi5.xml`, written by `qnx/image/gen_slm.py`).

```
  process bus (raw Ethernet, one L2 segment)
     │ SV 4 kHz per feeder, GOOSE BKR / VPRES in            GOOSE TRIP / PROBE out
     ▼                                                                ▲
┌──────────┐ ring_F<n>, vpres, bkr  ┌───────────┐ devctl TRIP  ┌────────────┐  hardwired
│ samplerd │──────────────────────► │ feederd×N │─────────────►│  lockoutd  │──► trip line
│ prio 52  │  pulse: new samples    │ prio 50   │ /dev/breaker │  prio 54   │    (GPIO)
└──────────┘                        └───────────┘              │ lock file  │
     │ vpres                 ▲ farend     │ status_F<n>         └────────────┘
     ▼                       │            ▼                        ▲  ▲   ▲
┌──────────┐ farend   ┌──────┴───┐  ┌──────────┐  ┌──────────┐     │  │   │ devctl LINECHECK/PROBE
│  edged   │─────────►│  (shm)   │  │ recorder │  │ labeller │     │  │ ┌─┴─────────┐
│ prio 46  │          └──────────┘  │ prio 20  │  │ prio 8   │     │  │ │ linecheck │
└──────────┘                        └──────────┘  └────┬─────┘     │  │ │ prio 40   │
                                    COMTRADE +         │ labels    │  │ └───────────┘
                                    event.json         ▼           │  │
                                                  ┌──────────┐ devctl CLOSE_REQUEST
                                                  │  crewd   │─────┘  │ (crew role)
                                                  │ prio 12  │        │
                                                  └──────────┘  STATUS (observer)
                                                   HMI + WebSocket
```

| process | SCHED_FIFO | cores | owns / does | if it dies |
|---|---|---|---|---|
| `lockoutd` | 54 | 1-3 | `/dev/breaker/F1..F8` (`secpol_resmgr_attach`), the lock file, GOOSE TRIP and PROBE, the hardwired trip outputs, the close rules | SLM restarts it; at boot every trip output is asserted before the lock file is read, and a feeder with no valid record is LOCKED. The breaker IED keeps its last TRIP dataset until the time allowed to live runs out; in fire season it then opens. A trip decided meanwhile waits in `feederd` and is resent |
| `samplerd` | 52 | 1-3 | `/dev/bpf` receive with a kernel filter; SV decode; one ring per feeder; the VPRES and BKR tables | every feeder goes blind until SLM restarts it (in the monolith build the whole relay dies and restarts with it) |
| `feederd` (one per feeder) | 50 | 1-3 | phasors, 50/51 overcurrent, the break detector (`qnx/detect/`), trip requests | only that feeder goes blind; lockoutd sees the connection drop (`_NTO_CHF_DISCONNECT`), marks it BLIND, refuses closes, and in fire season trips it |
| `edged` | 46 | 1-3 | far-end set-up and VPRES freshness per feeder | after 50 ms of silence (`EDGED_STALE_NS`) feederd marks every node stale, so the far-end method cannot trip until edged is back |
| `linecheck` | 40 | 0 | the pre-close test, only when lockoutd asks | no close is possible (fail safe) |
| `recorder` | 20 (writer thread 19) | 0 | 8 s history per feeder; COMTRADE and event.json for every trip and event | no new records; protection unaffected |
| `crewd` | 12 | 0 | the HMI and its WebSocket; crew close requests | screen dark; protection unaffected |
| `labeller` | 8 | 0 | on-device model: event label and likely span for the crew ticket | no labels; protection unaffected. It has no connection to lockoutd and its security type may not open `/dev/breaker` |

Priorities are in `qnx/common/rt.h` and set per thread by `rt_setup()`
(`pthread_setschedparam`, `mlockall`, `ThreadCtl` run mask). Code rules for the
real-time processes: C11, `-Wall -Wextra -Werror`, no heap after start-up, no
blocking I/O on threads at priority 40 or above.

## 2. The path of one sample

1. The station box (or `svpub` on the bench) sends a 9-2LE frame for feeder n.
2. `samplerd` receives it from `/dev/bpf`, decodes it, stamps it with
   `ClockCycles()`, writes it to `ring_F<n>` and pulses `feederd` for feeder n.
3. `feederd` reads the new samples, updates the phasors (one-cycle DFT) and,
   once per millisecond, the protection functions with the newest far-end
   picture from the VPRES table.
4. When the break detector or an overcurrent element decides to trip,
   `feederd` sends `BKR_CMD_TRIP` over `/dev/breaker/F<n>`.
5. `lockoutd` writes and syncs the lock file, publishes GOOSE TRIP (repeated at
   2, 4, 8 ... ms), drives the hardwired trip line, then replies.
6. The breaker IED opens on the GOOSE TRIP or the hardwired line, whichever
   arrives first, and reports 52a in its BKR dataset.

The detector itself is prior art (far-end voltage loss with a current change,
and the standard overcurrent elements; see `docs/PRIOR_ART.md`). It sits behind
one interface (`md_feeder_sample()` in `qnx/detect/feeder.h`) so a method can be
swapped without touching anything else.

## 3. The lock

A broken wire must not be re-energised by an automatic reclose, a crash, a
reboot or a power cut. `lockoutd` keeps one record per feeder: state (CLOSED,
TRIPPED, LOCKED, CLOSE_PENDING_TEST), cause, phases, time.

- **On disk:** two alternating copies, each with a generation counter and a
  CRC32, written and synced before anything moves (`qnx/lockoutd/lockfile.c`).
  A power cut mid-write leaves the other copy. No valid copy means every feeder
  is LOCKED ("unknown is locked"). If a write fails, a change toward closing is
  refused and undone; any other change (a trip) goes ahead and both copies are
  wiped, so an older copy that says CLOSED can never come back at boot.
- **Closing:** two different crew members within 60 s (PIN hashes from
  `crewd`), the feeder's relay not blind, the breaker IED healthy, and then a
  passing line check (`linecheck` energises the line through a limiting
  resistor for at most 250 ms and checks every far-end phase came back).
  Every refusal has its own code (`docs/PROTOCOL.md`).
- **Start-up order:** `lockoutd` starts before the network (`io-sock`) and
  asserts every trip output before it reads the lock file, so there is no moment
  at boot when a feeder could close.

Proven on the host by the end-to-end walk `python -m host.eval.lockrun`
(`evidence/lockout/host_e2e.json`), including kill -9 of each side, both lock
copies corrupted, and lockoutd down at the moment of a fault.

## 4. Isolation and what it buys

The same modules can be built as one process (`-DMIDAIR_MONOLITH=ON`,
`qnx/monolith/monolith.c`: every module as a thread, same priorities, same
settings, same supervision). The fault campaign (`host/eval/faults.py`,
`evidence/faults/RESULTS.md`) injects the same faults into both builds at the
same moments on the same scenarios and reports, per fault, whether the wire was
dead before it reached the ground, how long protection was blind, and what
still worked. The cases where isolation makes no difference are published too.

## 5. Security

`qnx/image/secpol/midair.policy` gives every process its own type
(`midair_lockout_t`, `midair_sampler_t`, `midair_feeder_t`, `midair_edge_t`,
`midair_linecheck_t`, `midair_recorder_t`, `midair_crew_t`, `midair_ml_t`).
Only `midair_lockout_t` may attach `/dev/breaker`; only the sampler and lockout
types may open `/dev/bpf`; the labeller's type may not open `/dev/breaker` at
all. `lockoutd` also checks the caller's credentials against the role it claims
(`ConnectClientInfo`), and a `feederd` may only trip its own feeder. The static
policy check is in `evidence/policy/static_check.json`.

## 6. Host side (not on the relay)

- `host/sim/`: the feeder simulator (IEEE 13, 34, 123 test feeders) that renders
  scenarios to 4 kHz waveforms and far-end messages; `host/svpub/` plays them as
  real 9-2LE frames and stands in for the breaker IED.
- `host/storm/`: the storm-maker, which searches scenario families for cases
  that fool the detector, only on the development feeder; what it finds
  becomes a regression (`host/storm/regressions/`).
- `host/eval/`: every number in the README comes from a script here, written to
  `evidence/`, and `tools/check_claims.py` checks the README against it.
- AI stays off the trip path: the storm-maker runs on the host, and the
  on-device labeller only writes advice for the crew ticket.
