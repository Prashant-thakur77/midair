# MIDAIR protocols

What goes over the wire between the station box, the far-end nodes, the breaker
IED and the relay, and what goes between the relay's own processes. The codecs
are our own (`qnx/common/sv.c`, `goose.c`, `ber.c`): zero allocation, fixed-size
frames, and a decoder that never reads outside the received buffer (fuzzed:
`scripts/fuzz.sh`, logs in `evidence/fuzz/`). Interoperability with an
independent IEC 61850 stack and Wireshark is logged in `evidence/interop/`.

## 1. Sampled values (relay input)

IEC 61850-9-2 with the 9-2LE dataset. Source: the station box
(`firmware/station/`), or `svpub` (`host/svpub/`) on the bench.

| field | value |
|---|---|
| Ethertype | `0x88BA` |
| destination MAC | `01-0C-CD-04-00-xx`, xx = feeder |
| APPID | `0x4000 + feeder` |
| rate | one ASDU per frame, 4,000 frames/s per feeder (80 samples per cycle at 50 Hz) |
| `savPdu` (0x60) | `noASDU` (0x80) = 1, `seqASDU` (0xA2) holding one ASDU (0x30) |
| ASDU | `svID` (0x80, e.g. `MIDAIR_F1`), `smpCnt` (0x82, 2 bytes, 0-3999), `confRev` (0x83, 4 bytes), `smpSynch` (0x85, 1 byte), `seqData` (0x87, 64 bytes) |
| `seqData` | 8 x (INT32 value, 32-bit quality) in the order Ia Ib Ic In Va Vb Vc Vn |
| scaling | current 1 mA per LSB, voltage 10 mV per LSB |

The `In` and `Vn` slots carry ground truth on the physical rig and are flagged
with the quality "test" bit (`SV_Q_TEST`). The relay never reads them: the phase
channels come only from `md_phase_channels()` (`qnx/detect/`), and a unit test
checks that changing `In`/`Vn` changes nothing.

`samplerd` (`qnx/samplerd/samplerd.c`) reads frames from `/dev/bpf` with a
kernel filter for the SV and GOOSE Ethertypes, decodes them on the fast path
(`sv_decode_92le_fast`), stamps them with `ClockCycles()` and writes them to one
ring per feeder. A gap in `smpCnt` is counted as lost samples and marked in the
ring, never filled in.

## 2. GOOSE

IEC 61850-8-1 GOOSE, Ethertype `0x88B8`, destination MAC `01-0C-CD-01-00-xx`.
`goosePdu` (0x61): `gocbRef`, `timeAllowedtoLive`, `datSet`, `goID`, `t`
(UtcTime, 8 bytes), `stNum`, `sqNum`, `simulation`, `confRev`, `ndsCom`,
`numDatSetEntries`, `allData` (0xAB).

Retransmission (`goose_retx_*` in `qnx/common/goose.h`): on a change `stNum`
goes up by one and `sqNum` restarts at 0; the frame is sent at once, then after
2, 4, 8, 16 ... ms up to the heartbeat; each repeat increments `sqNum`. Time
allowed to live is twice the time to the next frame plus 10 ms.

| dataset | APPID | from -> to | entries |
|---|---|---|---|
| `TRIP` | `0x0001` | lockoutd -> breaker IED | trip bits F1..F8 (bit-string), close-permit bits F1..F8 (bit-string) |
| `BKR` | `0x0002` | breaker IED -> relay | 52a bits F1..F8 (1 = closed), IED healthy (boolean) |
| `PROBE` | `0x0003` | lockoutd -> breaker IED | probe-energise request bits F1..F8 |
| `VPRES` | `0x1000 + 16 x feeder + node` | far-end node -> relay | Va, Vb, Vc present (bit-string), RMS Va, Vb, Vc (INT32, mV) |

- **TRIP** is published only by `lockoutd`, the one process that may move a
  breaker. A feeder's trip bit is set in every state except CLOSED; its
  close-permit bit is set only in CLOSED, which a feeder reaches only through a
  close that passed every rule in section 4 (`lk_goose_bits()` in
  `qnx/lockoutd/lock_core.c`).
- **BKR** is read by `samplerd` into the shared BKR table; `lockoutd` reads the
  table every millisecond. A breaker IED never heard from, one that reports
  itself unhealthy, or one not heard from for 3 s is unhealthy, and no close or
  probe goes through it.
- **PROBE** asks the breaker IED to energise the line through its limiting
  resistor for the pre-close line check. `lockoutd` publishes it only while
  that feeder waits for the line check `lockoutd` itself asked for, only through
  a healthy breaker IED, and for at most 250 ms.
