# MIDAIR requirements and their tests

Each requirement names the test that shows it is met. `ctest` runs the C tests
and every daemon's `--selftest`; `pytest tests/py` runs the rest. A requirement
marked **target** also has a check in `scripts/target-test.sh`, which runs on
the QNX target (see `docs/DONE.md` for what still needs the hardware).

## Protection

| id | requirement | test |
|---|---|---|
| P1 | Trip a broken conductor during its fall when a far-end node is downstream of the span on that phase | `tests/py/test_pipeline_e2e.py::test_break_through_the_pipeline`; `python -m host.eval.report heldout` (`evidence/heldout/`) |
| P2 | Decide only from the phase channels: the ground-truth slots (In, Vn) never change a decision | `tests/py/test_detect.py::test_ground_truth_slots_ignored`; `tests/host/test_detect.c::test_replay` |
| P3 | The same detector object code runs on the relay, in the host replay and in the evaluation | `tests/py/test_detect.py::test_replay_tool_agrees_with_binding` |
| P4 | Standard 50/51/51N elements trip faults (IEC standard inverse) | `tests/host/test_detect.c::test_oc` |
| P5 | Phasors from a one-cycle DFT that matches a reference | `tests/py/test_detect.py::test_dft_matches_numpy`; `tests/host/test_detect.c::test_dft` |
| P6 | Lost samples are counted, never filled in | `tests/host/test_ring.c` (overrun accounting) |
| P7 | A trip lockoutd could not receive is held and resent until it is accepted | lockout walk step 9 (`evidence/lockout/host_e2e.json`) |
| P8 | Settings in force are identified by a hash in every record | recorded in each event.json (`settings_crc`, seen in `evidence/pipeline/host_break.json`); no separate test |

## Lock

| id | requirement | test |
|---|---|---|
| L1 | Only lockoutd can move a breaker; it owns `/dev/breaker` | `tests/py/test_policy.py::test_policy_and_slm_pass` (**target**) |
| L2 | At boot every trip output is asserted before the lock file is read; no valid copy means LOCKED | `tests/host/test_lockout.c::test_core`; lockout walk step 1 and 7 |
| L3 | The lock file is written and synced before GOOSE, the hardwired output and the reply | `lockoutd --selftest` (file holds the trip after the reply); lockout walk step 4 |
| L4 | Two alternating copies with CRC; a damaged newest copy falls back to the other | `tests/host/test_lockout.c::test_image_and_file` |
| L5 | A close needs two different crew within 60 s, a relay that is not blind, a healthy breaker IED and a passing line check, in that order | `tests/host/test_lockout.c::test_core`; lockout walk step 2 |
| L6 | Every refusal has a code and a reason in words | `tests/host/test_lockout.c::test_core`; `tests/py/test_crewd.py::test_close_request_without_lockoutd_is_refused_in_words` |
| L7 | A storage failure never closes a feeder: a close is refused and undone, a trip goes ahead and the lock file is invalidated | `lockoutd --selftest`; `tests/host/test_lockout.c::test_image_and_file` |
| L8 | The lock survives kill -9, restart and power cut | lockout walk steps 5, 6, 7; fault campaign `power_cut` (`evidence/faults/`) |
| L9 | In fire season a closed feeder whose relay dies is tripped | lockout walk step 8 |
| L10 | The probe energises only the feeder under test, only through a healthy breaker IED, for at most 250 ms | `tests/host/test_lockout.c::test_core` |

## Isolation and supervision

| id | requirement | test |
|---|---|---|
| I1 | One relay process per feeder: a dead relay blinds only its own feeder | fault campaign `feederd_kill`; lockout walk step 5 |
| I2 | A crash, hang or storage stall outside protection does not stop protection | fault campaign `hmi_crash`, `labeller_spin`, `recorder_stall` |
| I3 | A stalled disk loses no samples from the record | `recorder --selftest` (record copied out before the ring moves on); fault campaign `recorder_stall` |
| I4 | SLM starts lockoutd before the network and restarts every process | `tests/py/test_image.py::test_slm_starts_lockoutd_before_io_sock_on_the_pi`; `tests/py/test_policy.py::test_slm_files_are_generated_from_the_script` (**target**) |
| I5 | The monolith build runs the same modules in one process, for the A/B | `selftest_midair_mono` (ctest); `tests/py/test_faults.py` |
| I6 | Every process has `--selftest` | ctest `selftest_*` |

## Security

| id | requirement | test |
|---|---|---|
| S1 | The on-device model cannot reach the breaker | `tests/py/test_labeller.py::test_labeller_has_no_breaker_or_ipc_client`; `tests/py/test_policy.py` (**target**) |
| S2 | crewd cannot send TRIP and cannot open `/dev/bpf` | lockout walk "refuse: trip from a crew connection"; `tests/py/test_policy.py` (**target**) |
| S3 | Only the sampler and lockout types may open `/dev/bpf` | `tests/py/test_policy.py` (**target**) |
| S4 | A root shell without a MIDAIR type cannot open `/dev/breaker` | `tests/py/test_policy.py::test_refusal_4_against_a_system_policy` (**target**) |
| S5 | A feederd may only trip its own feeder | `lockoutd --selftest`; `tests/host/test_lockout.c::test_core` |

## Network

| id | requirement | test |
|---|---|---|
| N1 | SV and GOOSE encode to the standard layout | `tests/host/test_codec.c::test_sv_golden`, `test_goose_golden`; `scripts/interop.sh` (`evidence/interop/`) |
| N2 | Decoders reject malformed frames and never read outside them | `tests/host/test_codec.c::test_sv_rejects`; `scripts/fuzz.sh` (`evidence/fuzz/`) |
| N3 | GOOSE retransmission at 0, 2, 4, 8 ... ms up to the heartbeat | `tests/host/test_codec.c::test_goose_retx` |
| N4 | A GOOSE flood does not stop a trip | fault campaign `goose_flood` |

## Evidence

| id | requirement | test |
|---|---|---|
| E1 | Every number in the README and Devpost text comes from a file in `evidence/` | `tests/py/test_check_claims.py::test_repository_claims_are_green` |
| E2 | Nothing is tuned on the held-out feeders, and the storm-maker never reads them | `tests/py/test_dataset.py::test_guard_blocks_heldout_reads_after_enter_tuning`; `tests/py/test_storm.py::test_storm_maker_never_reads_heldout`; `tests/py/test_labeller.py::test_training_never_reads_heldout` |
| E3 | Development and held-out splits use different feeders | `tests/py/test_dataset.py::test_splits_use_different_feeders` |
| E4 | `docs/WHERE_QNX.md` matches the source | `python tools/where_qnx.py --check` |

## HMI

| id | requirement | test |
|---|---|---|
| H1 | Every screen renders against the live processes without a page error | `python -m host.eval.pipeline --screens` (`evidence/pipeline/host_break.json`, `evidence/hmi/`) |
| H2 | Cause and decision-path names on screen match the C sources | `hmi` vitest (`tests/py/test_hmi.py::test_unit_tests`) |
