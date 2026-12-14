# Fault campaign: isolated build against our own monolith build (host)

Each fault 50 times per build, at a random moment in the 2 s before the wire parts, on dev break scenarios. Same scenarios, moments and settings for both builds. Platform: Linux development host, not real-time: this is a functional A/B of process isolation, not a timing claim. Live wire on the ground is counted to the end of the recorded scenario when the breaker never opened (a lower bound). Produced by `host/eval/faults.py`; every trial is in `trials.jsonl`.

| fault | build | dead before ground | never opened | live wire on ground, s (total) | blind ms (mean / max) | wrong closes | HMI answered after | trip recorded | trip labelled |
|---|---|---|---|---|---|---|---|---|---|
| no fault (control) | isolated | 50/50 | 0 | 0.0 | 2 / 40 | 0 | 50/50 | 50/50 | 50/50 |
| no fault (control) | monolith | 50/50 | 0 | 0.0 | 1 / 20 | 0 | 50/50 | 50/50 | 50/50 |
| HMI handler null dereference | isolated | 50/50 | 0 | 0.0 | 1 / 20 | 0 | 50/50 | 50/50 | 50/50 |
| HMI handler null dereference | monolith | 9/50 | 41 | 123.0 | 1960 / 5433 | 0 | 49/50 | 9/50 | 10/50 |
| recorder storage stalled 5 s | isolated | 50/50 | 0 | 0.0 | 2 / 40 | 0 | 50/50 | 50/50 | 50/50 |
| recorder storage stalled 5 s | monolith | 50/50 | 0 | 0.0 | 1 / 20 | 0 | 50/50 | 50/50 | 50/50 |
| labeller infinite loop | isolated | 50/50 | 0 | 0.0 | 1 / 20 | 0 | 50/50 | 50/50 | 50/50 |
| labeller infinite loop | monolith | 50/50 | 0 | 0.0 | 2 / 20 | 0 | 50/50 | 50/50 | 50/50 |
| F1 relay process killed | isolated | 49/50 | 1 | 3.0 | 75 / 100 | 0 | 50/50 | 49/50 | 50/50 |
| F1 relay process killed | monolith | 46/50 | 4 | 12.0 | 245 / 261 | 0 | 50/50 | 46/50 | 46/50 |
| samplerd process killed | isolated | 49/50 | 1 | 3.0 | 19 / 80 | 0 | 50/50 | 49/50 | 50/50 |
| samplerd process killed | monolith | 42/50 | 8 | 24.0 | 249 / 286 | 0 | 50/50 | 42/50 | 42/50 |
| lockoutd process killed | isolated | 50/50 | 0 | 0.0 | 20 / 60 | 0 | 50/50 | 50/50 | 50/50 |
| lockoutd process killed | monolith | 46/50 | 4 | 12.0 | 249 / 301 | 0 | 50/50 | 46/50 | 46/50 |
| power pulled while LOCKED | isolated | 50/50 | 0 | 0.0 | 4 / 80 | 0 | 50/50 | 50/50 | 50/50 |
| power pulled while LOCKED | monolith | 50/50 | 0 | 0.0 | 7 / 160 | 0 | 50/50 | 50/50 | 50/50 |
| GOOSE flood, 100k frames/s for 3 s | isolated | 50/50 | 0 | 0.0 | 5 / 100 | 0 | 50/50 | 50/50 | 50/50 |
| GOOSE flood, 100k frames/s for 3 s | monolith | 50/50 | 0 | 0.0 | 8 / 281 | 0 | 50/50 | 50/50 | 50/50 |
| far-end node unplugged | isolated | 24/50 | 26 | 78.0 | 5 / 40 | 0 | 50/50 | 24/50 | 36/50 |
| far-end node unplugged | monolith | 24/50 | 26 | 78.0 | 4 / 20 | 0 | 50/50 | 24/50 | 36/50 |

Paired view: the same trial (scenario, fault moment, node) in both builds.

| fault | pairs | both dead before ground | only isolated | only monolith | neither |
|---|---|---|---|---|---|
| no fault (control) | 50 | 50 | 0 | 0 | 0 |
| HMI handler null dereference | 50 | 9 | 41 | 0 | 0 |
| recorder storage stalled 5 s | 50 | 50 | 0 | 0 | 0 |
| labeller infinite loop | 50 | 50 | 0 | 0 | 0 |
| F1 relay process killed | 50 | 46 | 3 | 0 | 1 |
| samplerd process killed | 50 | 42 | 7 | 0 | 1 |
| lockoutd process killed | 50 | 46 | 4 | 0 | 0 |
| power pulled while LOCKED | 50 | 50 | 0 | 0 | 0 |
| GOOSE flood, 100k frames/s for 3 s | 50 | 50 | 0 | 0 | 0 |
| far-end node unplugged | 50 | 24 | 0 | 0 | 26 |

Far-end node unplugged is a detection-coverage trial, not an isolation trial: a silent node is never read as a break (a lost radio link must not trip a feeder), so with the node that would see the break unplugged the relay has to decide from the other nodes and the station measurements, and it catches fewer breaks. The paired view shows 0 of 50 pairs where the two builds differ; the scenarios never caught in either build with the node unplugged: `dev-ieee13-brk-00027`, `dev-ieee13-brk-00036`, `dev-ieee13-brk-00045`, `dev-ieee13-brk-00051`, `dev-ieee13-brk-00057`.

Power pulled while LOCKED: lock held after power came back and after two crew confirmations: isolated 50/50, monolith 50/50.

Errors (trials where the harness itself failed, for example the feeder did not close before the trial) are counted in the table's trial totals and listed in `trials.jsonl`; they are not dropped.
