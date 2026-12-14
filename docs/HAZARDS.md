# MIDAIR hazard analysis

The top hazards of a feeder relay that trips falling conductors and holds a
lock, what MIDAIR does about each, and the test that shows it. Results are in
the evidence files named; no number is typed here. MIDAIR is a research
prototype on a low-voltage bench (about 8 V RMS) and simulated feeders. It is
not certified and is not for live networks.

| # | hazard | cause | mitigation | test (evidence) |
|---|---|---|---|---|
| H1 | A broken conductor reaches the ground still energised | detection too slow, or the break not seen at all | far-end voltage loss with a current change trips during the fall; the decision runs every millisecond at priority 50 on its own cores; the coverage map shows where far-end nodes cannot see a break | held-out evaluation `python -m host.eval.report heldout` (`evidence/heldout/RESULTS.md`); `tests/py/test_pipeline_e2e.py::test_break_through_the_pipeline` (`evidence/pipeline/host_break.json`); `host/eval/coverage.py` (`evidence/coverage/COVERAGE.md`) |
| H2 | A line with a broken wire is closed again (reclose, remote close, after a reboot) | automatic reclosing; one person's mistake; a lost lock state | lockoutd is the only process that can close; two different crew within 60 s; relay not blind; breaker IED healthy; a passing line check through a limiting resistor; no reclose | `tests/host/test_lockout.c::test_core`; `tests/py/test_lockout_e2e.py` (`evidence/lockout/host_e2e.json`) |
| H3 | The relay process dies and the feeder runs unprotected | a bug, a crash, a kill | one process per feeder: only that feeder is blind; lockoutd sees the connection drop, marks the feeder BLIND, refuses closes, and in fire season trips it; SLM restarts the relay | lockout walk steps "feederd killed" and "fire season"; fault campaign `feederd_kill` (`evidence/faults/RESULTS.md`) |
| H4 | lockoutd dies or restarts at the moment a wire breaks | a bug, a kill, SLM restart | the trip is held in feederd and resent every 5 ms until lockoutd answers; lockoutd's state survives in the lock file; trip outputs are asserted at boot before the file is read | lockout walk steps "lockoutd killed -9 and restarted" and "lockoutd down when the fault comes"; fault campaign `lockoutd_kill` |
| H5 | The lock is lost on a power cut | a power cut while writing, a corrupt file | two alternating copies with generation and CRC, synced before anything moves; no valid copy means every feeder LOCKED | `tests/host/test_lockout.c::test_image_and_file`; lockout walk step "both lock-file copies corrupt"; fault campaign `power_cut` |
| H6 | The lock file cannot be written | storage failure | a close that cannot be written is refused and undone (`MIDAIR_REFUSE_STORAGE`); a trip goes ahead and both copies are wiped, so the next boot locks every feeder | `lockoutd --selftest`; `tests/host/test_lockout.c::test_image_and_file` |
| H7 | A fault in non-protection code stops protection | the HMI, the recorder or the on-device model crashes, hangs or blocks on storage | each runs in its own process at a lower priority on core 0; the recorder writes files from a separate thread, so a stalled disk loses no samples; the labeller has no channel to lockoutd | fault campaign `hmi_crash`, `recorder_stall`, `labeller_spin`, isolated vs monolith build |
| H8 | Something other than the relay moves a breaker | a compromised or buggy process sends TRIP or a close | `/dev/breaker` attached with `secpol_resmgr_attach`; one security type per process; roles pinned to uids; a feederd may only trip its own feeder; refusals logged | `tests/py/test_policy.py` (`evidence/policy/static_check.json`); lockout walk "refuse:" steps; `tests/py/test_labeller.py::test_labeller_has_no_breaker_or_ipc_client` |
| H9 | Network traffic blinds the relay | a GOOSE or SV flood, malformed frames | kernel filter on `/dev/bpf` for the two Ethertypes; decoders that never read outside the frame, fuzzed; samplerd at priority 52 | `tests/host/test_codec.c::test_sv_rejects`; `scripts/fuzz.sh` (`evidence/fuzz/`); fault campaign `goose_flood` |
| H10 | Nuisance trips on normal switching or storms | load steps, motor starts, capacitor switching, cold-load pickup, fuses | settings tuned on the development feeder only; the storm-maker searches for cases that fool the detector and keeps them as regressions; a soak through hours of switching | `evidence/dev/RESULTS.md`; `tests/py/test_storm.py::test_regression_suite` (`evidence/storm/REPORT.md`); detector soak `python -m host.eval.soak` (`evidence/soak/RESULTS.md`) |
| H11 | A far-end node is lost and the line check passes anyway | a node unplugged or its messages delayed | unknown is never present: a missing or stale message fails the line check; the detector keeps protecting with the nodes it still hears | fault campaign `farend_unplug`; linecheck `--selftest` |
| H12 | The probe energises a line that has a broken wire | a stuck probe request | lockoutd publishes PROBE only for the feeder waiting for the test it asked for, only through a healthy breaker IED, at most 250 ms, through a limiting resistor | `tests/host/test_lockout.c::test_core` (probe checks); lockout walk "refuse: probe" steps |
| H13 | The evaluation fools itself | the relay reads ground truth, or settings are tuned on the test feeders | ground-truth slots flagged and never read; tuning and the storm-maker are kept off the held-out feeders by test | `tests/py/test_detect.py::test_ground_truth_slots_ignored`; `tests/py/test_storm.py::test_storm_maker_never_reads_heldout`; `tests/py/test_labeller.py::test_training_never_reads_heldout` |

## Not covered

- Timing on the real target: the host numbers carry no timing claim. The
  target soak and the target fault campaign need the Pi 5 (see `docs/DONE.md`).
- Breaks on a span with no far-end node downstream of it on that phase: the
  far-end method cannot see them, and the coverage map (`evidence/coverage/`)
  shows this blind zone instead of hiding it.
- Physical drops of a real conductor: the bench rig campaign is still to run.
