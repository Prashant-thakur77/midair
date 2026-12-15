# Claims

What MIDAIR claims, what it does not, and where every published number comes from.

## How a number gets into a document

1. A script writes a file under `evidence/` (the table below names the script).
2. `tools/claims_registry.py` has one function per claim key that reads that file and returns
   the exact text a document must show (counts with thousands separators; percentages cut,
   never rounded up, to one decimal).
3. Documents mark each number as `<!--claim:KEY-->VALUE<!--/claim-->`.
   `python3 tools/check_claims.py --write` fills every VALUE from the registry, and
   `python3 tools/check_claims.py` fails when any VALUE differs from its evidence, when a key has
   no function, or when one key shows two values in two documents. A test runs it on every
   change.
4. `scripts/make-evidence.sh` (or `make evidence`) reruns every script.

Held-out data (IEEE 34, IEEE 123) is never read by the tuning code, the labeller's training or
the storm-maker: each installs the held-out guard (`host/sim/guard.py`) before it starts, and from
then on that process cannot open a held-out file. The held-out evaluation checks the dataset
against `evidence/HELDOUT.sha256` before it runs. Settings and the labeller model are fixed in the repository.

## What is ours

- **The crash-contained architecture.** Each feeder's relay is its own process; the sample
  receiver, lockout, recorder, HMI server and labeller are others, with fixed priorities and
  cores. Measured against our own monolith build of the same code in `evidence/faults/`
  (<!--claim:faults.per_fault-->50<!--/claim--> trials per fault per build).
- **The lockout that survives a crash, a reboot and a power cut.** One process (lockoutd) owns
  every breaker; the lock is written in two alternating CRC-checked copies before any close; a
  restarted lockoutd comes back with the same lock; a close is refused when the lock cannot be
  written. Walk through real processes: <!--claim:lockout.checks-->29/29<!--/claim--> checks.
  Power pulled while locked: lock still held in
  <!--claim:faults.power_cut.isolated.lock_held-->50/50<!--/claim--> trials.
- **The storm-maker.** An AI (LLM-proposed and hand-written event families, parameter search,
  shrinking) that hunts for grid events that fool the relay, on the dev feeder only, off the trip
  path. <!--claim:storm.cases_found-->14<!--/claim--> cases found;
  <!--claim:storm.fixed-->7<!--/claim--> fixed; <!--claim:storm.still_failing-->7<!--/claim-->
  still failing and published.
- **The evidence method.** Held-out feeders, paired A/B trials, our own baselines, every number
  recomputed from `evidence/` by the steps above.

## What is not ours

Detecting a broken conductor (from a drop in current, from negative-sequence quantities, or from
the loss of voltage at the far end of the feeder), testing a line before closing it, and
blocking a reclose are published prior art. [PRIOR_ART.md](PRIOR_ART.md) lists the sources and
exactly which elements MIDAIR uses. MIDAIR's detection uses those methods; the detector is one
swappable module (`qnx/detect/`).

## What is not claimed

- No certification, no field use, no live network. The rig is low voltage.
- No real-time figures from the development host: host runs are functional (the processes run
  without real-time priority there). The QNX runs so far are in a virtual
  machine and are functional too. No timing claim has been published.
- No comparison with any other operating system.
- The labeller is advice for the crew and is never on the trip path. Its held-out result is weak
  on IEEE 123 and is published as such (`evidence/labeller/heldout.md`).

## Where each number comes from

| Evidence | Script | What it holds |
|---|---|---|
| `evidence/dev/` | `python -m host.eval.report dev` | detector and baselines on the dev feeder (IEEE 13), used for tuning |
| `evidence/heldout/` | `python -m host.eval.report heldout` | the same on IEEE 34 and IEEE 123, never tuned on |
| `evidence/coverage/` | `python -m host.eval.coverage` | per span-phase: covered by a far-end node or blind, from the held-out rows |
| `evidence/storm/` | `python -m host.eval.storm_report` | storm-maker runs, regression cases, before/after on held-out |
| `evidence/labeller/` | `python -m host.ml.evaluate` | C vs reference equivalence, held-out labelling |
| `evidence/lockout/` | `python -m host.eval.lockrun` | lockout walk through the real processes |
| `evidence/lost/` | `python -m host.eval.lostrun` | samples sent and lost at 1 and 8 feeders |
| `evidence/pipeline/`, `evidence/hmi/` | `python -m host.eval.pipeline --screens evidence/hmi` | falling wire end to end, COMTRADE read back, HMI screens |
| `evidence/demo/` | `python -m host.eval.demo --local` | the demo's timeline |
| `evidence/faults/` | `python -m host.eval.faults` | isolation A/B: every trial, summary, paired view |
| `evidence/soak/` | `python -m host.eval.soak` | detector soak on non-break events: false trips over feeder-hours |
| `evidence/policy/` | `python3 tools/policy_check.py` | static check of the security policy and SLM files |
| `evidence/fuzz/` | `scripts/fuzz.sh` | SV and GOOSE decoder fuzzing logs |
| `evidence/interop/` | `scripts/interop.sh` | SV and GOOSE against an independent IEC 61850 implementation |
| `evidence/target/qemu/` | `scripts/run-qemu-ns.sh scripts/qemu-proof.sh` | the relay on QNX 8.0 in QEMU, policy enforced: falling wire, refusals, `kill -9` under SLM, hard reset with a feeder locked |
