# MIDAIR build log

One line (or a short entry) per build step: what was proven and where the evidence is.
Platform is named for every measurement: `host` (Ubuntu development build), `qemu` (QNX 8.0 x86_64 in QEMU) or `pi5` (QNX 8.0 on Raspberry Pi 5).

## Facts about QNX and the hardware

(Each fact is marked `proven` with an evidence path, or `from docs` until proven on a target.)

- from docs (qnx-platform-facts): sockets live in libsocket (`-lsocket`), regex in libregex; default thread stack is far smaller than 8 MiB, so size RT thread stacks explicitly; directories need `O_DIRECTORY`; gate QNX code on `__QNX__` and define `_QNX_SOURCE`; `//` comments on continuation lines of `#if` break the QNX toolchain; `CMAKE_SYSTEM_NAME` is `QNX`.

## Log
- 2026-12-14 step 1: inspiration folder present and read-only. `qnx-agent-skills/skills/qnx-platform-facts/SKILL.md` read directly (its `setup.sh` was not run: it would replace `~/.claude/skills` for every project). No QNX SDP, qcc, ARM toolchain, Pi 5, Nucleo or Pico on this machine. Decision: write the QNX daemons against the real QNX 8.0 APIs behind `#if defined(__QNX__)`, with a POSIX transport for the host build so every piece of daemon logic is tested here; QNX-only steps are marked [B] in PROGRESS.md. Host Python deps installed: opendssdirect.py 0.9.4, cmaes, comtrade, hypothesis, pytest.
- 2026-12-14 step 2: repo skeleton. Top-level CMake (C11, `-Wall -Wextra -Werror -Wshadow -Wstrict-prototypes -Wmissing-prototypes`, `MIDAIR_MONOLITH`, `MIDAIR_SANITIZE`), QNX toolchain files `qnx/cmake/qnx-{aarch64,x86_64}.cmake`, ctest + pytest, CI (`.github/workflows/ci.yml`: build, tests, ASan/UBSan build, check_claims), Apache-2.0 `LICENSE`, `tools/check_claims.py` with claim markers and a registry. Decision: the QNX API declaration check (`scripts/qnx-apicheck.sh`, `qnx/tests/apicheck/`) syntax-checks every `__QNX__` path on the host against declared QNX 8.0 prototypes; it catches typos and argument mismatches but is not a QNX build. Prototypes for MsgSend/MsgReceive/MsgReply/MsgSendPulse/ChannelCreate/ConnectClientInfo/ThreadCtl/ClockCycles were checked against the QNX 8.0 library reference pages. Tests: 2 ctest, 6 pytest, all pass.
- 2026-12-14 step 3: `docs/PRIOR_ART.md` written from the patent pages (independent claims of US 12,449,465 B2 and US 12,074,424 B2 read on Google Patents) and the public method sources. Decisions: the single-ended method will not combine undercurrent with a negative- or zero-sequence current rise (the element pair in US 12,449,465 claims 1/7/13); I2/I1 is used only in baseline 2. The far-end method is closest to US 12,074,424 and sits in its own file behind `qnx/detect/break_iface.h` (`md_break_method`) so it can be swapped; the decision to keep it is left to Prashant. Interface headers compile with -Werror.
