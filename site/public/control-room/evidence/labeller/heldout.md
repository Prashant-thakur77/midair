# Labeller on held-out feeders (model 9b3c8e6b)

1081 held-out scenarios; 944 had an event the relay saw and were labelled (137 had none). Inference: C (build/qnx/libmlabel.so, the labeller's own object file).

## ieee123

Accuracy 0.262 on 451 events. Break precision None, lost-fraction MAE on breaks 0.8245.

| true \ labelled | break | load_change | fuse | motor_start | capacitor | der_trip | other |
|---|---|---|---|---|---|---|---|
| break | 0 | 121 | 16 | 0 | 0 | 17 | 23 |
| load_change | 0 | 64 | 0 | 0 | 0 | 1 | 19 |
| fuse | 0 | 9 | 17 | 0 | 0 | 0 | 0 |
| motor_start | 0 | 24 | 0 | 4 | 0 | 0 | 14 |
| capacitor | 0 | 12 | 5 | 2 | 9 | 1 | 11 |
| der_trip | 0 | 13 | 0 | 0 | 0 | 0 | 18 |
| other | 0 | 26 | 0 | 0 | 0 | 1 | 24 |

Span list for breaks labelled break (0): true span first 0, in the top 3 0, in the top 10 0; median rank None of a median None spans on that phase.

## ieee34

Accuracy 0.651 on 493 events. Break precision 0.9943, lost-fraction MAE on breaks 0.3378.

| true \ labelled | break | load_change | fuse | motor_start | capacitor | der_trip | other |
|---|---|---|---|---|---|---|---|
| break | 175 | 43 | 1 | 0 | 0 | 1 | 8 |
| load_change | 1 | 79 | 1 | 0 | 0 | 0 | 1 |
| fuse | 0 | 2 | 23 | 1 | 0 | 0 | 6 |
| motor_start | 0 | 29 | 0 | 11 | 2 | 0 | 5 |
| capacitor | 0 | 27 | 0 | 0 | 10 | 0 | 3 |
| der_trip | 0 | 22 | 0 | 0 | 0 | 0 | 5 |
| other | 0 | 11 | 2 | 1 | 0 | 0 | 23 |

Span list for breaks labelled break (175): true span first 14, in the top 3 38, in the top 10 93; median rank 10.0 of a median 28.0 spans on that phase.

