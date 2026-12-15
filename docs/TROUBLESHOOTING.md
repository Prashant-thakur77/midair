# MIDAIR troubleshooting

One table per area. Each row starts from what you see, names the likely cause, the check that
confirms it, and the fix. Quoted messages are the program's own strings; the file that prints each
is named so you can read the code around it. Where a cause is a guess the code cannot confirm, the
row says so.

Areas: [build](#build) · [tests](#tests) · [host demo](#host-demo) ·
[QNX target and QEMU](#qnx-target-and-qemu) · [`/dev/breaker` refusals](#refusal-codes) ·
[SLM restarts](#slm-restarts) · [rig firmware and LEDs](#rig-firmware-and-leds) ·
[website](#website)

> [!WARNING]
> **Low voltage only.** No fix in this file involves mains. If a rig problem tempts you toward a
> bigger supply, stop and read [hardware/SAFETY.md](../hardware/SAFETY.md).

## Build

| Symptom | Likely cause | Check | Fix |
|---|---|---|---|
| `CMake 3.20 or higher is required` | CMake older than `cmake_minimum_required(VERSION 3.20)` in `CMakeLists.txt` | `cmake --version` | Install CMake 3.20 or newer |
| A warning stops the build (`error: ... [-Werror=...]`) | `CMakeLists.txt` adds `-Wall -Wextra -Werror -Wshadow -Wstrict-prototypes -Wmissing-prototypes`; a newer or different compiler warns on something | The first `error:` line names the file and the warning | Fix the code the warning points at. Do not remove `-Werror` (a code rule in `docs/ARCHITECTURE.md` section 1) |
| Sanitizer build fails to link (`-fsanitize=address,undefined`) | The compiler's ASan/UBSan runtime is not installed | `cmake -S . -B build-asan -DMIDAIR_SANITIZE=ON` output | Install the compiler's sanitizer runtime package, or skip `make asan` locally (CI runs it) |
| `build-qnx: QNX SDP 8.0 not found. Source <sdp>/qnxsdp-env.sh (sets QNX_HOST, QNX_TARGET).` | SDP environment not sourced (`scripts/build-qnx.sh`) | `echo $QNX_HOST $QNX_TARGET; ls $QNX_HOST/usr/bin/qcc` | `source <sdp>/qnxsdp-env.sh` in the same shell |
| `usage: scripts/build-qnx.sh [aarch64\|x86_64]` | Wrong architecture word (`scripts/build-qnx.sh`) | The argument | `aarch64` for the Pi 5, `x86_64` for QEMU |
| `lockoutd` built for the Pi logs `built without the rpi_gpio client; --gpio drives no pin` | `MIDAIR_RPI_GPIO_INCLUDE` was not set at build time, so the hardwired trip output is compiled out (`qnx/lockoutd/lockoutd.c`, `scripts/build-qnx.sh`) | `/data/midair/log/lockoutd.log` on the Pi | Rebuild with `export MIDAIR_RPI_GPIO_INCLUDE=<dir holding sys/rpi_gpio.h>` and redeploy. The header is not in this repository (its licence does not allow copying it) |
| `scripts/build-fw.sh` fails at `fetch-fw-deps.sh` with `checksum mismatch for ...` | A download differs from the SHA-256 pinned in `scripts/fetch-fw-deps.sh` (partial download, or the archive changed upstream) | `ls -l .deps/dl/` | Delete the named file in `.deps/dl/` and run again. If it still differs, stop: do not edit the checksum to make it pass |
| `scripts/build-fw.sh` cannot download | No network, or a proxy | `curl -I https://developer.arm.com` | Fetch on a networked machine and copy `.deps/` over |

## Tests

| Symptom | Likely cause | Check | Fix |
|---|---|---|---|
| `3 skipped`; `-rs` shows `hmi dependencies not installed (cd hmi && npm ci)` | `hmi/node_modules` missing (`tests/py/test_hmi.py`). Expected on a fresh clone (`evidence/quickstart/05b-pytest-skips.txt`) | `ls hmi/node_modules` | `cd hmi && npm ci`, then rerun pytest |
| Skips with `needs a host build and unshare -rn` or `needs unshare -rn and a host build` | No `build/` yet, or user namespaces are not allowed (`tests/py/test_pipeline.py`, `test_pipeline_e2e.py`, `test_demo.py`) | `ls build/qnx/lockoutd; unshare -rn true; echo $?` | Build first (`make build`). If `unshare -rn` fails, allow unprivileged user namespaces on that machine (your distribution's policy), or run these tests in CI |
| `ImportError` or `ModuleNotFoundError` for `opendssdirect`, `cmaes`, `comtrade` ... | `requirements.txt` not installed for the Python that runs pytest | `python3 -c "import opendssdirect, cmaes, comtrade"` | `python3 -m pip install -r requirements.txt` with the same `python3` |
| A test that touches `data/heldout` fails with an error from the guard | The held-out guard (`host/sim/guard.py`) blocks any open of `data/heldout` after tuning starts. This is intended | The traceback names `guard` | Do not work around it. Tuning, the storm-maker and the labeller's training must never read held-out data |
| `check_claims: ... N problems`, lines starting `MISMATCH  <file>:<line> <key>: text says '...', evidence gives '...'` | A document's tagged number differs from what its evidence file now gives (`tools/check_claims.py`) | The line names the file, the line and the key | If the evidence changed on purpose, `python3 tools/check_claims.py --write` refills every tagged value from the evidence, then review the diff. Never type the value by hand |
| `MISMATCH ... cannot recompute (...)` | The evidence file the key reads is missing or unreadable | `tools/claims_registry.py` names the file for that key | Regenerate it (`make evidence`, or the stage of `scripts/make-evidence.sh` that writes it) |
| `UNKNOWN   <file>:<line> <key>: no recompute function` | A claim tag uses a key with no function in `tools/claims_registry.py` | `grep -n "<key>" tools/claims_registry.py` | Fix the key's spelling, or add the function that reads its evidence |
| `NOT IN README  docs/DEVPOST.md:<line> <key>` | Every number in `docs/DEVPOST.md` and `video/SCRIPT.md` must also be in `README.md` | `grep -n "<key>" README.md` | Add the claim to the README, or remove it from the other document |
| `ok` lines for every claim but the count of claims differs from the quickstart transcript | Documents gained or lost tagged numbers since the transcript | none needed | Only `0 problems` and exit status 0 matter |

## Host demo

| Symptom | Likely cause | Check | Fix |
|---|---|---|---|
| `unshare: ... Operation not permitted` before anything else | Unprivileged user namespaces are disabled or restricted on this machine (`host/eval/demo.py` runs itself under `unshare -rn`) | `unshare -rn true; echo $?` | Allow unprivileged user namespaces for your user (distribution policy), or run the demo on a machine that allows them. Do not run the demo as root to get round it |
| `demo: the relay's control-room server (crewd) does not answer` | `crewd` did not start or died (`host/eval/demo.py`) | The demo's temporary directory holds each process's log (`crewd.log`, `lockoutd.log`, ...) while it runs; `build/qnx/crewd --selftest` | Rebuild (`make build`); run each `--selftest`; read `crewd.log` for `cannot listen on port ...` |
| `demo: the relay does not hear the breaker IED (check the interface)` | `samplerd` gets no BKR frames from `svpub` on the veth pair, so `lockoutd` keeps the breaker unhealthy (`host/eval/demo.py`) | `samplerd.log` for `cannot open v1: ...` | Usually a namespace or packet-socket problem on this host; run `tests/py/test_svpub.py` to see the svpub path on its own |
| `demo: not every feeder closed: {...}` | A close was refused; the dictionary shows each feeder's lock state | The crew lines above it (`tokens`, `linecheck`, or a refusal name) | Look the refusal up in [Refusal codes](#refusal-codes). `blind` means a `feederd` did not connect: read `feederd<N>.log` for `settings ... bad line` |
| `demo: dev scenario <id> not found` | `data/dev/scenarios/` incomplete (`host/eval/demo.py`) | `ls data/dev/scenarios \| wc -l` | Restore the directory from git (`git checkout -- data/dev/scenarios`) |
| The demo takes much longer the first time | It renders the dev waves on a cache miss (`host/eval/runner.py`, cache in `data/dev/waves/`) | `ls data/dev/waves` | Expected once. Later runs reuse the cache |
| The printed milliseconds differ from the committed `evidence/demo/host.json`, and the claims check then fails on `demo.host.dead_before_ground` | The host is not real-time; a loaded machine can shift the sample-clock timeline | `git diff evidence/demo/host.json` | `git checkout -- evidence/demo/host.json` to keep the committed run. In the recorded quickstart run the file came out identical (`evidence/quickstart/06b-demo-git-status.txt`) |
| `http://127.0.0.1:8080/` does not open in your browser | The relay runs inside the demo's own network namespace, and the plain demo stops after its timeline | none needed | Run `scripts/demo-host.sh --stay`: the relay keeps running and its control room is carried to your machine's 127.0.0.1:8080 until Ctrl-C. If 8080 is taken, `python3 -m host.eval.demo --local --stay --port 8090` |

## QNX target and QEMU

Nothing in this section has been seen on a target yet (`docs/PROGRESS.md` items 1.3 to 1.5, 12.3,
12.5): the causes come from the scripts and the code.

| Symptom | Likely cause | Check | Fix |
|---|---|---|---|
| `build-qemu-image: mkqnximage not found: source qnxsdp-env.sh` | SDP not sourced (`scripts/build-qemu-image.sh`) | `command -v mkqnximage` | `source <sdp>/qnxsdp-env.sh` |
| `stage: hmi/dist is missing; build it with: cd hmi && npm ci && npm run build` | The image build and `scripts/deploy.sh` stage the HMI (`host/hmi/stage.py`) | `ls hmi/dist/index.html` | Build the HMI as the message says |
| `make-policy: qnx/image/secpol/system-qemu.policy is missing. Record it once on the target:` (or `system-rpi5.policy`) | The enforced image needs the system part of the policy, recorded once with `secpolgenerate` (`scripts/make-policy.sh`). Not in the repository | `ls qnx/image/secpol/` | Build with `--open`, boot, run `scripts/target-test.sh <host> --demo` while the host plays the demo, copy `/dev/secpolgenerate/policy` to the named file, delete its `midair_*` rules ([QUICKSTART.md](QUICKSTART.md#10-qemu-qnx-80-x86_64)) |
| `make-policy: ... has midair_* rules: remove them (midair.policy is the only source)` | The recorded system policy still contains MIDAIR's own rules | `grep -n midair_ qnx/image/secpol/system-*.policy` | Delete those lines; `qnx/image/secpol/midair.policy` is the only source of MIDAIR rules |
| `make-policy: secpolcompile not found (source qnxsdp-env.sh); ... policy.txt is ready` | SDP not sourced; the text policy is written but not compiled | `command -v secpolcompile` | Source the SDP and run `scripts/make-policy.sh qemu` (or `rpi5`) again |
| `build-qemu-image: slm not found under $QNX_TARGET/x86_64` | The SDP install has no x86_64 `slm` binary | `find $QNX_TARGET/x86_64 -name slm` | Install the SLM package for x86_64 in the QNX Software Center |
| `run-qemu: no image in build-image/qemu/vm: run scripts/build-qemu-image.sh first` | No image built (`scripts/run-qemu.sh`) | `ls build-image/qemu/vm` | Build the image |
| `run-qemu: build/host/svpub missing: build the host tools first` | The host build is needed for `svpub` | `ls build/host/svpub` | `cmake -S . -B build && cmake --build build -j` |
| `run-qemu: QEMU exited; see build/qemu/console.log` | QEMU failed to start or the image did not boot | `build/qemu/console.log` | Read the console log; rebuild the image |
| `run-qemu: no IP from mkqnximage --getip after 120 s` | The VM has no network address (DHCP) | `build/qemu/console.log` for the network start | Check the host's QEMU networking; `MIDAIR_QEMU_IF` sets the station-bus interface if the route lookup picks the wrong one |
| `run-qemu: crewd does not answer on <IP>:8080` | MIDAIR did not start under SLM, or `crewd` died | Console log: `MIDAIR: supervised processes (pid uid name)` is followed by the process list (`qnx/image/qemu/post_start.custom`); is `crewd` in it? | Log in and read `/data/midair/log/crewd.log` and `slog2info` |
| `sudo` prompt during `run-qemu.sh`, then nothing plays | `svpub` sends raw Ethernet frames on the host, which needs root (`scripts/run-qemu.sh`) | `sudo -v` | Enter the password once; `host.eval.demo --sudo` then uses `sudo -n` |
| `build-rpi5-image: the BSP build file does not start wdtkick; ...` | MIDAIR keeps the hardware watchdog and refuses a BSP file without it (`scripts/build-rpi5-image.sh`) | `grep -n wdtkick <bsp build file>` | Use the BSP's own build file that starts `wdtkick` |
| `build-rpi5-image: no rpi_gpio start line in the BSP build file` / `no io-sock start line found to move` | The BSP file differs from the one the editor expects (`qnx/image/rpi5/edit_build.py`) | `grep -n "rpi_gpio\|io-sock" <bsp build file>` | Use the Pi 5 BSP's image build file; do not hand-edit around the check |
| `samplerd.log`: `cannot open cgem0: ...` (Pi) or `cannot open vtnet0: ...` (QEMU) | Wrong interface name, or `/dev/bpf` refused by the policy (`qnx/samplerd/samplerd.c`; interface from `qnx/image/slm-*.xml`) | `ifconfig` on the target; `target-test.txt` line `refusal 3: samplerd type may open /dev/bpf` | Fix the interface in `qnx/image/gen_slm.py` and regenerate; if refused, the policy is wrong (`midair.policy`, `/dev/bpf` access list) |
| `lockoutd.log`: `cannot open cgem0 for GOOSE yet (...): retrying every second; the hardwired trip line holds every feeder open meanwhile` | Expected for a moment on the Pi: `lockoutd` starts before `io-sock` (`qnx/lockoutd/lockoutd.c`) | It should be followed by a `goose_up` event | If `goose_up` never comes, `io-sock` did not start: check SLM's `io-sock` component |
| `lockoutd.log`: `attach /dev/breaker/F<n>: ...` | `secpol_resmgr_attach` refused: the policy does not allow `midair_lockout_t` to attach that path, or `lockoutd` is not running with that type (`qnx/lockoutd/lockoutd_qnx.inc`) | `pidin -F '%a %U %N'` shows uid 2001; `processes.txt` from `target-test.sh` | Check `allow_attach` for `/dev/breaker/F1..F8` in `qnx/image/secpol/midair.policy` and that SLM starts `lockoutd` with `<SLM:type>midair_lockout_t</SLM:type>` |
| A process's start line says `mlockall refused, SCHED_FIFO refused, runmask not applied` | The process lacks the abilities for real-time set-up (`qnx/common/rt.c`). Normal on the host build as an ordinary user; on the target it means the security type's abilities are wrong | The process's log in `/data/midair/log/` | Check the ability rules for that type in `midair.policy` (each type's priority is capped at its own SCHED_FIFO priority) |
| `feederd_F<n>.log`: `F<n>: settings /data/midair/etc/feeders.conf: bad line <k>` (or `missing`) | The settings file is malformed or absent (`qnx/feederd/feederd.c`) | Line `<k>` of the file | Regenerate with `python3 -m host.eval.target_conf --out <dir>` and redeploy |
| `edged.log`: `... bad line <k> (want: F<feeder> node <n> phases <1..7> vthr <volts>)` | `farend.conf` malformed (`qnx/edged/edged.c`) | Line `<k>` | Fix the line; `linecheck` reads the same file |
| `linecheck.log`: `VPRES table: ...: every request will FAIL` | `samplerd`'s VPRES table does not exist yet or cannot be mapped (`qnx/linecheck/linecheck.c`) | Is `samplerd` running? | Start order comes from SLM; once `samplerd` is up, restart `linecheck` (SLM restarts it if it dies) |
| `target-test.txt`: `FAIL refusal ...` lines | The policy is not enforced as written, or the image was built with `--open` (`scripts/target-test.sh`) | `ls /dev/secpolgenerate` on the target (present on an open-policy image) | Rebuild without `--open`. On the Quick Start Target Image without MIDAIR's policy these checks are expected to fail (not tried) |
| `target-test.txt`: `FAIL crewd serves the HMI, live state, site and evidence (coverage.json: <code>)` | The HMI or its evidence files were not staged | `curl http://<host>:8080/` | Build `hmi/dist`, run `make evidence` (or at least the coverage stage), redeploy |
| `bkrctl` prints `{"result":-1000,"reason":"open_refused_or_no_lockoutd","state":0}` and exits 2 | `lockoutd` is not running, or the policy refused the open (a root shell with no MIDAIR type is refused by design: refusal 4 in `scripts/target-test.sh`) | `pidin \| grep lockoutd` | Run `bkrctl` the way `target-test.sh` does: `on -T midair_crew_t -u 2007:2000 /data/midair/bin/bkrctl status 1` |
| On the Quick Start Target Image, SLM starts a second `io-sock` | `slm-rpi5.xml` includes an `io-sock` component because the MIDAIR boot image removes the BSP's own start; the QSTI already started one (`scripts/deploy.sh` uses the same file). Not tried | `pidin \| grep io-sock` | Not resolved in the repository. Prefer the MIDAIR boot image (QUICKSTART route A) |

## Refusal codes

`lockoutd` answers every `/dev/breaker` command with 0 or a negative code from
`qnx/common/bkr.h`. The same code appears as a number in `lockoutd`'s log
(`"result":<code>` or `"reason":<code>`), as a word from `bkrctl` (`qnx/tools/bkrctl.c`), and as a
sentence on the HMI and the crew ticket (`cw_refusal_words()` in `qnx/crewd/cw_proto.c`). Close
rules are checked in a fixed order in `qnx/lockoutd/lock_core.c`: feeder number, state, PIN, then
(after the confirmation is recorded) blind, crew count, breaker health, line check.

Two codes are also the normal answers of a correct close: the first crew confirmation returns
`MIDAIR_REFUSE_TOKENS` ("Recorded. A second, different crew member must confirm within 60
seconds."), and the second returns `MIDAIR_REFUSE_LINECHECK` with the feeder in
`CLOSE_PENDING_TEST` ("Two crew agree. The line check is running now ..."). The close happens when
the line check passes. Only a `MIDAIR_REFUSE_LINECHECK` with any other state is a refusal.

| Code | `bkrctl` word | Meaning (`qnx/common/bkr.h`) | What the HMI says (`qnx/crewd/cw_proto.c`) | What the operator does |
|---|---|---|---|---|
| `0` | `accepted` | Accepted | "Closed. Both crew confirmed and the line check passed." | Nothing; watch the breaker close |
| `MIDAIR_REFUSE_ROLE` (-1) | `role` | This connection may not send this command (a crew screen sending a trip, a feederd sending a close, a role claimed from the wrong uid) | "Refused: this station may not send that command." | Not an operator error. If it appears in the log without anyone testing refusals, something is calling `/dev/breaker` in the wrong role: check `lockoutd.log` `refuse` events (`uid`, `role`) and report it |
| `MIDAIR_REFUSE_STATE` (-2) | `state` | A close was asked but the feeder is not tripped or locked; or a probe or line-check result arrived with no test pending | "Refused: the feeder is not tripped or locked, so there is nothing to close." | Check the feeder's state on the Lockout screen; it is probably already closed. Nothing to do |
| `MIDAIR_REFUSE_TOKENS` (-3) | `tokens` | Fewer than two different crew confirmations in 60 s (`LK_TOKEN_WINDOW_NS`, `qnx/lockoutd/lock_core.h`). The same person twice never counts | "Recorded. A second, different crew member must confirm within 60 seconds." | A second, different crew member confirms within 60 s. After 60 s the first confirmation expires: start again |
| `MIDAIR_REFUSE_LINECHECK` (-4) | `linecheck` | No line-check PASS in the last 10 s (`LK_LINECHECK_WINDOW_NS`). With state `CLOSE_PENDING_TEST` it means the test is running | Pending: "Two crew agree. The line check is running now: the feeder closes only if the far end sees every phase." Otherwise: "Refused: the line check has not passed in the last 10 seconds. The far end does not see every phase, so the wire may still be down." | If pending, wait. If the feeder went back to LOCKED (cause 102, line check failed), the far end did not see every phase: send the crew to the span the ticket names, and do not retry until the line is repaired. If the far-end node itself is dead, see [Rig](#rig-firmware-and-leds) |
| `MIDAIR_REFUSE_BLIND` (-5) | `blind` | The feeder's relay process (`feederd`) is not connected, so the feeder is unprotected | "Refused: the feeder's relay is blind (its process is not running). Closing without protection is not allowed." | Wait for SLM to restart `feederd` (see [SLM restarts](#slm-restarts)). If it stays blind, read `/data/midair/log/feederd_F<n>.log` |
| `MIDAIR_REFUSE_FEEDER` (-6) | `feeder` | Bad feeder number, or not this connection's feeder (a `feederd` may only trip its own feeder) | "Refused: no such feeder." | Check the feeder number. From a `feederd`, it means a wrong `--feeder` argument in the SLM file |
| `MIDAIR_REFUSE_STORAGE` (-7) | `storage` | The lock file could not be written, so a change toward closing was undone (`qnx/lockoutd/lockoutd.c`). A trip still goes ahead and both copies are wiped, so the next boot locks every feeder | "Refused: the lock file could not be written, so nothing was changed." | Do not keep retrying. Check the storage holding `/data/midair/lock/` (full, read-only, failing card); `lockoutd.log` has `storage_error` with the `errno`. Fix the storage, then close again with two crew |
| `MIDAIR_REFUSE_BAD` (-8) | `bad` | Malformed request (wrong size, unknown command, unknown role) | "Refused: the request was malformed." | Not an operator error. Report it with the log line; it means a client and `lockoutd` disagree on the message format (different builds) |
| `MIDAIR_REFUSE_PIN` (-9) | `pin` | Crew PIN does not match this crew number (`crew.txt`) | "Refused: the PIN does not match this crew number." | Re-enter the PIN. After 5 wrong PINs in 60 s `crewd` stops forwarding close requests for 60 s (`PIN_FAIL_N`, `qnx/crewd/crewd.c`): "Refused: too many wrong PINs. Close requests are paused for a minute." |
| `MIDAIR_REFUSE_BREAKER` (-10) | `breaker` | The breaker IED is unhealthy or not answering: never heard from, reports itself unhealthy, or silent for 3 s (`BKR_STALE_NS`, `qnx/lockoutd/lockoutd.c`). Checked before the line check, so no probe goes through an IED that cannot be heard | "Refused: the breaker is not answering or reports itself unhealthy." | Check the station box and the switch: is its BKR GOOSE on the bus ([BRINGUP.md](BRINGUP.md) stage 3)? `lockoutd.log` has `breaker_health` events |
| `IPC_ERR_LINK` (-1000) | `no_lockoutd` | `lockoutd` cannot be reached (for example while SLM restarts it). Not a refusal code: `qnx/common/ipc.h` | "Refused: the lockout process is not reachable. The feeder stays as it is." | Wait a few seconds and try again; see [SLM restarts](#slm-restarts). A trip decided meanwhile is held by `feederd` and resent every 5 ms (`TRIP_RETRY_NS`, `qnx/feederd/feederd.c`) |

`crewd` adds its own refusals before anything reaches `lockoutd` (`qnx/crewd/crewd.c`):
"Refused: a PIN is 4 to 8 digits." and "Refused: too many requests from this screen. Wait 10
seconds." (at most 4 close requests per screen in 10 s, `CLOSE_RATE_N`).

Lock states and causes in `bkrctl status` and `/api/state`: state 0 `CLOSED_OK`, 1 `TRIPPED`,
2 `LOCKED`, 3 `CLOSE_PENDING_TEST` (`qnx/common/bkr.h`); cause 100 no valid lock file at boot,
101 relay went blind in fire season, 102 line check failed (`qnx/lockoutd/lock_core.h`), lower
numbers are the detector's causes (`qnx/detect/md_types.h`).

## SLM restarts

SLM is started with `on -T slm_t ... slm -R 20/min <slm.xml>` (`qnx/image/qemu/post_start.custom`,
`qnx/image/rpi5/midair-start.build`); every component has `<SLM:repair>restart</SLM:repair>`
and `lockoutd` comes first (`qnx/image/slm-*.xml`, generated by `qnx/image/gen_slm.py`). See the
SLM documentation for what `-R` does when a component keeps dying.

| Symptom | Likely cause | Check | Fix |
|---|---|---|---|
| A feeder shows BLIND; `lockoutd.log` has `feederd_disconnected` | That feeder's `feederd` died; the kernel's disconnect pulse told `lockoutd` | `bkrctl status <n>` shows `"blind":1`; then `feederd_connected` when SLM has restarted it | Nothing, if it clears within seconds (`target-test.sh` checks it has cleared after a 3 s wait). If it keeps dying, read `feederd_F<n>.log`. In fire season a blind closed feeder is tripped and locked (cause 101) |
| `bkrctl` answers `open_refused_or_no_lockoutd` (exit 2) for a few seconds | `lockoutd` died and SLM is restarting it | `pidin \| grep lockoutd`; a new `boot` event in `lockoutd.log` | Wait. The new `boot` event should say `"lock_file":"valid"` and `bkrctl status` should show the same state and cause as before (the `kill -9 lockoutd` check in `target-test.sh`) |
| After a restart or power cut, `boot` says `"lock_file":"none_or_invalid"` and every feeder is LOCKED with cause 100 | Neither lock-file copy was valid (first boot, both copies corrupt, or wiped after a storage error): "unknown is locked" (`qnx/lockoutd/lockfile.c`) | `ls -l /data/midair/lock/` | Intended. Close each feeder the normal way: two crew and a passing line check. If it happens on every boot, the storage is failing |
| `boot` says `"lock_file":"io_error"` | The lock file could not be read at all | `ls -ld /data/midair/lock` (owner uid 2001, mode 700 per `scripts/deploy.sh`) | Fix the permissions or the storage; every feeder stays LOCKED until then |
| A process keeps restarting | It fails at start-up: bad argument, settings, or a refused resource | That process's log in `/data/midair/log/` and `slog2info` | Fix the cause the log names (rows in [QNX target and QEMU](#qnx-target-and-qemu)) |
| `samplerd` restarts and every feeder goes blind briefly | Expected: every feeder's relay depends on the sample rings | `lockoutd.log` | Nothing if it recovers; in fire season closed feeders trip |
| The HMI goes dark, protection continues | `crewd` died; it has no part in protection | `pidin \| grep crewd` | SLM restarts it; reload the page |

## Rig firmware and LEDs

Neither board has been flashed yet (`firmware/README.md`, "Not yet run on hardware"); the
behaviour below is what the firmware's code does. Both boards print JSON lines on serial at
115200 8N1. Settings given over serial live in RAM only (no flash write in
`firmware/station/main.c` or `firmware/farend/main.c`): after a power cycle they are back to the
code's defaults (station: feeder 1, fire season off, hardwired line wired; far end: feeder 1,
node 0, phases 7).

Station box LEDs (`firmware/station/board.h`, `apply_outputs()` in `firmware/station/main.c`):
green = main contact closed, red = open, yellow = any alarm bit set. Alarm bits
(`firmware/station/st_logic.h`): 1 TRIP dataset older than its time allowed to live, 2 hardwired
line stopped toggling, 4 no TRIP dataset since power-up. `"hw"` in `status`: 0 unknown, 1 healthy
pattern, 2 trip pattern, 3 static.

| Symptom | Likely cause | Check | Fix |
|---|---|---|---|
| No boot line on the station's serial port | Wrong port or speed, or the image is not flashed | ST-LINK virtual COM at 115200 8N1; the boot line starts `{"boot":"midair-station"` | Copy `build-fw/station/station.bin` to the `NOD_H743ZI2` drive again (`firmware/README.md`) |
| Boot line has `"link":"down"` | No Ethernet link within 5 s of power-up (`eth_init()` waits 5 s) | Switch powered? cable seated? | Power the switch first, then reset the box: speed and duplex are matched only at boot |
| Boot line has `"link":"init_failed"` | `HAL_ETH_Init` failed | Same board, another image? | Re-flash; if it repeats, the board's Ethernet (RMII) set-up needs a bench check (open item 9.5 in `docs/PROGRESS.md`) |
| Red and yellow on, `"alarms":4` or `6`, nothing closes | No relay yet: 4 = never heard a TRIP dataset, 2 = hardwired line static | `status` | Expected until the relay joins. `hw 0` clears bit 2 until the hardwired line is wired |
| Yellow on after the relay was running, `"alarms"` has bit 1 | The TRIP dataset expired: relay, `lockoutd` or the switch gone | `tcpdump` for GOOSE APPID 0x0001 ([BRINGUP.md](BRINGUP.md) stage 3) | Restore the relay or the switch. In normal season the contact stays as it is; in fire season (`fire 1`) the box opens |
| Yellow on, `"hw":3` with the Pi running | No edges on PF14 for 40 ms: opto wiring, or `lockoutd` without `--gpio`, or built without the rpi_gpio client | Logic probe on PF14; `lockoutd.log` for `built without the rpi_gpio client` | Fix the wiring per `hardware/WIRING.md`, or rebuild `lockoutd` with `MIDAIR_RPI_GPIO_INCLUDE` |
| Contact never closes although the HMI says closed | The box closes only with a live TRIP dataset, its trip bit clear, its close-permit bit set and the hardwired line not showing TRIP (`st_logic.h`); or the box's `feeder` is not the relay's feeder | `status` (`"feeder"`, `"alarms"`, `"hw"`) | `feeder 1` (or the feeder in use); wait for the TRIP dataset |
| `"sv_fail"` rising | Ethernet transmit failing | `status` twice | Check the link; reset with the switch up |
| `"overruns"` rising | The main loop missed a sample half (`adc_half()` in `firmware/station/main.c`) | `status` twice | Stop serial floods (the UART is polled in the loop); report it, it is a firmware timing problem |
| `"goose_bad"` rising | Any non-GOOSE multicast frame on the switch counts (the MAC passes all multicast) | `tcpdump -e` on the bus | Usually harmless (laptop traffic). If it rises with only MIDAIR devices on the switch, capture and decode the frames |
| `{"error":"unknown command"}` | Not one of `status`, `amp`, `freq`, `fire`, `hw`, `feeder`, `cal`, `zero`, or a value out of range (`amp` 0-1000, `freq` 45000-65000 mHz, `feeder` 1-8, channel 0-6); an out-of-range value gets the same answer (`command()` in `firmware/station/main.c`) | The line you typed | Re-type it. A good command answers with the `status` line |
| Far-end boot line `"w5500":-1` | The W5500 version register did not read 0x04: SPI wiring or the chip (`firmware/farend/w5500.c`) | W5500-EVB-Pico seated? | Re-flash `farend.uf2`; if it repeats, the board needs a bench check |
| Far-end boot line `"w5500":-2` | The MACRAW socket did not open | Reset | Power-cycle; if it repeats, bench check |
| Far-end `"link":0` | No Ethernet link (`w5500_link()`) | Cable and switch | Seat the cable |
| Far-end `"present"` stays 0 with the line energised | Wrong `phases` mask, wrong `vnom`, offsets not zeroed, or the divider and buffer wiring (`hardware/WIRING.md`) | `status`: `"rms_mv"` per phase | `zero` with the inputs at 0 V, set `vnom` to the line's nominal RMS in mV, check `phases 7` |
| Far-end `"send_fail"` rising | The W5500 transmit buffer is full | `status` twice | Check the link; reset |
| Relay never sees the far-end node | The node's `feeder`/`node` differ from `farend.conf`, so its VPRES APPID (`0x1000 + 16 x feeder + node`, `docs/PROTOCOL.md`) is not the one the relay expects | `status` on the node; `farend.conf` on the relay | Set `feeder` and `node` to match, after every power-up |
| No timing record after a drop | The box prints one only after a break-wire edge and a trip (`st_take_timing()`); the break wire on PF15 was not wired or did not open | `status` `"opens"` | Wire the enamelled loop through the span clamp to PF15 and GND |
| The ground-plate LED strip lights | The plate is energised: the wire landed live | Station timing record | That is the failure the rig exists to show. Cut the supply first, then investigate |

## Website

| Symptom | Likely cause | Check | Fix |
|---|---|---|---|
| `npm ci` fails | Node or npm too old for the lock file, or no network | `node --version; npm --version` (the transcripts used v24.10.0 and 11.6.1; the repository does not pin a version) | Use a current Node.js LTS; retry with the network up |
| `error when starting dev server: ... Found another Vite dev process for this project at http://localhost:<port>/` | Vite's own lock: a dev server for this checkout is already running | `ps aux \| grep vite` | Use the running one at the address it names, or stop it first. Vite offers `--bypass-lock` |
| `Port 4173 is in use, trying another one...` | Another server holds the preview port | `evidence/quickstart/11-site-preview.txt` shows the same | Use the address Vite prints next (4174 in the transcript) |
| Warning about `__dirname` and `configLoader: 'native'` | A notice from Vite about a future default | none | Harmless; the server starts |
| `npm run build` fails in `npm run claims` | `tools/export_claims.py` could not recompute a claim from `evidence/` | Run `python3 tools/check_claims.py` | Fix the evidence or the claim first; the site cannot show a number the evidence does not give |
| `npm run build` fails in `tsc --noEmit` | A type error in `site/src/` | The `tsc` output | Fix the error the compiler names |
| `missing partial <name>` during dev or build | A page asks for a partial that is not in `site/src/partials/` (`site/vite.config.ts`) | `ls site/src/partials` | Restore the partial from git |
| `node site/scripts/check-wasm.mjs` prints `FAIL` lines or exits 1 | The WebAssembly detector disagrees with the host replay, or `site/public/relay/` is out of date | The `FAIL` line shows both answers and the sample | Rebuild with `cd site && npm run wasm`; if it still fails, the detection library and the exported records differ: re-export the records |
| The live site is down | Hosting or network | `curl -I https://midair.prashantthakur.dev` | `cd site && npm run build && npm run preview` serves the same pages locally ([DEMO_RUNBOOK.md](DEMO_RUNBOOK.md)) |
