# MIDAIR quickstart

From a fresh clone to every result the repository can produce: the host build, the tests, the
falling-wire demo, the claims check, the website, the in-browser detector check, the firmware
images, and then QEMU and the Raspberry Pi 5.

Every "what you should see" below is quoted from a transcript saved under `evidence/quickstart/`.
Those transcripts were recorded in a fresh clone of commit `8f1ebe2` on one Linux x86_64
development machine; each file starts with the command and ends with its exit status and wall
time. Nothing in this file is typed output.

> [!WARNING]
> **Low voltage only.** Nothing here connects to mains. The table-top rig is covered in
> [BRINGUP.md](BRINGUP.md) and [hardware/SAFETY.md](../hardware/SAFETY.md).

## Time budget

The times are the wall times recorded in the transcripts, on the machine that made them. They are
**estimates for your machine**, not promises: core count, disk and network change them.

| Step | Command | Recorded wall time | Transcript |
|---|---|---|---|
| Prerequisite check | see [Prerequisites](#prerequisites) | 1.8 s | `evidence/quickstart/01-prerequisites.txt` |
| Host build | `cmake -S . -B build ... && cmake --build build -j` | 3.3 s | `evidence/quickstart/02-build.txt` |
| C unit tests | `ctest --test-dir build --output-on-failure` | 0.4 s | `evidence/quickstart/03-ctest.txt` |
| Sanitizer build and tests | `cmake -S . -B build-asan -DMIDAIR_SANITIZE=ON ...` | 3.9 s | `evidence/quickstart/04-asan.txt` |
| Python tests | `python3 -m pytest -q tests/py` | 90.8 s | `evidence/quickstart/05-pytest.txt` |
| Host demo | `scripts/demo-host.sh` | 8.1 s (waves already rendered, see step 5) | `evidence/quickstart/06-demo-host.txt` |
| Claims check | `python3 tools/check_claims.py` | 0.0 s (rounded to 0.1 s) | `evidence/quickstart/07-check-claims.txt` |
| Website dev server | `cd site && npm run dev` | ready in 209 ms (Vite's own figure) | `evidence/quickstart/08-site-dev.txt` |
| Detector parity in WebAssembly | `node site/scripts/check-wasm.mjs` | 0.2 s | `evidence/quickstart/09-check-wasm.txt` |
| Website build | `cd site && npm run build` | 2.9 s | `evidence/quickstart/10-site-build.txt` |
| Firmware images | `scripts/build-fw.sh` | 44.8 s (toolchain already downloaded) | `evidence/quickstart/13-firmware-build.txt` |

Not timed here: `git clone` from the remote, `pip install`, `npm ci`, the firmware toolchain
download, and everything on QEMU and the Pi 5 (no QNX SDP on the recording machine; see steps
10 and 11).

## Prerequisites

| What | Version | Where the version comes from |
|---|---|---|
| Operating system | Ubuntu 24.04 (any recent Linux with user namespaces should do) | CI runner `ubuntu-24.04` in `.github/workflows/ci.yml` |
| CMake | 3.20 or newer | `cmake_minimum_required(VERSION 3.20)` in `CMakeLists.txt` (transcript: `cmake version 4.2.3`) |
| C compiler | any C11 compiler that accepts `-Wall -Wextra -Werror -Wshadow -Wstrict-prototypes -Wmissing-prototypes` | `CMakeLists.txt` (transcript: `cc (Ubuntu 15.2.0-16ubuntu1) 15.2.0`) |
| Python | 3.10 | `python-version: "3.10"` in `.github/workflows/ci.yml` (transcript: `Python 3.10.13`) |
| Python packages | `numpy>=1.26`, `scipy>=1.11`, `opendssdirect.py==0.9.4`, `cmaes>=0.10`, `comtrade>=0.1.2`, `hypothesis>=6.0`, `pytest>=7.0`, `matplotlib>=3.7`, `h5py>=3.8` | `requirements.txt` |
| `unshare` with unprivileged user and network namespaces | util-linux | needed by `scripts/demo-host.sh` and the namespace tests (`tests/py/test_demo.py`, `test_pipeline.py`, `test_pipeline_e2e.py` skip without it) |
| Node.js and npm | not pinned in the repository (no `engines` field, CI does not install Node) | transcript: `v24.10.0`, npm `11.6.1` |
| Website packages | `vite ^8.4.3`, `typescript ^7.0.2`, `gsap ^3.15.1`, `lenis ^1.3.30`, `playwright ^1.66.0` | `site/package.json`, locked in `site/package-lock.json` |
| HMI packages (optional for the host demo, required for the QNX images) | `react 19.3.1`, `vite 8.4.3`, `typescript 7.0.2`, `vitest 5.1.2` | `hmi/package.json` |
| Firmware toolchain (optional) | Arm GNU Toolchain 14.2.rel1, CMSIS 5.9.0, STM32H7 CMSIS device v1.10.4, STM32H7 HAL v1.11.3, Pico SDK 2.1.0 | `scripts/fetch-fw-deps.sh` (SHA-256 checked), CI job `firmware` |
| QNX (steps 10 and 11 only) | QNX SDP 8.0 with `qcc`, `mkqnximage`, `mkifs`, `secpolcompile`; QEMU; `sudo` for raw frames; for the Pi 5 the BSP build file and the `rpi-gpio` header directory | `scripts/build-qnx.sh`, `scripts/build-qemu-image.sh`, `scripts/run-qemu.sh`, `scripts/build-rpi5-image.sh` |

What the prerequisite check printed (`evidence/quickstart/01-prerequisites.txt`):

```text
cmake version 4.2.3
cc (Ubuntu 15.2.0-16ubuntu1) 15.2.0
Python 3.10.13
requirements.txt modules import: ok
v24.10.0
11.6.1
/usr/bin/unshare
unshare -rn: ok
```

## 1. Clone

```sh
git clone <repository URL> midair
cd midair
```

Large generated data is not in git (`data/dev/waves/`, `data/heldout/waves/`; see `.gitignore`).
The scripts render what they need on first use and cache it.

## 2. Python dependencies

```sh
pip install -r requirements.txt
```

This is the CI step. It was not re-run for the transcripts (the packages were already installed);
`01-prerequisites.txt` shows they import.

## 3. Build (host)

The CI command, or `make build`, which runs the same two lines:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo && cmake --build build -j
```

What you should see at the end (`evidence/quickstart/02-build.txt`):

```text
[100%] Linking C executable midair_mono
[100%] Built target midair_mono
# exit status: 0, wall time: 3.3 s
```

The process binaries are in `build/qnx/` (`lockoutd`, `samplerd`, `feederd`, `edged`, `linecheck`,
`recorder`, `crewd`, `labeller`, `midair_mono`, and the tools `bkrctl`, `mdstat`, `tryopen`); the
host tools (`svpub`, `inject`, `capture`, `replay`, `soak`) are in `build/host/`.

## 4. Unit tests

The CI commands, in CI's order:

```sh
ctest --test-dir build --output-on-failure
cmake -S . -B build-asan -DMIDAIR_SANITIZE=ON && cmake --build build-asan -j && ctest --test-dir build-asan --output-on-failure
python3 -m pytest -q tests/py
```

`make test` runs the build, `ctest` and `pytest`; `make asan` runs the sanitizer line.

What you should see:

`evidence/quickstart/03-ctest.txt`:

```text
100% tests passed, 0 tests failed out of 18
```

`evidence/quickstart/04-asan.txt`:

```text
100% tests passed, 0 tests failed out of 18
```

`evidence/quickstart/05-pytest.txt`:

```text
113 passed, 3 skipped in 90.13s (0:01:30)
```

The three skips are the HMI tests, which need the HMI's own packages
(`evidence/quickstart/05b-pytest-skips.txt`):

```text
SKIPPED [1] tests/py/test_hmi.py:21: hmi dependencies not installed (cd hmi && npm ci)
```

To run them too: `cd hmi && npm ci`, then run pytest again.

Every process also checks itself with `--selftest`; `ctest` runs these. Run them by hand
(`evidence/quickstart/14-selftests.txt`):

```text
lockoutd selftest: pass
samplerd selftest: pass (frames 10, lost 3)
feederd selftest: pass (cause break_farend, decision 15.8 ms after the break)
edged selftest: pass
linecheck selftest: pass
recorder selftest: pass
crewd selftest: pass
labeller selftest: pass (model 9b3c8e6b)
midair_mono selftest: pass
```

(`samplerd`'s "lost 3" is its own test input: the selftest makes `smpCnt` jump by 3 on purpose and
checks the gap is counted; `qnx/samplerd/samplerd.c`.)

## 5. The host demo

```sh
scripts/demo-host.sh
```

Every MIDAIR process from the host build runs in an unprivileged network namespace (`unshare -rn`),
with `svpub` as the station box and breaker. No root is needed. Two crew close three feeders, then
F1 plays a broken conductor, F2 a main-line fault and F3 a load step. The script builds first if
`build/qnx/lockoutd` is missing.

What you should see (`evidence/quickstart/06-demo-host.txt`):

```text
breaker IED heard; feeders open. Two crew confirm a close of every feeder:
  F1 crew 11: tokens (locked)
  F1 crew 22: linecheck (close_pending_test)
...
line check passed on every feeder; breakers closed. Feeders in service.
playing the scenarios once...

F1 break dev-ieee13-brk-00000: wire parted at 0.604 s, trip at the breaker 0.624 s, breaker open 0.684 s, wire reaches the ground at 1.918 s: dead 1.234 s before it lands. Feeder locked.
F2 fault dev-ieee13-fault_main-00006: tripped, breaker open 1.322 s. Feeder tripped.
F3 quiet dev-ieee13-load_step-00000: no trip (correct). Feeder closed.
```

Read the crew lines as the normal close sequence: the first confirmation answers `tokens` (one
crew member so far), the second answers `linecheck` with the feeder in `close_pending_test` (two
crew agree, the line check is running). See [TROUBLESHOOTING.md](TROUBLESHOOTING.md#refusal-codes).

Notes:

- The host is not a real-time system. Its milliseconds are functional, not a timing claim
  (`scripts/demo-host.sh` says so in its header).
- The demo writes `evidence/demo/host.json`, a file the README's claims read. In the recorded run
  the rewritten file was identical to the committed one (`evidence/quickstart/06b-demo-git-status.txt`).
  Run `python3 tools/check_claims.py` after any demo run.
- The transcript was recorded after the Python tests, which had already rendered the dev waves
  the demo plays. On a clone where nothing has run yet, the first demo renders them first and
  takes longer (not timed).
- `relay at http://127.0.0.1:8080/` is the address inside the demo's own network namespace. To open
  the control room in your browser, run `scripts/demo-host.sh --stay`: after the timeline the relay
  keeps running with F1's wire still broken, and the demo carries its control room to
  `http://127.0.0.1:8080/` on your machine (`--port` picks another) until Ctrl-C stops every process.

## 6. The claims check

```sh
python3 tools/check_claims.py      # or: make claims
```

It recomputes every number tagged in `README.md`, `docs/DEVPOST.md`, `docs/CLAIMS.md` and
`video/SCRIPT.md` from `evidence/` and fails on any difference. What you should see at the end
(`evidence/quickstart/07-check-claims.txt`):

```text
check_claims: 117 claims in 4 files, 0 problems
```

The count of claims grows when documents gain tagged numbers; the part that matters is
`0 problems` and exit status 0.

## 7. The website

```sh
cd site && npm ci
npm run dev
```

`npm ci` was not re-run for the transcript (the packages were already installed). What
`npm run dev` printed (`evidence/quickstart/08-site-dev.txt`):

```text
  VITE v8.4.3  ready in 209 ms

  ➜  Local:   http://localhost:5173/
```

and a request to that address while it ran answered `200`. Vite also prints a warning about
`__dirname` in `vite.config.ts` and `configLoader: 'native'`; it is a notice about a future Vite
version and does not stop the server.

To serve the built site offline (also the fallback in [DEMO_RUNBOOK.md](DEMO_RUNBOOK.md)):

```sh
npm run build      # writes the claims, type-checks, builds dist/
npm run preview    # serves dist/ on port 4173, or the next free port
```

`evidence/quickstart/10-site-build.txt` ends with `✓ built in 537ms` and exit status 0;
`npm run build` first runs `tools/export_claims.py` (`181 claims -> site/src/data/claims.json`).
`evidence/quickstart/11-site-preview.txt` shows the port fallback when 4173 is taken:

```text
Port 4173 is in use, trying another one...
  ➜  Local:   http://localhost:4174/
```

## 8. The detector in the browser: parity check

```sh
node site/scripts/check-wasm.mjs
```

It runs the detection library built to WebAssembly (`site/public/relay/mdetect.wasm`, committed)
on every exported record in every relay mode and far-end link case, compares each answer with the
host build's replay, then checks the labeller's model bit for bit. It writes
`evidence/wasm/parity.json`. What you should see at the end (`evidence/quickstart/09-check-wasm.txt`):

```text
ok   labeller: 1000 of 1000 vectors bit-identical, model 9b3c8e6b
24 of 24 runs match the host build
```

To rebuild the WebAssembly itself: `cd site && npm run wasm` (runs `site/wasm/build.sh`, then the
same check). Not run for the transcripts.

## 9. Firmware images (optional)

```sh
scripts/fetch-fw-deps.sh    # once: toolchain and SDKs into .deps/, checksummed
scripts/build-fw.sh
```

What you should see at the end (`evidence/quickstart/13-firmware-build.txt`, toolchain already in
`.deps/`):

```text
-rw-rw-r-- 1 user group 164352 Dec 15 13:52 build-fw/farend/farend.uf2
-rwxrwxr-x 1 user group  46616 Dec 15 13:51 build-fw/station/station.bin
```

Flashing and the bench are in [BRINGUP.md](BRINGUP.md). Neither image has been flashed yet
(`firmware/README.md`, "Not yet run on hardware").

## 10. QEMU (QNX 8.0 x86_64)

Not yet run by the project: the SDP was not available on the development machine
(`docs/PROGRESS.md` items 1.3, 1.5, 12.3). The steps are the scripts' own. Without the SDP each
script stops at once with its own message (`evidence/quickstart/12-qnx-preflight.txt`):

```text
build-qnx: QNX SDP 8.0 not found. Source <sdp>/qnxsdp-env.sh (sets QNX_HOST, QNX_TARGET).
build-qemu-image: mkqnximage not found: source qnxsdp-env.sh
run-qemu: no image in build-image/qemu/vm: run scripts/build-qemu-image.sh first
```

Before the image build, two inputs that a fresh clone does not have:

1. **The HMI build.** The image build stages `hmi/dist`. Without it
   (`evidence/quickstart/12b-hmi-stage.txt`):

   ```text
   stage: hmi/dist is missing; build it with: cd hmi && npm ci && npm run build
   ```

2. **The recorded system policy.** The default (enforced) image build calls
   `scripts/make-policy.sh qemu`, which needs `qnx/image/secpol/system-qemu.policy`. That file is
   not in the repository. Without it (`evidence/quickstart/12-qnx-preflight.txt`):

   ```text
   make-policy: qnx/image/secpol/system-qemu.policy is missing. Record it once on the target:
     1. scripts/build-qemu-image.sh --open      (image with an open policy, secpolgenerate running)
     2. boot it, run scripts/target-test.sh --demo (every MIDAIR process does its work)
   ```

   `target-test.sh` takes the host first: `scripts/target-test.sh <VM IP> --demo`.

The sequence:

```sh
source <sdp>/qnxsdp-env.sh
cd hmi && npm ci && npm run build && cd ..
cmake -S . -B build && cmake --build build -j       # svpub for run-qemu.sh

# once: record the system part of the security policy
scripts/build-qemu-image.sh --open
scripts/run-qemu.sh --boot                           # leave it running; in a second terminal:
scripts/target-test.sh <VM IP> --demo                # waits 60 s for the demo; in a third terminal:
python3 -m host.eval.demo --target <VM IP> --if <host interface> --sudo
# copy /dev/secpolgenerate/policy from the VM to qnx/image/secpol/system-qemu.policy
# and delete every midair_* rule from it (scripts/make-policy.sh refuses the file otherwise)

# then the enforced image and the demo
scripts/build-qemu-image.sh
scripts/run-qemu.sh
```

`scripts/build-qnx.sh x86_64` (called by the image build) writes the `qcc` version line to
`build-qnx-x86_64/qcc-version.txt`. `scripts/run-qemu.sh` boots the image (console in
`build/qemu/console.log`), waits up to 120 s for the VM's address and up to 90 s for `crewd`,
asks for your `sudo` password once (svpub sends raw Ethernet frames), plays the falling wire and
writes `evidence/target/qemu/demo.json`. The control room is at `http://<VM IP>:8080/` while the
VM runs; Ctrl-C stops it. `scripts/run-qemu.sh --boot` boots only.

The QEMU image's start-up prints, on the serial console (`qnx/image/qemu/post_start.custom`):
`MIDAIR: starting slm ...`, the supervised processes with their uids, then `MIDAIR: boot done`.

## 11. Raspberry Pi 5 (QNX 8.0 aarch64)

Not yet run by the project (`docs/PROGRESS.md` items 1.4, 12.3, 12.5). Two ways in, both from the
scripts:

**A. The MIDAIR boot image** (watchdog kept, `lockoutd` before the network, policy enforced):

```sh
source <sdp>/qnxsdp-env.sh
export MIDAIR_RPI_GPIO_INCLUDE=<dir holding sys/rpi_gpio.h>   # else lockoutd has no hardwired trip output
cd hmi && npm ci && npm run build && cd ..
scripts/build-rpi5-image.sh --bsp-build <bsp>/images/<rpi5>.build --open   # first time: record the policy
# boot it, run scripts/target-test.sh <pi> --demo, save the policy as qnx/image/secpol/system-rpi5.policy
scripts/build-rpi5-image.sh --bsp-build <bsp>/images/<rpi5>.build
# copy build-image/rpi5/ifs-rpi5.bin to the boot partition as the BSP README says, boot, then:
scripts/deploy.sh <pi> [--rig]
scripts/target-test.sh <pi>
```

**B. The Quick Start Target Image**: `scripts/deploy.sh <pi> [--rig]`, then start SLM by hand, as
`scripts/deploy.sh` says in its header:

```sh
ssh root@<pi> 'on -T slm_t slm -R 20/min /data/midair/etc/slm.xml &'
```

`scripts/build-rpi5-image.sh` checks the BSP build file starts `wdtkick`, `rpi_gpio` and `io-sock`
and stops if one is missing. `scripts/deploy.sh` builds for aarch64, writes the demo settings,
the SLM file and the HMI, and copies them to `/data/midair` over ssh as root. `--rig` only marks F1
as the physical feeder in the HMI; see [BRINGUP.md](BRINGUP.md) for what else the rig needs.

`scripts/target-test.sh <pi>` checks the processes under SLM, the four security-policy refusals,
`kill -9` of `feederd` and of `lockoutd` under SLM, and the HMI on port 8080. It writes
`evidence/target/<pi>/target-test.txt` (one `PASS`/`FAIL` line per check, ending
`N passed, M failed`), `processes.txt`, `hmi-state.json` and `slog2-lockoutd.txt`, and exits non-zero
on any failure. Its refusal checks need the MIDAIR security types, so they are meant for route A;
on the Quick Start Target Image without MIDAIR's policy, expect them to fail (not tried).

## 12. Regenerate every number (optional)

```sh
make evidence                       # scripts/make-evidence.sh: several hours
scripts/make-evidence.sh --quick    # skips the fault campaign and the soak
python3 tools/check_claims.py
```

`make evidence` rewrites files under `evidence/` that the documents quote. It never reads
`data/heldout/` for tuning; the held-out set is hashed in `evidence/HELDOUT.sha256`.

## Where next

- Something failed: [TROUBLESHOOTING.md](TROUBLESHOOTING.md).
- The table-top rig: [BRINGUP.md](BRINGUP.md).
- Showing it to people: [DEMO_RUNBOOK.md](DEMO_RUNBOOK.md).
