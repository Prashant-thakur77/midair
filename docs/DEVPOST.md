# MIDAIR (Devpost text)

Paste with `python3 tools/check_claims.py --plain docs/DEVPOST.md` (prints the text with the
claim markers removed). Every number is checked against `evidence/` by `tools/check_claims.py`.
Paragraphs are on one line each so they paste cleanly.

## Tagline

A snapped power line is dead before it lands, and stays dead until the line proves it's whole. Built on QNX 8.0.

## Category

Robotics & Medical: MIDAIR is a safety system that acts in the physical world within a hard deadline, opening a breaker before a falling wire can hurt someone.

Bonus: Best Use of QNX-specific Technologies: `/dev/breaker` as a resource manager under the security policy, message passing with disconnect pulses, SLM supervision, and raw Ethernet through `/dev/bpf`. All of it runs on QNX 8.0 in QEMU with the security policy enforced (`evidence/target/qemu/`).

<!-- story starts here -->

## Inspiration

**A power line that snaps does not go dead. It falls with the full voltage still on it.**

From the top of a 9 m pole, the wire takes about \\( \sqrt{2h/g} \approx 1.35 \\) seconds to reach the ground. When it lands, it often draws too little current for ordinary overcurrent protection to notice, so it lies live on a road or in dry grass, waiting for someone to touch it.

