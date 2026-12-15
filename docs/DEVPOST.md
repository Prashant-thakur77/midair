# MIDAIR (Devpost text)

Paste with `python3 tools/check_claims.py --plain docs/DEVPOST.md` (prints the text with the
claim markers removed). Every number is checked against `evidence/` by `tools/check_claims.py`.

## Tagline

A snapped power line is dead before it lands, and stays dead until the line proves it's whole. Designed for QNX 8.0.

## Category

Robotics & Medical: MIDAIR is a safety system that acts in the physical world within a hard deadline,
opening a breaker before a falling wire can hurt someone.
Bonus: Best Use of QNX-specific Technologies: `/dev/breaker` as a resource manager under the security
policy, message passing with disconnect pulses, SLM supervision, and raw Ethernet through `/dev/bpf`.
The code for each is in the repository; it has not been run on a QNX target yet.

## Inspiration

A conductor that breaks at the top of a 9 m pole takes about 1.35 seconds to reach the ground.
If the feeder is still energised when it lands, the wire lies live on a road or in dry grass,
often drawing too little current for ordinary overcurrent protection to see it. People ride
and walk into those wires; on Indian roads this year that killed two cousins on a motorcycle in
Jaisalmer and three people in Karauli. And switching a broken line back on starts fires.

We wanted the wire to be dead before it lands, and to stay dead until a test proves the line is
whole, even if the relay itself crashes, reboots or loses power in that second.

## What it does

Every result below comes from the development-host build of the relay's C code, running against
simulated feeders. The QNX 8.0 image and the table-top rig are written and designed but have not
been run on a target yet; see "What's next".

- Sees a broken conductor in the first cycles and opens the breaker while the wire is still
  falling. On two IEEE test feeders that were never used for tuning, <!--claim:heldout.both.full.covered_word-->every<!--/claim--> simulated break with a
  far-end node beyond it was dead before it reached the ground:
  <!--claim:heldout.ieee34.full.air_covered-->192<!--/claim--> of
  <!--claim:heldout.ieee34.full.covered_breaks-->192<!--/claim--> on IEEE 34 and
  <!--claim:heldout.ieee123.full.air_covered-->120<!--/claim--> of
  <!--claim:heldout.ieee123.full.covered_breaks-->120<!--/claim--> on IEEE 123, with
  <!--claim:heldout.both.full.false_trips-->2<!--/claim--> false trips in
  <!--claim:heldout.both.nonbreak-->560<!--/claim--> non-break events. Our own overcurrent
  baseline made <!--claim:heldout.ieee34.base_51.air-->0<!--/claim--> of them dead in time.
- Publishes its blind zone: a break with no far-end node beyond it was not caught in time
  (<!--claim:coverage.ieee34.blind_breaks-->48<!--/claim--> such breaks on IEEE 34,
  <!--claim:coverage.ieee123.blind_breaks-->121<!--/claim--> on IEEE 123). The coverage map shows
  where a node is needed.
- Refuses every reclose until two crew confirm and a line check proves every phase reaches the far
  end. The lock is owned by one process and persisted with CRCs: with every process
  killed at once while locked, to stand in for a power cut, the lock was still there after restart in <!--claim:faults.power_cut.isolated.lock_held-->50/50<!--/claim--> trials.
- Keeps protecting when a part of it fails. With a null dereference in the HMI server during the
  2 s before the break, the wire was dead before ground in
  <!--claim:faults.hmi_crash.isolated.dead-->50/50<!--/claim--> trials with MIDAIR's isolated
  processes and in <!--claim:faults.hmi_crash.monolith.dead-->9/50<!--/claim--> with our own
  monolith build of the same code.
- Lets an AI attack it: the storm-maker hunts for grid events that fool the relay and turns every
  success into a permanent test. <!--claim:storm.cases_found-->14<!--/claim--> found,
  <!--claim:storm.fixed-->7<!--/claim--> fixed, <!--claim:storm.still_failing-->7<!--/claim--> still
  failing and published with reasons.

## How we built it

MIDAIR is designed as eight kinds of QNX process with fixed SCHED_FIFO priorities and cores. samplerd reads IEC 61850-9-2LE
sampled values off raw Ethernet through `/dev/bpf` into shared-memory rings and wakes the
per-feeder relays with pulses. The QNX calls sit behind one build switch, with stand-ins that let the
same processes run and be tested on a development machine. Each feederd runs the detector on every sample and sends a trip to
lockoutd, the only process that can move a breaker: `/dev/breaker` is a resource manager attached
with `secpol_resmgr_attach()`, callers are checked with `ConnectClientInfo()`, and a channel
created with `_NTO_CHF_DISCONNECT` tells lockoutd at once when a relay dies. lockoutd sends GOOSE
trips to the station box, keeps the lock in two CRC-checked copies, and drives a hardwired trip
line. edged and linecheck talk to the far-end nodes; the recorder writes COMTRADE; crewd serves
the control-room HMI and the crew's phone ticket; the labeller is advice only. SLM supervises
everything and a typed security policy decides who may talk to whom. The table-top rig is designed, not yet
assembled, and its firmware builds: an STM32H743 station box that samples the line at 4 kHz, RP2040 far-end nodes, and
a real conductor that drops, all at 24 V.

## Evidence of QNX use

Every QNX API with its file and function: `docs/WHERE_QNX.md` (generated from the source).

## Challenges

- A relay process killed mid-write left a shared-memory sequence lock odd forever, so a table
  read as torn after a simulated power cut. The fault campaign found it; the lock now heals itself.
- A trip decided while lockoutd was restarting was lost. feederd now holds it and resends until
  lockoutd accepts.
- The labeller trained on one feeder does not carry over well to a much larger one. We publish
  that and keep the relay's own cause first on the crew ticket.

## Accomplishments

Held-out results, the isolation A/B, the lockout walk, the storm-maker's before/after, all
recomputed from `evidence/` by one command.

A project site built from the same registry, so it cannot show a number the evidence does not, with
working tools a protection engineer can point at their own line: a fall-time margin calculator, a
far-end node planner on the IEEE test feeders, an event record viewer with CSV export, the relay's own detector compiled to WebAssembly so anyone can run it on a recorded break in their browser and see it match the host build, the safety
case with every requirement's test, and a printable datasheet. Live at https://midair.prashantthakur.dev.

The relay's own control room, replaying a session recorded from the running processes, at
https://midair.prashantthakur.dev/control-room/.

## What we learned

Isolation only counts if you break things on purpose and compare against the same code without
it. And a detector is only as good as its worst grid event, so we let an AI look for that event.

## What's next

First, boot the image on QEMU and a Raspberry Pi 5, repeat the crash and lockout tests there under SLM and
the security policy, and measure timing on the target. Then assemble the rig and drop a real wire at 24 V. After that: a utility pilot with recorded field data, more far-end nodes where the coverage map is blind, and
the route to IEC 60255 and IEC 61508.
