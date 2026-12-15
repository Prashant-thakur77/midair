# MIDAIR video: script and shot list

This is the plan written before the rig existed. The film as built is in `storyboard.md` (no rig footage: the
built 3D scene plus the real HMI from the host build). The rig shots below are for a later cut, once the rig is
built.

Length: 2:50 at most. One idea carries the film: **the whole film lives inside one fall.** The wire
breaks in the first shot, the fall clock freezes at 0.00 s, every section happens inside that frozen
second, and the clock runs again only at the end, when the wire lands dead.

Rules for the cut: every number on screen is a claim below and is checked by
`tools/check_claims.py` (this file is one of its inputs); no other operating system is named or
compared; no third-party logos; music composed or licensed for the film; the headline is the
falling wire, not "a relay on QNX".

Narration lines are written to be read at about 150 words a minute.

## 0:00 to 0:12 Cold open: the break

| Shot | Picture | Sound |
|---|---|---|
| 1 | Table-top rig, slow motion (240 fps): the span parts at the pole top and starts to fall. | Wire snap, then silence. |
| 2 | Freeze. The HMI's fall clock appears over the frozen frame: `0.000 s / 1.35 s`. | One low pulse. |

Narration: "When a power line snaps, the free end takes about a second and a third to reach the
ground. This film happens inside that second."

## 0:12 to 0:35 Why it matters

| Shot | Picture | Sound |
|---|---|---|
| 3 | Still frame of the fall. Text: a wire on dry ground can draw too little current for ordinary protection to see. | Pulse under. |
| 4 | Night road, street-level, a wire across it (staged on the rig at scale, no real scene). | Low drone. |
| 5 | Text: switching a broken line back on starts fires. | |

Narration: "Ordinary protection often doesn't see a wire lying on dry ground. People ride into it.
And switching a broken line back on starts fires. So the wire has to be dead before it lands, and
stay dead until someone proves the line is whole."

## 0:35 to 1:05 What the relay sees (still frozen)

| Shot | Picture | Sound |
|---|---|---|
| 6 | HMI Network screen: feeder single-line, far-end nodes as dots per phase. One phase's dots go dark beyond the break. | Soft clicks as dots go out. |
| 7 | HMI Phasors and waveforms: the broken phase's current drops. | |
| 8 | HMI Events screen: the decision path as a sentence. | |
| 9 | Fall clock: decision mark, trip, breaker open, far before the landing mark. | Three ticks. |

Narration: "MIDAIR watches every sample from the substation, four thousand a second per feeder,
and listens to nodes at the far end of the line. When a phase stops arriving at the far end, it
decides, sends the trip, and the breaker opens while the wire is still in the air."

On screen: "Held-out feeders, never used for tuning: every break with a far-end node beyond it,
dead before ground: <!--claim:heldout.ieee34.full.air_covered-->192<!--/claim--> of
<!--claim:heldout.ieee34.full.covered_breaks-->192<!--/claim--> (IEEE 34),
<!--claim:heldout.ieee123.full.air_covered-->120<!--/claim--> of
<!--claim:heldout.ieee123.full.covered_breaks-->120<!--/claim--> (IEEE 123)."

## 1:05 to 1:35 Inside the box: QNX processes (still frozen)

| Shot | Picture | Sound |
|---|---|---|
| 10 | Animated process diagram: samplerd, one feederd per feeder, lockoutd, edged, linecheck, recorder, crewd, labeller; priorities as heights, cores as lanes. | Music enters. |
| 11 | Terminal on the Pi 5: `kill -9` on the HMI server. The diagram: crewd goes red, the trip path stays lit. | Key clack. |
| 12 | Split screen: the same crash in our own monolith build. Counter of wires dead before ground. | |

Narration: "On QNX, each part is its own process with its own priority and core, supervised and
restarted. Crash the screen server in the worst second and the trip still goes out. In our own
build with everything in one process, it doesn't."

On screen: "HMI server crash, 2 s before the break: dead before ground
<!--claim:faults.hmi_crash.isolated.dead-->50/50<!--/claim--> isolated,
<!--claim:faults.hmi_crash.monolith.dead-->44/50<!--/claim--> monolith."

## 1:35 to 2:00 The storm-maker (still frozen)

| Shot | Picture | Sound |
|---|---|---|
| 13 | Storm-maker run: event families streaming in, waveforms flicker; one turns red (fooled). | Glitchy texture. |
| 14 | The red case shrinks to a minimal scenario and lands in the regression suite. | |
| 15 | Two counters: fixed, still failing (published). | |

Narration: "We let an AI attack it. The storm-maker invents grid events to fool the relay. Every
time it wins, the case is shrunk and kept as a test forever. It never touches the trip path."

On screen: "<!--claim:storm.cases_found-->14<!--/claim--> found,
<!--claim:storm.fixed-->7<!--/claim--> fixed, <!--claim:storm.still_failing-->7<!--/claim--> still
failing and published."

## 2:00 to 2:30 The close that is refused (still frozen)

| Shot | Picture | Sound |
|---|---|---|
| 16 | HMI Lockout screen: two crew confirm; line check runs; refused, naming the broken phase. | Low buzzer. |
| 17 | Hand pulls the Pi's power. Power back. Lockout screen: still LOCKED, same cause. | Click, silence, boot chime. |
| 18 | Crew ticket on a phone. | |

Narration: "Nobody can switch it back on until two people confirm and a test proves every phase
reaches the far end. Pull the power: the lock is still there."

On screen: "Power pulled while locked: lock held in
<!--claim:faults.power_cut.isolated.lock_held-->50/50<!--/claim--> trials."

## 2:30 to 2:50 The fall ends

| Shot | Picture | Sound |
|---|---|---|
| 19 | Back to the frozen fall. The clock runs: the wire finishes its fall and lands. The rig's voltage readout shows 0 V. | Music resolves; a dull thud. |
| 20 | Title: MIDAIR. Line: "A snapped power line is dead before it lands, and stays dead until the line proves it's whole. On QNX 8.0." Repo address. | |

Narration: "By the time it lands, it's dead. MIDAIR."

## Capture list

- Rig, slow motion: 10 drops, two angles, LED panel; the voltage readout in frame.
- HMI screens from the running system (`python -m host.eval.pipeline --screens DIR` captures them
  from the host build; on the Pi, a browser at `http://<pi>:8080/`).
- Pi 5 terminal: `pidin`, `kill -9`, power pull, the lockout screen afterwards
  (`scripts/target-test.sh` output in `evidence/target/`).
- Storm-maker: a short run recorded from the terminal and `evidence/storm/REPORT.md`.
