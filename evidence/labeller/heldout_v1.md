# Labeller on held-out feeders (model 048c9512)

1081 held-out scenarios; 944 had an event the relay saw and were labelled (137 had none). Inference: C (build/qnx/libmlabel.so, the labeller's own object file).

## ieee123

Accuracy 0.306 on 451 events. Break precision 1.0, lost-fraction MAE on breaks 0.599.

| true \ labelled | break | load_change | fuse | motor_start | capacitor | der_trip | other |
|---|---|---|---|---|---|---|---|
| break | 5 | 141 | 1 | 6 | 0 | 24 | 0 |
| load_change | 0 | 67 | 0 | 6 | 0 | 8 | 3 |
| fuse | 0 | 6 | 12 | 0 | 0 | 0 | 8 |
| motor_start | 0 | 25 | 0 | 17 | 0 | 0 | 0 |
| capacitor | 0 | 12 | 0 | 10 | 9 | 3 | 6 |
| der_trip | 0 | 13 | 0 | 0 | 0 | 8 | 10 |
| other | 0 | 25 | 0 | 2 | 0 | 4 | 20 |

Span list for breaks labelled break (5): true span first 0, in the top 3 0, in the top 10 1; median rank 79.0 of a median 85.0 spans on that phase.

## ieee34

Accuracy 0.590 on 493 events. Break precision 0.9639, lost-fraction MAE on breaks 0.3997.

| true \ labelled | break | load_change | fuse | motor_start | capacitor | der_trip | other |
|---|---|---|---|---|---|---|---|
| break | 187 | 5 | 6 | 0 | 11 | 5 | 14 |
| load_change | 5 | 12 | 3 | 0 | 22 | 7 | 33 |
| fuse | 1 | 0 | 28 | 0 | 0 | 0 | 3 |
| motor_start | 1 | 0 | 2 | 0 | 32 | 0 | 12 |
| capacitor | 0 | 6 | 3 | 0 | 27 | 2 | 2 |
| der_trip | 0 | 0 | 0 | 0 | 8 | 14 | 5 |
| other | 0 | 0 | 3 | 0 | 7 | 4 | 23 |

Span list for breaks labelled break (187): true span first 11, in the top 3 32, in the top 10 95; median rank 10.0 of a median 28.0 spans on that phase.

