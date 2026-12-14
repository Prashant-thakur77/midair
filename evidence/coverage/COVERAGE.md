# Coverage on the heldout feeders (MIDAIR full mode)

A span-phase is covered when a far-end node is downstream of it on that phase. Counts are from the official run's rows; nothing is re-run.

| feeder | span-phases | covered | breaks on covered | dead before ground | breaks in the blind zone | dead before ground |
|---|---|---|---|---|---|---|
| ieee123 | 241 | 120 | 120 | 120 | 121 | 0 |
| ieee34 | 80 | 64 | 192 | 192 | 48 | 0 |

The blind zone is published as a result: without a far-end node beyond a span, the far-end method cannot see that span's break, and the single-ended method alone did not make those wires dead in time.
