# Done: state of MIDAIR and what is left for Prashant

**Deadline: the QNX Global Hackathon closes on 15 Dec 2026 at 2:00 pm EST (16 Dec, 00:30 IST).**
Check it on the hackathon page before planning the last steps.

Numbers are not repeated here: they are in `README.md`, filled from `evidence/` by
`python3 tools/check_claims.py --write` and checked by `python3 tools/check_claims.py`.

## Built and tested on the development host

- **Relay processes** (`qnx/`): lockoutd (`/dev/breaker` under `secpol_resmgr_attach`, the
  `_NTO_CHF_DISCONNECT` channel, a lock in two CRC copies, a close refused when the lock cannot be
  written, GOOSE trip and probe, a hardwired trip line), samplerd (`/dev/bpf` with a kernel filter),
  feederd (one per feeder: detector, 50/51, trips held and resent while lockoutd is away), edged,
  linecheck, recorder (COMTRADE, writer thread apart from the capture loop), crewd (its own small
  HTTP and WebSocket server), labeller (advice only). Each has `--selftest`. QNX calls are
  behind `__QNX__`, with POSIX stand-ins for the host build.
- **Monolith build** (`-DMIDAIR_MONOLITH=ON`, `qnx/monolith/`) and fault hooks
  (`-DMIDAIR_FAULT_HOOKS=ON`) for the isolation A/B.
- **Detection library** (`qnx/detect/`), tuned on IEEE 13 only; held-out IEEE 34 and IEEE 123
  results; baselines; coverage map with the blind zone.
- **Simulator, datasets, storm-maker, labeller training** (`host/`).
- **Firmware** for the station box and far-end node (`firmware/`), built, logic tested on the host.
- **HMI** (`hmi/`): eight screens, crew ticket, two-person release.
- **Evidence runs**: lockout walk, pipeline end to end, lost samples, demo, fault campaign
  (isolated vs monolith), detector soak, fuzzing, interop, policy check. `scripts/make-evidence.sh`
  reruns them all.
- **Docs**: README, ARCHITECTURE, HAZARDS, REQUIREMENTS, PROTOCOL, CLAIMS, PRIOR_ART, WHERE_QNX
  (generated), DEVPOST text, video script.
- **Film** (`video/`): 2:55, rebuilt by `video/make_film.sh` (steps in `video/README.md`). The real
  HMI captured from the host build on a simulated feeder, built 3D scenes (the falling wire, the
  process stack), two synthetic narrator voices, music and effects made in code, captions burned
  in. Every on-screen number comes from the claim keys or `video/film/public/figures.json`. Output:
  `video/out/midair.mp4`, `video/out/midair-720p.mp4`, `video/out/thumb.png`.

Tests: `make test` (ctest and pytest) and `python3 tools/check_claims.py`.

## Demo commands

Host, no QNX (a judge can run this from the README):

```
make build
scripts/demo-host.sh
```

QEMU with QNX SDP 8.0 installed:

```
source <sdp>/qnxsdp-env.sh
(cd hmi && npm ci && npm run build)                       # the control room the image carries
cmake -S . -B build && cmake --build build -j             # svpub, which plays the feeder at the VM
mkdir -p build-image/qemu && ssh-keygen -q -t ed25519 -N '' -f build-image/qemu/id_ed25519
MIDAIR_TEST_POLICY=1 scripts/build-qemu-image.sh --ip=10.77.0.2 --root=yes \
    --ssh-ident=$PWD/build-image/qemu/id_ed25519.pub
scripts/run-qemu-ns.sh                                    # boot QNX, close the feeders, drop the wire
scripts/run-qemu-ns.sh scripts/qemu-proof.sh              # the demo, the refusals, kill -9, a power cut
```

Raspberry Pi 5:

