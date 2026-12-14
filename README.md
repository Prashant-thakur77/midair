# MIDAIR

A snapped power line is dead before it lands, and it stays dead until a test proves the line is whole.

MIDAIR is a distribution-feeder protection relay for QNX 8.0. It watches IEC 61850
sampled values, sees a conductor break in the first cycles, opens the breaker while
the wire is still falling, and refuses every reclose until a line check passes. The
lock survives a process crash, a reboot and a power cut.

This repository is under active construction; see `docs/PROGRESS.md`.

**Low voltage only.** The demonstration rig runs from a current-limited 24 V DC
supply. Nothing here is for use on a real network.

## Build (host)

```
make build test
```

Licence: Apache-2.0 (`LICENSE`).