- **VPRES**: each far-end node (`firmware/farend/`) samples its three phase
  voltages, decides "present" every half cycle (`fe_logic.c`), and publishes
  every 4 ms and at once on a change. `samplerd` writes the newest message of
  each node into the VPRES table; `feederd` reads it once per millisecond.

## 3. Shared memory inside the relay

One writer per block, readers use a sequence lock (`mt_seq_*` in
`qnx/common/tables.h`); nothing blocks the writer.

| block | writer | readers | content |
|---|---|---|---|
| `ring_F<n>` | samplerd | feederd, recorder | 8,192 samples (about 2 s): values, `smpCnt`, receive stamp, gap marks |
| `vpres` | samplerd | feederd, recorder, edged | newest VPRES per feeder and node, with receive time |
| `bkr` | samplerd | lockoutd, feederd, recorder | newest BKR per feeder, with receive time |
| `farend` | edged | feederd, recorder | far-end set-up per feeder (nodes, phases, thresholds) |
| `status_F<n>` | feederd | recorder, crewd, labeller | engine state, last event and trip decision with ring positions, phasors, features, settings CRC |

## 4. `/dev/breaker`: the only way to move a breaker

`lockoutd` (`qnx/lockoutd/`) owns `/dev/breaker/F1..F8`, attached with
`secpol_resmgr_attach` on a channel created with `_NTO_CHF_DISCONNECT`.
Commands are `devctl` calls (`qnx/common/bkr.c`); the status comes back in
`ret_val`. A connection names its role once (`BKR_CMD_HELLO`); on QNX the
caller's security type is checked against the role (`ConnectClientInfo`).

| command | role allowed | what it does |
|---|---|---|
| `BKR_CMD_TRIP` | feeder (own feeder only) | open the breaker, persist the lock, publish GOOSE TRIP, assert the hardwired trip line, then reply |
| `BKR_CMD_CLOSE_REQUEST` | crew | one crew confirmation (crew id + PIN hash); a close needs two different crew within 60 s, a healthy breaker IED, a relay that is not blind, then a passing line check |
| `BKR_CMD_LINECHECK` | linecheck | the result of the pre-close test lockoutd asked for |
| `BKR_CMD_PROBE` | linecheck | energise or release the probe contact during a pending close test |
| `BKR_CMD_STATUS` | anyone | the feeder's lock state |

Every change follows one order: lock file written and synced, then GOOSE, then
the hardwired output, then the reply. Refusal codes (`qnx/common/bkr.h`), tested
in `tests/host/test_lockout.c`, the daemon's `--selftest` and the end-to-end
walk (`host/eval/lockrun.py`):

| code | meaning |
|---|---|
| `MIDAIR_REFUSE_ROLE` (-1) | this connection may not send this command |
| `MIDAIR_REFUSE_STATE` (-2) | close asked but the feeder is not tripped or locked; probe without a pending test |
| `MIDAIR_REFUSE_TOKENS` (-3) | fewer than two different crew confirmations in 60 s |
| `MIDAIR_REFUSE_LINECHECK` (-4) | no line-check pass in the last 10 s |
| `MIDAIR_REFUSE_BLIND` (-5) | the feeder's relay is blind |
| `MIDAIR_REFUSE_FEEDER` (-6) | bad feeder number, or not this connection's feeder |
| `MIDAIR_REFUSE_STORAGE` (-7) | the lock file could not be written: nothing changed |
| `MIDAIR_REFUSE_BAD` (-8) | malformed request |
| `MIDAIR_REFUSE_PIN` (-9) | crew PIN does not match |
| `MIDAIR_REFUSE_BREAKER` (-10) | breaker IED unhealthy or not answering |

When `lockoutd` cannot be reached (`IPC_ERR_LINK`, for example while SLM
restarts it), `feederd` keeps the trip and sends it again every 5 ms until
`lockoutd` answers (`resend_trip()` in `qnx/feederd/feederd.c`); the end-to-end
walk holds `lockoutd` down for 0.5 s across a fault and checks the breaker still
opens.

## 5. Pulses

| pulse | from -> to | meaning |
|---|---|---|
| `MIDAIR_PULSE_SAMPLES` (1) | samplerd -> feederd | new samples in the ring |
| `MIDAIR_PULSE_LINECHECK` (13) | lockoutd -> linecheck | run the pre-close test, value = feeder |

## 6. Records

On a trip, or an event verdict that did not trip, `recorder` writes
`F<n>/<UTC time>_<cause>/record.cfg` and `record.dat` (COMTRADE 1999 ASCII: the
8 analog channels, digital TRIP, 52a and one channel per far-end node phase)
and `event.json` (the decision, its path, the measured changes, the settings
hash and every time stamp as `smpCnt` and receive clock), 2 s before to 3 s
after the event start. The pipeline run reads each trip record back with an
independent COMTRADE reader (`evidence/pipeline/host_break.json`).