```
source <sdp>/qnxsdp-env.sh
scripts/build-qnx.sh aarch64        # set MIDAIR_RPI_GPIO_INCLUDE for the hardwired trip output
scripts/deploy.sh <pi>              # or scripts/build-rpi5-image.sh for the MIDAIR boot image
scripts/target-test.sh <pi>         # security refusals, kill -9 under SLM, lock kept; writes evidence/target/<pi>/
python3 -m host.eval.demo --target <pi> --if <host interface on the Pi's station bus> --sudo
```

## Blocked items: what each needs from you

| Item | What to do |
|---|---|
| 1.4 Pi 5 with QSTI | Flash the Quick Start Target Image to a microSD; check ssh, `pidin` shows `rpi_gpio` and `io-sock`. |
| 5.6 vegetation recordings | Download `hif_vegetation_dataset.h5` (Kaggle, login), set `MIDAIR_VEG_H5`, add `recorded:<id>` break scenarios to held-out. |
| 7.5 lost samples on target | `scripts/target-test.sh` on the booted target; save to `evidence/target/`. |
| 9.5 boards | Flash `build-fw/station/station.bin` (NUCLEO-H743ZI2) and `build-fw/farend/farend.uf2` (W5500-EVB-Pico); check pins against the board manual; calibrate with `zero`/`cal`. |
| 10.2 table-top line | Build the rig from `hardware/BOM.md` and `hardware/WIRING.md`. Low voltage only (24 V current-limited supply). |
| 12.3 Pi 5 image | Needs the Pi 5 BSP build file and a Pi. The QEMU image builds and boots. |
| 12.5 refusals on a Pi 5 | `scripts/target-test.sh <pi>`. They pass on the QEMU image. |
| 14.2b labeller vectors on target | `labeller --vectors vectors.bin` on the target; save the line in `evidence/labeller/`. |
| 16.3 fault campaign on target | Build with `-DMIDAIR_FAULT_HOOKS=ON`, boot with `qnx/image/slm-*-mono.xml` for the monolith arm, run the same faults under SLM. |
| 16.5 real-time 24 h soak | On the Pi, after 12.x. |
| 16.7 physical campaign | 100 drops, 100 non-break events, 20 power cuts, slow-motion clips, on the rig. |
| S1 public repo | Create the public repository yourself (after the submission period opened, not a fork), licence in the About panel, push. |
| S7 video public | Upload `video/out/midair.mp4` (2:55, captions burned in) as public, with `video/out/thumb.png` and the text in `video/youtube.md`; put the repo link in the description. Optional: record the two lines in `video/owner_lines.md`. Listen to 0:53-0:58 (no voice on purpose: the clock runs again) and the end card. |
| D2, D4 | Need the rig and the Pi (as 16.7 and 12.5). |

## Check before you submit

- Known gap (in the README): a feederd or samplerd that is killed and restarted just before a break
  can miss that break (`evidence/faults/RESULTS.md`). The monolith never caught one the
  isolated build missed.
- The film quotes the Lahaina after-action report (County of Maui, released 2 Oct 2024,
  mauicounty.gov DocumentCenter/View/149693). Open it and check the quote before you upload.

- The story facts in `docs/DEVPOST.md` (Inspiration) come from `PLAN.md` section 1.1: the two Indian
  road incidents. Check the dates and sources yourself before publishing them.
- `docs/DEVPOST.md`: paste with `python3 tools/check_claims.py --plain docs/DEVPOST.md`.
- Credits and acknowledgements are yours to add; none are written anywhere.
- The collision check (S11) was run on 15 Dec 2026 against Devpost: no other QNX project about
  falling power lines, feeders or protection relays was found. Run it once more just before you
  submit.

## Decisions taken without asking (logged in BUILD_LOG)

- crewd carries its own small HTTP/WebSocket server instead of a third-party one.
- The labeller predicts the fraction of current a break removed, not a span index; it carries over
  partly to IEEE 34 and poorly to IEEE 123, and the ticket shows the relay's own cause first.
- `farend_unplug` in the fault campaign is reported as a coverage trial, not an isolation trial.
