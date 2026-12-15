# Detector soak (host)

8 feeders x 24 h each (192 feeder-hours), 402 clips (12 kinds), a quiet stretch with mean 30 s between clips. No clip is a broken conductor or a fault. Settings: dev-tuned, IEEE 13. Produced by `host/eval/soak.py`; per-feeder output in `F<n>.json`, the clip list in `library.json`.

- clips played: 20430 (1135 of them brought a dead far-end section back at the seam)
- detector events opened: 41682
- trips: 1001; of them overload trips (below): 1001
- false trips: 0 (0 within 200 ms of a clip seam, 0 in a quiet stretch); by the break detector: 0; by cause: none
- resident memory growth over the run, worst feeder: 0 kB
- engine time per sample on this host: 86.4 ns mean; worst second of signal took 1.521 ms of engine time (a host measurement, not a real-time claim)

| kind | played | no-trip verdicts | closest margin to a trip | trips |
|---|---|---|---|---|
| cap_switch | 2628 | 5239 | -0.0634 | 0 |
| cold_load | 781 | 1562 | -0.5980 | 0 |
| der_trip | 2442 | 4830 | -0.6102 | 0 |
| fuse_blow | 1242 | 2785 | -0.6062 | 0 |
| load_step | 6895 | 12881 | -0.0311 | 302 |
| motor_start | 3141 | 6754 | -0.5468 | 0 |
| storm:big_motor_sags_far_end | 541 | 1473 | -0.0515 | 554 |
| storm:capacitor_off_light_load | 576 | 1104 | -0.6456 | 0 |
| storm:der_trip_then_load_off | 535 | 1270 | -0.6118 | 0 |
| storm:high_impedance_fuse_blow | 550 | 2004 | -0.6365 | 0 |
| storm:motors_stall_after_load_off | 550 | 1022 | -0.6608 | 0 |
| storm:single_phase_lateral_load_off | 549 | 758 | -0.5905 | 145 |

Closest margin is the largest margin the detector reported on a no-trip verdict of that kind (the soak tool keeps the maximum). How a margin is computed, and its sign, depends on the method that decided (docs/DETECTOR.md, each method's section); it is reported as recorded, not as a pass mark. A seam is where one clip ends and the next quiet stretch begins: the wave steps to another load, frequency and phase at once, which no real feeder does; a trip there is still counted.

16 clips are never played: their quiet head starts with a far-end section dead and no clip in the library leaves that section dead, so reaching them would take a seam that kills a section, which looks like a break: dev-ieee13-cold_load-00003, dev-ieee13-cold_load-00023, dev-ieee13-cold_load-00048, dev-ieee13-cold_load-00058, dev-ieee13-cold_load-00071, dev-ieee13-cold_load-00082, dev-ieee13-cold_load-00113, dev-ieee13-cold_load-00114, dev-ieee13-cold_load-00140, dev-ieee13-cold_load-00148, dev-ieee13-cold_load-00161, dev-ieee13-cold_load-00192, dev-ieee13-cold_load-00213, dev-ieee13-cold_load-00308, dev-ieee13-cold_load-00345, dev-ieee13-cold_load-00347.

Overload trips. The soak loops each clip's steady load before its event for the quiet stretch between clips (mean 30 s), far longer than the clip itself. 5 of the 402 clips carry a steady load at or above the pickup of the 51 or 51N element from the setting study (1.2 x peak load); held that long it is an overload, and the inverse-time element timing out is what it is set to do. A 51 or 51N trip on such a clip is counted as an overload trip, not a false trip. The clips, with steady load per unit of the 51 and 51N pickups:

- `dev-ieee13-load_step-00142`: 51 1.130, 51N 1.081
- `dev-ieee13-load_step-00180`: 51 1.049, 51N 0.879
- `dev-ieee13-load_step-00186`: 51 1.045, 51N 0.855
- `storm-big_motor_sags_far_end-1c8487fb64`: 51 1.255, 51N 1.287
- `storm-single_phase_lateral_load_off-77821b54e6`: 51 1.064, 51N 0.684

These are the same kind of case as the published known-failing storm cases R009 to R012 (the 51 element timing out on a heavy load at the setting-study pickup); the settings are left as they are.

## Trips by clip

| clip | kind | cause | overload trip | trips |
|---|---|---|---|---|
| storm-big_motor_sags_far_end-1c8487fb64 | storm:big_motor_sags_far_end | oc51n | yes | 552 |
| dev-ieee13-load_step-00142 | load_step | oc51 | yes | 167 |
| storm-single_phase_lateral_load_off-77821b54e6 | storm:single_phase_lateral_load_off | oc51 | yes | 145 |
| dev-ieee13-load_step-00180 | load_step | oc51 | yes | 71 |
| dev-ieee13-load_step-00186 | load_step | oc51 | yes | 64 |
| storm-big_motor_sags_far_end-1c8487fb64 | storm:big_motor_sags_far_end | oc51 | yes | 2 |
