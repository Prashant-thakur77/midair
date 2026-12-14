# MIDAIR build log

One line (or a short entry) per build step: what was proven and where the evidence is.
Platform is named for every measurement: `host` (Ubuntu development build), `qemu` (QNX 8.0 x86_64 in QEMU) or `pi5` (QNX 8.0 on Raspberry Pi 5).

## Facts about QNX and the hardware

(Each fact is marked `proven` with an evidence path, or `from docs` until proven on a target.)

- from docs (qnx-platform-facts): sockets live in libsocket (`-lsocket`), regex in libregex; default thread stack is far smaller than 8 MiB, so size RT thread stacks explicitly; directories need `O_DIRECTORY`; gate QNX code on `__QNX__` and define `_QNX_SOURCE`; `//` comments on continuation lines of `#if` break the QNX toolchain; `CMAKE_SYSTEM_NAME` is `QNX`.

## Log
- 2026-12-14 step 1: inspiration folder present and read-only. `qnx-agent-skills/skills/qnx-platform-facts/SKILL.md` read directly (its `setup.sh` was not run: it would replace `~/.claude/skills` for every project). No QNX SDP, qcc, ARM toolchain, Pi 5, Nucleo or Pico on this machine. Decision: write the QNX daemons against the real QNX 8.0 APIs behind `#if defined(__QNX__)`, with a POSIX transport for the host build so every piece of daemon logic is tested here; QNX-only steps are marked [B] in PROGRESS.md. Host Python deps installed: opendssdirect.py 0.9.4, cmaes, comtrade, hypothesis, pytest.
