# MIDAIR progress

Legend: `- [ ]` to do, `- [x]` done and tested, `- [B]` blocked (reason given).
Order follows the build order. Sections 16 and 18 come last.

## 1. Setup
- [x] 1.1 Inspiration folder cloned and read-only
- [x] 1.2 QNX platform facts read; QNX-specific rules recorded in BUILD_LOG
- [B] 1.3 Install QNX SDP 8.0 (qcc available on the host): needs Prashant's myQNX account and the QNX Software Center login (licence is per user)
- [B] 1.4 Pi 5 QSTI flashed, SSH works, `pidin` shows `rpi_gpio` and `io-sock`: needs hardware (Raspberry Pi 5 + microSD) and the QSTI download (myQNX login)
- [B] 1.5 QEMU QNX image builds and boots: needs the SDP (mkqnximage) or the QSTI QEMU image, both behind the myQNX login; scripts are written so it is one command once installed

## 2. Repo skeleton
- [x] 2.1 Directory layout, Apache-2.0 LICENSE, short README, third_party/README.md
- [x] 2.2 Host CMake build (C11, -Wall -Wextra -Werror), QNX toolchain files for aarch64 and x86_64
- [x] 2.3 Unit test runner (ctest + pytest) and CI workflow (host build, tests, check_claims)
- [x] 2.4 QNX API declaration check (compiles the `__QNX__` code paths against declared QNX 8.0 signatures)

## 3. Prior art
- [x] 3.1 Read the independent claims of both patents and the public methods; write docs/PRIOR_ART.md
- [x] 3.2 Final detector interface (`detect/break_iface.h`, swappable `break_*.c`)

## 4. Codecs
- [x] 4.1 `qnx/common/sv.[ch]`: 9-2LE encode/decode, zero allocation, golden frames
- [x] 4.2 `qnx/common/goose.[ch]`: GOOSE encode/decode for TRIP, BKR, VPRES; retransmission schedule; golden frames
- [x] 4.3 `crc32.[ch]`, `timeutil.h`, `msgs.h`
- [x] 4.4 Fuzz harnesses for both decoders, 10 minutes each with sanitizers, logs in evidence/fuzz/
- [x] 4.5 Interop: our frames decoded by an independent IEC 61850 implementation and theirs by ours, logs in evidence/interop/

## 5. Simulator and svpub
- [x] 5.1 IEEE 13/34/123 feeder models loaded with OpenDSS; pre/post phasors at the relay and far ends
- [x] 5.2 Scenario JSON schema with seeds, all event types (break, load step, motor start, capacitor, DER trip, fuse, cold-load pickup)
- [x] 5.3 Waveform synthesis at 4 kHz (harmonics, noise, CT/VT error, arc burst, fall timing, Emanuel ground arc)
- [x] 5.4 `host/svpub` (C): multi-feeder SV publisher with absolute-time pacing, VPRES GOOSE, linecheck probe answers
- [x] 5.5 Dataset generation: dev (IEEE 13) and heldout (IEEE 34/123), heldout hashed in evidence/HELDOUT.sha256, tuning guard
- [B] 5.6 Real vegetation high-impedance fault recordings converted for held-out ground-stage replay: converter done and tested (`host/sim/vegetation.py`); the data itself is not reachable without an account: the Victorian data site's S3 bucket returns NoSuchBucket (2026-12-14) and the compiled HDF5 is on Kaggle behind a login. Prashant: download `hif_vegetation_dataset.h5` from kaggle.com/dougpsg/highimpedance-vegetation-fault-data-set, set MIDAIR_VEG_H5, then add `recorded:<id>` break scenarios to heldout

## 6. Detection library
- [x] 6.1 `dft.c` recursive one-cycle DFT, `seqcomp.c` symmetrical components, residual energy, memory phasors (tests vs numpy and hand examples)
- [x] 6.2 `oc51.c` 50/51 and 50N/51N with IEC standard inverse (table tests)
- [x] 6.3 `break_far.c` / `break_single.c` break state machine with deadline and fire-season fallback (table-driven tests)
- [x] 6.4 `hif.c` second-layer ground fault detector and `features.c` feature vector
- [x] 6.5 Host replay tool and Python ctypes binding (same object code)
- [x] 6.6 Baselines: 51+51N relay, published single-ended ratio method, MIDAIR single-ended, MIDAIR full
- [x] 6.7 First dev-set results in evidence/dev/

