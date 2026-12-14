# QNX API declaration check

The headers in `include/` declare the QNX 8.0 functions, types and constants that
MIDAIR calls. Part were transcribed from the QNX 8.0 library reference; the
rest (resource manager, dispatch, devctl, secpol, BPF, link-level addresses)
were written from usage in working QNX 8.0 code because the reference pages
could not be fetched from this machine, and each such file says "unverified".
Field layouts in the unverified files are not relied on. They let the host
compile every `#if defined(__QNX__)` path with `-fsyntax-only`, so a wrong
argument count, a misspelled constant or a type mismatch is caught here before
the code reaches `qcc`.

They are never used to build a binary, and a pass here is not a QNX build:
the real build is `scripts/build-qnx.sh` with the QNX SDP 8.0 toolchain.

Run: `scripts/qnx-apicheck.sh` (also a ctest case).
