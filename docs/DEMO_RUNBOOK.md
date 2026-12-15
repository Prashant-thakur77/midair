# MIDAIR demo runbook

How to show MIDAIR to people: what to check the day before and 30 minutes before, the order of
the demo, what to do when a part fails in front of an audience, and the commands to have typed and
ready.

> [!WARNING]
> **Low voltage only.** The rig runs from a fused, current-limited 24 V DC supply. No recovery in
> this runbook involves mains, a bigger supply, or reaching into the span while the latch is armed
> ([hardware/SAFETY.md](../hardware/SAFETY.md)).

## The one thing the demo must show

A broken conductor is dead before it lands. Everything else (the lock, the crash containment, the
evidence) supports that. Open and close on the falling wire.

When presenting:

- Host numbers (the host demo, the fault campaign, the soak) are functional, not timing claims.
  Say so if you show them.
- Compare MIDAIR only with its own baselines and with its own one-process build. Do not compare
  operating systems.
- Quote numbers only from the README (they are checked by `tools/check_claims.py`) or from a file
  under `evidence/`.

## The four ways to show it

| Tier | What runs | State today | Use when |
|---|---|---|---|
| A. Rig | Pi 5 with the MIDAIR image, station box, far-end node, the dropping span | Not yet built or run (`docs/PROGRESS.md` 9.5, 10.2, 16.7); needs the rig settings described in [BRINGUP.md](BRINGUP.md#before-you-start) | Everything in [BRINGUP.md](BRINGUP.md) stages 1 to 10 passed on this rig |
| B. QEMU | The MIDAIR QNX image in QEMU on the laptop, `svpub` playing a simulated break at it, the control room in a browser | Runs (`scripts/run-qemu-ns.sh`, `evidence/target/qemu/demo.txt`) | The Pi or the rig fails, or there is no rig |
| C. Host demo | Every process from the host build in a network namespace on the laptop, no QNX | Runs today (`evidence/quickstart/06-demo-host.txt`) | QEMU is not available either |
| D. Website | The project site: the recorded host demo replayed, the plays, the detector in WebAssembly | Live, and runs locally with `npm run preview` (`evidence/quickstart/11-site-preview.txt`) | Always available as the backdrop and the last fallback |

Decide the tier the day before, from what actually passed, and rehearse it.

## Day before

Repository and laptop:

- [ ] `git status` clean on the commit you will show; note the commit.
- [ ] `make build test` passes (ctest and pytest; [QUICKSTART.md](QUICKSTART.md#4-unit-tests)).
- [ ] `python3 tools/check_claims.py` ends `0 problems`.
- [ ] `node site/scripts/check-wasm.mjs` ends `24 of 24 runs match the host build`.
- [ ] `scripts/demo-host.sh` runs to the three feeder lines; then `git status` shows no change to
      `evidence/demo/host.json` (if it does: `git checkout -- evidence/demo/host.json`).
- [ ] `cd site && npm run build` succeeds, so `dist/` is ready for `npm run preview` offline.
- [ ] The live site opens: `https://midair.prashantthakur.dev`.
- [ ] `cd hmi && npm ci && npm run build` (needed by any QNX image and by `scripts/deploy.sh`).
- [ ] Battery charged, charger packed, screen mirroring tested on the venue's kind of display if
      you can.

QEMU (tier B), if used:

- [ ] `source <sdp>/qnxsdp-env.sh`; the enforced image built (`scripts/build-qemu-image.sh`) with
      the recorded system policy ([QUICKSTART.md](QUICKSTART.md#10-qemu-qnx-80-x86_64)).
- [ ] `scripts/run-qemu.sh` ran end to end once on this laptop and wrote
      `evidence/target/qemu/demo.json`; note the host interface it picked (or set
      `MIDAIR_QEMU_IF`).
- [ ] `sudo` works for your user without surprises (svpub needs it).

Pi 5 and rig (tier A), if used:

- [ ] The MIDAIR image on the Pi's card and on a **spare card**; `scripts/deploy.sh <pi> --rig`
      done on both.
- [ ] `scripts/target-test.sh <pi>` passes; keep `evidence/target/<pi>/`.
- [ ] [BRINGUP.md](BRINGUP.md) stages 1 to 10 pass on this rig, including at least one rehearsal
      drop with its timing record saved.
- [ ] Write down the serial settings for both boards (station: `feeder`, `fire`, `hw`, any `cal`
      gains; far end: `feeder`, `node`, `phases`, `vnom`). The firmware keeps them in RAM only, so
      every power-up needs them again (`firmware/station/main.c`, `firmware/farend/main.c`).
- [ ] Spares packed: fuses of the right rating, a second unmanaged switch and Cat6 cables, break-wire
      loops (thin enamelled wire), USB cables for both serial ports, the debug probe, the Pi's power
      supply, a 240 fps phone, tripod and LED panel (`hardware/BOM.md`).
- [ ] The latch releases and re-arms cleanly several times in a row with the line dead.

## Thirty minutes before

Physical set-up (tier A):

- [ ] Ground plate on its tile, 47 ohm to neutral, LED strip working; nothing on the table earthed
      through a person.
- [ ] Supply: output off, 24 V set, current limit set, fuse in.
- [ ] Power order: the switch first, then the station box, the far-end node, then the Pi (the box
      matches Ethernet speed and duplex only at its boot).
- [ ] Station box serial: boot line has `"link":"up"`; enter its settings; `status`.
- [ ] Far-end node serial: boot line has `"w5500":0`; enter `feeder`, `node`, `phases`, `vnom`;
      with the line still dead, `zero`; `status` shows `"present":0` and `"link":1`.
- [ ] Pi booted; the control room opens at `http://<pi>:8080/`; F1 shows a healthy breaker and a
      relay that is not blind (`bkrctl status 1`, below).
- [ ] Station `status`: `"alarms":0`, `"hw":2` while F1 is locked.
- [ ] Re-hang the span with a fresh break-wire loop. Latch **not** armed yet.
- [ ] Close F1 with two crew; the line check passes; station `"closed":1`, green LED; far end
      `"present":7`. The line is in service and ready to drop.
- [ ] Serial logs and a laptop capture running; camera framed and rolling.

Laptop (every tier):

- [ ] Terminal tabs open, one per block in [Commands to have ready](#commands-to-have-ready), in
      the repository root.
- [ ] Browser tabs: the live site, the control room (tier A or B), and a local `npm run preview`
      already running as a fallback.
- [ ] Notifications off; screen sleep off.

## Demo order

1. **The fall.** The site's hero replays the committed host demo
   (`evidence/demo/host.json`): the wire parts, the breaker opens, the wire lands dead. One
   sentence, the README's opening: how long a conductor takes to fall from a 9 m pole, and why
   ordinary overcurrent protection often never sees it.
2. **Live: the break trips before it lands.** Tier A: arm the latch, step back, drop. Show the
   control room's fall clock and the station box's timing record line. Tier B: `scripts/run-qemu.sh`
   prints the timeline and the control room shows the fall clock. Tier C: `scripts/demo-host.sh`
   prints the three feeder lines; read the F1 line.
3. **Nobody closes it by accident.** On the Lockout screen: one crew member confirms ("Recorded.
   A second, different crew member must confirm within 60 seconds."). A second confirms: the line
   check runs and fails on the broken phase, and F1 stays locked. On tier C, the demo's own crew
   lines show the normal sequence (`tokens`, then `linecheck`).
4. **A crash in the worst second.** Tier A or B: kill the relay processes and show the feeder go
   BLIND and come back under SLM, then kill `lockoutd` and show the same lock after its restart
   (commands below). Tier C or D: the site's crash play, and the isolation table in the README
   (`evidence/faults/RESULTS.md`).
5. **The power cut.** Tier A: pull the Pi's power with F1 locked, restore it, show the same state
   and cause and that the box never closed ([BRINGUP.md](BRINGUP.md) stage 10). Otherwise: the
   README's power-cut row (`evidence/faults/`).
6. **The evidence.** Run `python3 tools/check_claims.py` live and show `0 problems`; show the
   coverage map with its blind zone (`evidence/coverage/`) and the storm-maker cases that still
   fail (`evidence/storm/REPORT.md`). Misses are part of the result.
7. **Close on the falling wire.** Back to the fall clock or the slow-motion clip of the drop.

After a drop the rig needs resetting before another: supply off, re-hang the span with a new
break-wire loop, supply on, two crew close F1 through a passing line check.

## When something fails

| Failure | What you see | Recovery | What to say |
|---|---|---|---|
| **The Pi will not boot** | No `MIDAIR:` lines on its console; the control room does not open; the station box keeps alarm bit 4 and stays open | Swap to the spare card. If that fails, switch to tier B: `scripts/run-qemu.sh` on the laptop, the same image for x86_64, a simulated feeder. If QEMU is not ready, tier C: `scripts/demo-host.sh` | "The rig's relay is down; the box held the line open because it never heard a close permit. Here is the same relay software in QEMU." The box staying open is itself a point to make |
| **The far-end node is dead** | Far-end serial silent or `"link":0`; the control room shows the node stale; a close stops at the line check (`far end did not see the probe on every phase`) | Do not drop the wire: with no far-end node the far-end method cannot see the break. Power-cycle the node and re-enter its serial settings once. If it stays dead, show the blind zone: the coverage map (`evidence/coverage/COVERAGE.md`, the control room's coverage screen) and the README's blind-zone figures and "far-end node unplugged" row | "This is the blind zone, and we publish it. Without a node beyond the break, MIDAIR cannot see it in time, and it will not let anyone close the line either: unknown is never present." |
| **The latch is stuck** | The span does not fall on release | Do not reach into the fall path. Turn off the latch's supply (or unplug the servo) first, then the 24 V line supply, then free the span by hand. Do the live part on tier B or C, and show the rehearsal drop's slow-motion clip and timing record | "The latch jammed; we never reach into an armed span. Here is the rehearsal drop." |
| **The switch is dead** | Every link LED off; the station box loses the TRIP dataset (alarm bit 1, yellow LED) and the relay reports the breaker unhealthy; closes are refused with "the breaker is not answering" | Swap in the spare switch; then reset the station box (it matches speed and duplex at boot). The far end keeps its settings unless it lost power. If there is no spare: tier B or C | "The process bus went down. The relay refused to close a breaker it cannot hear, and the hardwired line kept telling the box what to do." (only if the hardwired line is wired and you have seen it work in [BRINGUP.md](BRINGUP.md) stage 6) |
| **The website is offline** | The live site does not load | `cd site && npm run preview` (built the day before with `npm run build`). It serves on port 4173, or the next free port it prints (`evidence/quickstart/11-site-preview.txt`) | Nothing: the local copy is the same pages |
| The control room does not open (Pi up) | `http://<pi>:8080/` times out | `crewd` is not part of protection; continue with the station box's serial lines and `bkrctl`. Check `/data/midair/log/crewd.log` afterwards | "The screen is a separate, low-priority process; protection does not depend on it." |
| A close is refused unexpectedly | A refusal sentence on the Lockout screen | Read it: [TROUBLESHOOTING.md](TROUBLESHOOTING.md#refusal-codes). `BLIND`: wait for SLM. `breaker`: check the switch. `line check`: the far end does not see every phase | Read the sentence aloud; each refusal is a rule working |
| The host demo fails | One of the `demo:` messages | [TROUBLESHOOTING.md](TROUBLESHOOTING.md#host-demo); fall back to tier D | |

## Commands to have ready

Laptop, repository root:

```sh
# tier C: the whole relay on the laptop, no QNX
scripts/demo-host.sh
git checkout -- evidence/demo/host.json          # only if the run changed it

# the evidence, live
python3 tools/check_claims.py
node site/scripts/check-wasm.mjs

# tier B: QEMU
source <sdp>/qnxsdp-env.sh
scripts/run-qemu.sh                               # boot, close the feeders, play the break
scripts/run-qemu.sh --boot                        # boot only; then, in another terminal:
python3 -m host.eval.demo --target <VM IP> --if <host interface> --sudo

# the website, offline
cd site && npm run preview

# the process bus, from the laptop on the switch
sudo tcpdump -i <iface> -e -nn 'ether proto 0x88ba or ether proto 0x88b8'
sudo build/host/capture <iface> 10

# the Pi, from the laptop
scripts/target-test.sh <pi>
ssh root@<pi>
```

On the Pi (tier A), as the crew type so the policy allows it (`scripts/target-test.sh` uses the
same form):

```sh
B=/data/midair/bin
on -T midair_crew_t -u 2007:2000 $B/bkrctl status 1          # state, cause, blind, breaker_healthy
on -T midair_crew_t -u 2007:2000 $B/bkrctl close 1 <crew id> <PIN>
on -T midair_crew_t -u 2007:2000 $B/mdstat 1                 # feederd's live status for F1
slay -9 -f feederd                                            # every feeder goes BLIND, SLM restarts
slay -9 -f lockoutd                                           # SLM restarts it with the same lock
tail -n 20 /data/midair/log/lockoutd.log
tail -n 5 /data/midair/log/linecheck.log
ls /data/midair/events/F1/
```

The demo crew ids and PINs are in `host/eval/target_conf.py` (`CREW`); have them on a card, not
on the projected screen.

Station box serial (115200 8N1, `firmware/README.md`):

```text
status
feeder 1
fire 0
hw 1
```

Far-end node serial (115200 8N1):

```text
status
feeder 1
node 0
phases 7
vnom <mV RMS>
zero            (only with the line dead)
```

After the demo: save the serial logs, the capture, `/data/midair/events/F1/` and
`evidence/target/<pi>/` under `evidence/` so any number shown later comes from a script reading
them.