## 7. samplerd and minimal feederd
- [x] 7.1 `ring.h` SPSC shared-memory ring with acquire/release atomics (tests incl. a two-process test)
- [x] 7.2 `samplerd`: BPF capture (QNX) and AF_PACKET/pcap capture (host), APPID routing, smpCnt continuity, pulses
- [x] 7.3 `feederd` running the detect library on its ring, status block, `--selftest`
- [x] 7.4 Lost-sample measurement at 1 and 8 feeders (host build, labelled)
- [B] 7.5 Lost-sample measurement at 1 and 8 feeders on the QNX target — needs hardware: QNX SDP 8.0 build and a Pi 5 or QEMU target to run `scripts/target-test.sh lost`

## 8. lockoutd and /dev/breaker
- [x] 8.1 Lock state machine, close rules and refusal codes (OS-free, tested)
- [x] 8.2 Lock file: two alternating copies, generation + CRC32, fsync before ack, boot recovery ("unknown is locked")
- [x] 8.3 `/dev/breaker/F1..F8` resource manager with `secpol_resmgr_attach`, `_NTO_CHF_DISCONNECT`, devctl codes; host transport
- [x] 8.4 BLIND on disconnect, fire-season action, GOOSE TRIP publisher with retransmission, GPIO hardwired trip
- [x] 8.5 End-to-end host test: feederd trips, lockoutd persists, kill feederd -> BLIND, refusals

## 9. Firmware
- [x] 9.1 ARM toolchain on the host; shared codec builds for Cortex-M7 and Cortex-M0+
- [x] 9.2 Station box: SPWM sine source, 4 kHz ADC trigger, SV publisher, ground-truth slots
- [x] 9.3 Station box: GOOSE TRIP subscriber, relay + driver disable, TAL supervision, BKR publish, independent timing log
- [x] 9.4 Far-end node: 3-channel ADC, half-cycle RMS, VPRES GOOSE over W5500 MACRAW
- [B] 9.5 Flash and bench-test both boards (needs hardware: NUCLEO-H743ZI2, W5500-EVB-Pico, DRV8313 rig; flash `scripts/build-fw.sh` images, check pins against UM2407, calibrate with `zero`/`cal`)

## 10. Physical line
- [x] 10.1 Hardware docs: hardware/BOM.md, hardware/WIRING.md, safety notes
- [B] 10.2 Build the table-top line and run first live drops (sim + physical together) (needs hardware: the parts in hardware/BOM.md, wired per hardware/WIRING.md)

## 11. edged, linecheck, recorder
- [x] 11.1 `edged`: VPRES freshness per feeder, lost/late counters, shared block
- [x] 11.2 `linecheck`: pre-close probe sequence, PASS/FAIL with missing phase and likely span; sim answers
- [x] 11.3 `recorder`: rolling 2 s pre / 3 s post, COMTRADE .cfg/.dat + event.json, checked with a COMTRADE reader

## 12. Security, supervision, image
- [x] 12.1 Security policy file with all MIDAIR types and the four required refusals
- [x] 12.2 SLM configuration (lockoutd first, restart on death, one feederd per feeder)
- [B] 12.3 Image build files (Pi 5 and QEMU) with lockoutd before io-sock and wdtkick: needs QNX SDP 8.0 (mkqnximage, mkifs, qcc) and the Pi 5 BSP build file; scripts written, BSP edit tested on a sample
- [x] 12.4 CPU pinning (runmask), SCHED_FIFO priorities, mlockall, slog2 in every process
- [B] 12.5 On-target refusal tests, policy enforced at boot: needs QNX SDP 8.0 and a booted target (QEMU or Pi 5); run scripts/target-test.sh HOST

## 13. Storm-maker
- [x] 13.1 Scenario language with physical ranges and the physics validator
- [x] 13.2 CMA-ES optimiser over the decision margin
- [x] 13.3 Shrinker (deterministic), regression files with explanation, COMTRADE and detector hash
- [x] 13.4 LLM proposer (claude headless / API / --no-llm) for scenario families
- [x] 13.5 Storm loop on dev only, detector fixes, report.json with held-out before/after; heldout guard test

## 14. Labeller
- [x] 14.1 Training on dev + regressions, held-out confusion matrix
- [x] 14.2 C inference + `labeller_weights.h` export, host-vs-C equivalence on 1,000 vectors
- [B] 14.2b needs QNX SDP 8.0 and a target: run `labeller --vectors vectors.bin` on QEMU/Pi 5 and save the line in `evidence/labeller/`
- [x] 14.3 `labeller` process (priority 8, core 0, no channel to lockoutd)