This keeps happening. In March 2026, [two cousins in Jaisalmer, India](https://www.newsgram.com/india/2026/03/19/two-cousins-electrocuted-in-jaisalmer-as-high-tension-wire-snaps-during-rain) rode a motorcycle into an 11 kV line that had snapped in the rain. They didn't see it in the dark. In June, [three workers riding home in Karauli](https://www.easternmirrornagaland.com/three-electrocuted-as-live-11kv-wire-falls-on-road-in-rajasthan-families-stage-protest) died the same way.

There is a second danger. Switching a broken line back on starts fires. After the 2023 Lahaina fire, the county's investigation found that [the re-energization of broken power lines caused the sparks](https://mauinow.com/2024/10/02/lahaina-wildfire-ruled-accidental-caused-by-downed-power-line-that-ignited-dry-vegetation/).

So we set two goals:

1. The wire must be dead **before it lands**.
2. It must **stay dead** until a test proves the line is whole, even if the relay itself crashes, reboots or loses power in that second.

![The line is whole, a conductor parts, the relay trips, the breaker opens and the wire lands dead](https://raw.githubusercontent.com/Prashant-thakur77/midair/main/docs/img/fall.gif)

_The project site replaying our recorded demo run. Simulated feeder._

## Try it now

- **[Watch the film](https://youtu.be/XzZ5iz7QBSk)** (3 minutes).
- **[Drop the wire](https://midair.prashantthakur.dev)** on the home page.
- **[Open the workspace](https://midair.prashantthakur.dev/app/)**: every tool in one place, nothing to install.
- **[Open the control room](https://midair.prashantthakur.dev/control-room/)**: the relay's own screens, replaying a session recorded from the running processes.
- **[Read the code and evidence](https://github.com/Prashant-thakur77/midair)**.

## What it does

MIDAIR is a protection relay for a distribution feeder, the kind of line that runs down a street.

**What has been run:** the whole relay runs on QNX 8.0 in QEMU, where it passes the falling-wire demo, <!--claim:target.qemu.checks-->19/19<!--/claim--> security and crash checks, and a hard reset. The larger campaigns below (held-out breaks, 50-trial crash tests, soak) ran on the development-host build of the same C code. All feeders are simulated. The Raspberry Pi 5 and the table-top rig have not been run.

### 1. It sees the break while the wire is still falling

Small nodes at the far end of the line report which phases still have voltage. If a phase disappears there while the station is still feeding it, the conductor has parted. MIDAIR opens the breaker straight away.

We tested it on two IEEE test feeders that were never used for tuning:

- **IEEE 34:** <!--claim:heldout.ieee34.full.air_covered-->192<!--/claim--> of <!--claim:heldout.ieee34.full.covered_breaks-->192<!--/claim--> breaks with a far-end node beyond them were dead before ground.
- **IEEE 123:** <!--claim:heldout.ieee123.full.air_covered-->120<!--/claim--> of <!--claim:heldout.ieee123.full.covered_breaks-->120<!--/claim-->.
- **Our own overcurrent baseline:** <!--claim:heldout.ieee34.base_51.air-->0<!--/claim--> on IEEE 34 and <!--claim:heldout.ieee123.base_51.air-->0<!--/claim--> on IEEE 123.
- **False trips:** <!--claim:heldout.both.full.false_trips-->2<!--/claim--> in <!--claim:heldout.both.nonbreak-->560<!--/claim--> events that were not breaks (load steps, motor starts, capacitors, fuses, cold load, generator trips).
- **Median decision time:** <!--claim:heldout.ieee34.full.p50_ms-->24.8 ms<!--/claim--> on IEEE 34 and <!--claim:heldout.ieee123.full.p50_ms-->25.7 ms<!--/claim--> on IEEE 123, from the detector library on simulated waves, not measured on a target.

![Held-out results on IEEE 34 and IEEE 123, MIDAIR against our own baselines](https://raw.githubusercontent.com/Prashant-thakur77/midair/main/docs/img/heldout.png)

### 2. It shows you where it is blind

A break with no far-end node beyond it was not caught in time: <!--claim:coverage.ieee34.blind_breaks-->48<!--/claim--> such breaks on IEEE 34 and <!--claim:coverage.ieee123.blind_breaks-->121<!--/claim--> on IEEE 123. We publish that as a map, so an engineer can see where a node is needed.

![Coverage maps: covered spans in ink, blind spans in dotted red, far-end nodes as circles](https://raw.githubusercontent.com/Prashant-thakur77/midair/main/docs/img/coverage.png)

### 3. It locks the line and keeps it locked

After a break, the breaker cannot be closed until **all** of these are true:

- two different crew members confirm
- the relay is not blind and the breaker is healthy
- a line check probes every phase and sees it arrive at the far end

One process owns the lock and writes it to two checksummed copies. We killed every process at once while the line was locked, to stand in for a power cut. The lock was still there after restart in <!--claim:faults.power_cut.isolated.lock_held-->50/50<!--/claim--> trials. A walk through the lockout rules against the real processes passes <!--claim:lockout.checks-->29/29<!--/claim--> checks.

![The lockout: breaker open and locked with a danger tag, and each attempt to close it refused](https://raw.githubusercontent.com/Prashant-thakur77/midair/main/docs/img/lockout.png)

![The control room Lockout screen, listing what must be true before the feeder can close](https://raw.githubusercontent.com/Prashant-thakur77/midair/main/evidence/hmi/lockout.png)

### 4. It keeps protecting when part of it crashes

We crashed the screen server at a random moment in the 2 seconds before the wire parted:

- **MIDAIR, separate processes:** the wire was dead before ground in <!--claim:faults.hmi_crash.isolated.dead-->50/50<!--/claim--> trials.
- **The same code built as one process:** <!--claim:faults.hmi_crash.monolith.dead-->9/50<!--/claim-->.

![One square per trial: filled when the wire was dead before ground, hatched red when it landed live](https://raw.githubusercontent.com/Prashant-thakur77/midair/main/docs/img/faults.png)

_One square per trial. Hatched red means the wire landed live._

It is not perfect. Killing the feeder's own relay process, or the sample receiver, still cost one trial each (<!--claim:faults.feederd_kill.isolated.dead-->49/50<!--/claim--> and <!--claim:faults.samplerd_kill.isolated.dead-->49/50<!--/claim-->). Those misses are published too.

### 5. An AI tries to fool it

The **storm-maker** hunts for grid events that make the relay wrong. A language model proposes families of events, a search tunes them until the relay fails, and each success is cut down to a small permanent test.

Over <!--claim:storm.evaluations-->7,996<!--/claim--> evaluations it found <!--claim:storm.cases_found-->14<!--/claim--> cases. We fixed <!--claim:storm.fixed-->7<!--/claim-->. The other <!--claim:storm.still_failing-->7<!--/claim--> still fail, and each is published with the reason.

![The storm-maker loop: propose, validate, search, shrink and keep](https://raw.githubusercontent.com/Prashant-thakur77/midair/main/docs/img/storm-loop.png)

![The storm-maker cases, each marked fixed or still failing](https://raw.githubusercontent.com/Prashant-thakur77/midair/main/docs/img/storm-cases.png)

### 6. It tells the crew what happened

The control room shows a fall clock for every break. The crew gets a phone ticket that says DO NOT RE-ENERGISE, names the phase and suggests which spans to check first.

![The control room fall clock, from the wire parting to the landing on a dead line](https://raw.githubusercontent.com/Prashant-thakur77/midair/main/evidence/hmi/fall-clock.png)

_Captured from the host build during a separate test run, so its times differ slightly from the demo's._

## How we built it

### One break, start to finish

![One-line diagram: the relay processes, the breaker, the break and the far-end node](https://raw.githubusercontent.com/Prashant-thakur77/midair/main/docs/img/one-break.png)

1. `samplerd` takes IEC 61850-9-2LE sampled values off raw Ethernet, 4,000 a second per feeder, and writes them to a shared-memory ring.
2. `edged` tracks which phases the far-end nodes can still see.
3. `feederd`, one process per feeder, runs the detector and asks for a trip.
4. `lockoutd` saves the lock, sends a GOOSE trip and drives a separate hardwired trip line. The breaker acts on whichever arrives first.
5. `linecheck`, `recorder`, `crewd` and `labeller` handle the close test, the COMTRADE record, the control room and the advice for the crew.

### Running on QNX 8.0

We boot our own QNX 8.0 image in QEMU. SLM starts each process with its own user and security type, and the security policy is enforced. The feeder is played at it as raw sampled-value and GOOSE frames.

- **The wire falls:** the relay trips, and the line is dead <!--claim:target.qemu.demo.dead_s-->1.2 s<!--/claim--> before it would land. An ordinary fault on the next feeder trips too, and a load step does not.
- **Root is refused:** a root shell that tries to open `/dev/breaker` gets "Operation not permitted". So does the AI labeller. The crew's screen server cannot pose as a relay process to send a trip.
- **Crashes are contained:** after `kill -9` on the relay processes, `lockoutd` marks the feeder blind until SLM restarts them. After `kill -9` on `lockoutd` itself, it comes back with the same lock.
- **The power goes:** we hard-reset the machine with a feeder locked. It comes back <!--claim:target.qemu.power_cut-->still locked<!--/claim-->.

That is <!--claim:target.qemu.checks-->19/19<!--/claim--> scripted checks plus the reset, with [the full output in the repository](https://github.com/Prashant-thakur77/midair/tree/main/evidence/target/qemu). They show that it works, not how fast: we make no timing claim from a virtual machine.

### Why it is designed around QNX

**Each job is its own process**, with a fixed SCHED_FIFO priority. Protection runs on cores 1 to 3. Screens, recording and AI stay on core 0.

![SCHED_FIFO priorities, from lockoutd at 54 down to the labeller at 8](https://raw.githubusercontent.com/Prashant-thakur77/midair/main/docs/img/priorities.png)

**There is one door to the breaker.** `/dev/breaker` is a resource manager that only `lockoutd` owns. The security policy decides who may open it, and the caller's credentials decide what it may ask for. A crew screen can ask to close; it can never trip or force anything.

![A trip request from a crew connection is refused at /dev/breaker](https://raw.githubusercontent.com/Prashant-thakur77/midair/main/docs/img/gate.png)

The QNX calls the code is written around:

- **`secpol_resmgr_attach()`** attaches `/dev/breaker` under the security policy.
- **`ConnectClientInfo()`** checks who is really calling.
- **`_NTO_CHF_DISCONNECT`** tells `lockoutd` at once when a relay process dies.
- **`MsgSendPulse()`** wakes a relay when new samples arrive.
- **`/dev/bpf`** gives raw Ethernet with a filter, so only the right frames get through.
- **`ThreadCtl()`, `mlockall()` and `ClockCycles()`** pin cores, lock memory and stamp time.
- **SLM** starts, supervises and restarts every process.

Each call is listed with its file and line in [WHERE_QNX.md](https://github.com/Prashant-thakur77/midair/blob/main/docs/WHERE_QNX.md). They sit behind one build switch, with stand-ins that let the same processes run and be tested on a development machine.

### AI, kept away from the breaker

- The **storm-maker** runs offline and only produces tests.
- The **labeller** is a small neural network that suggests a cause for the crew ticket. It has no path to the breaker, because its accuracy on feeders it never saw is only <!--claim:labeller.heldout.ieee34.accuracy-->65%<!--/claim--> and <!--claim:labeller.heldout.ieee123.accuracy-->26%<!--/claim-->.
- The **detector** that decides to trip is signal processing and rules, with nothing learned in it.

### The relay's own code, in your browser

The detector's C files are also compiled to WebAssembly. Pick a recorded event, run it, and the page checks the answer against the host build. <!--claim:wasm.runs_matched-->24 of 24<!--/claim--> cases match.

![The relay detector running in the browser on a recorded break, matching the host build](https://raw.githubusercontent.com/Prashant-thakur77/midair/main/docs/img/tool-wasm.png)

### The table-top rig

The rig is designed at 24 V only: an STM32H743 station box that samples the line, RP2040 far-end nodes, a Raspberry Pi 5 relay and a real conductor that drops. The firmware builds in CI. You can run the rig as a simulation in [the bench](https://midair.prashantthakur.dev/app/#bench).

![Simulated drawing of the bench: supply, station box, span, far-end node, switch and Pi 5](https://raw.githubusercontent.com/Prashant-thakur77/midair/main/docs/img/bench.png)

_A simulated drawing, not a photo. The rig is not assembled yet._

## Challenges we ran into

- **A break hidden inside a motor start.** The motor's inrush made the detector hold off, and that muted the break that followed. Now a far-end node reporting a lost phase is always looked at.
- **A fuse that looks like a broken wire.** Both make a phase vanish at the far end. The relay now checks whether that phase's current rose first.
- **A lock that never unlocked.** A process killed in the middle of a write left shared memory marked busy forever. The fault tests found it, and it now heals itself.
- **A lost trip.** A trip decided while `lockoutd` was restarting disappeared. The relay now holds it and resends until it is accepted.
- **The first QNX boot found bugs our host tests could not.** Our check on the breaker command's class refused every command. Shared memory made by one process could not be opened by the next, because each has its own user. Multicast frames never arrived, because the network card dropped groups nobody had joined. And QNX 8.0 refused to pin protection to cores 1 to 3 until we declared them as a cluster at start-up. All of these are fixed.
- **Our own test was wrong.** The storm-maker found a "miss" that turned out to be a bug in our simulator.

## Accomplishments that we're proud of

- **Every number is checked.** Each figure here is recomputed from an evidence file by a script, and CI fails if one drifts. Misses sit in the same tables as wins.
- **A long quiet run.** Over <!--claim:soak.feeder_hours-->192<!--/claim--> simulated feeder-hours of normal switching, the break detector made <!--claim:soak.false_trips_break_detector-->0<!--/claim--> false trips.
- **Tools an engineer can use today.** Work out whether [your breaker beats the fall](https://midair.prashantthakur.dev/app/#margin), or [where your line needs far-end nodes](https://midair.prashantthakur.dev/app/#planner).

![The MIDAIR workspace, with every tool in one place](https://raw.githubusercontent.com/Prashant-thakur77/midair/main/docs/img/workspace.png)

![The far-end node planner on the IEEE 34 feeder](https://raw.githubusercontent.com/Prashant-thakur77/midair/main/docs/img/tool-planner.png)

## What we learned

- **Isolation only counts if you break things on purpose**, and compare against the same code without it.
- **A detector is only as good as its worst event.** So let something look for that event.
- **Showing the blind zone makes the rest believable.**

## What's next for MIDAIR

1. Run the image on a Raspberry Pi 5, repeat the 50-trial crash campaign there, and measure timing on real hardware.
2. Assemble the rig and drop a real wire at 24 V.
3. Handle the cases the storm-maker still wins.
4. Trial it on recorded field data with a utility, then work towards IEC 60255 and IEC 61508.

_MIDAIR is a prototype. It is not a certified relay and must not be used on a live network._