## 15. crewd and HMI
- [x] 15.1 `crewd`: static files + WebSocket at 10 Hz, crew tokens, close requests only
- [x] 15.2 HMI shell (React + Vite + TS), live state client, Network screen
- [x] 15.3 Fall clock screen
- [x] 15.4 Phasors and waveforms screen
- [x] 15.5 Events screen with decision path in words and COMTRADE download
- [x] 15.6 Lockout panel with two-person release and refusal reasons
- [x] 15.7 Crew ticket (phone, printable)
- [x] 15.8 Evidence screen and coverage map screen

## 16. Monolith, faults, soak, physical, coverage
- [x] 16.1 Monolith build (`-DMIDAIR_MONOLITH=ON`): same modules, one process
- [x] 16.2 Fault campaign script (9 faults x 50) and results, isolated vs monolith (host build, labelled)
- [B] 16.3 Fault campaign on the QNX target: needs QNX SDP 8.0 and a target; build with -DMIDAIR_FAULT_HOOKS=ON, monolith arm via qnx/image/slm-*-mono.xml, run the same faults under SLM
- [x] 16.4 Detector soak: 8 feeders x 24 h of simulated switching and storms
- [B] 16.5 Real-time 24 h soak on the target: needs the Pi 5 with the MIDAIR image (12.x)
- [x] 16.6 Coverage map on IEEE 34/123 with the blind zone
- [B] 16.7 Physical campaign: 100 drops, 100 non-break events, 20 power cuts, slow-motion clips: needs the rig (10.2) and the boards (9.5)

## 17. Evidence, claims, docs
- [x] 17.1 `make evidence` regenerates every number
- [x] 17.2 `tools/check_claims.py` green on README and Devpost text
- [x] 17.3 docs: ARCHITECTURE, HAZARDS, REQUIREMENTS, PROTOCOL, CLAIMS, WHERE_QNX
- [x] 17.4 README complete (demo, numbers, why RTOS, where QNX code is, build/run, hardware, results, non-claims, licence)
- [x] 17.5 Scripts: build-qnx.sh, deploy.sh, target-test.sh, run-qemu.sh, make-evidence.sh (run-qemu's target half needs the SDP: see D1)

## 18. Video and Devpost
- [x] 18.1 Video script and shot list (section 17 direction)
- [x] 18.2 Video rendered from code (`video/make_film.sh` -> `video/out/midair.mp4`, 2:55, -14 LUFS, captions burned): the real HMI from the host build on a simulated feeder plus built 3D scenes, all labelled; no rig footage. Uploading is S7 (Prashant's YouTube account); a rig cut waits for 16.7
- [x] 18.3 Devpost text in docs/DEVPOST.md (numbers checked by check_claims)

## Submission checklist (section 16)
- [B] S1 Public repo created after the submission period opened, licence in About panel: Prashant publishes the repo (rule: ask before publishing)
- [B] S2 README names QNX SDP 8.0, Pi 5, QEMU x86_64, qcc version, exact build/run steps, expected output: all but the qcc version line, which needs the QNX SDP 8.0 (`scripts/build-qnx.sh` writes it to build-qnx-<arch>/qcc-version.txt); paste it into the README
- [x] S3 "Where the QNX code is" table with file:function for every QNX API
- [x] S4 No QNX-vs-other-OS numbers anywhere (code, docs, images, history, video)
- [x] S5 check_claims.py green; every Devpost number appears in README and evidence
- [x] S6 Negative result published (coverage blind zone + storm cases still failing)
- [B] S7 Video public on YouTube, under 3:00, no third-party logos or unlicensed music: the film is ready (`video/out/midair.mp4`, music composed in code, no logos); Prashant uploads it from his account (`video/youtube.md`)
- [x] S8 Category and bonus prize selected with one-sentence reason
- [x] S9 Page, README and video use the same numbers and one-line pitch
- [x] S10 No credit lines and no AI attribution lines
- [x] S11 Final collision check on Devpost

## Definition of done (section 18)
- [B] D1 A judge boots the QEMU image with one command and watches a simulated break trip before landing, from the README alone: `scripts/run-qemu.sh` is written and its host half is tested (`scripts/demo-host.sh`); building and booting the image needs the QNX SDP 8.0
- [B] D2 The physical rig drops a wire 100 times with published results: needs the rig (16.7)
- [x] D3 Every claim recomputes from evidence/
- [B] D4 Security policy refusals and lockout survival tests pass on the Pi: needs the SDP and the Pi (12.5)
- [x] D5 The HMI looks like a product a utility would buy
