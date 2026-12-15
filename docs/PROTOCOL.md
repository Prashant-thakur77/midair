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
`ret_val`. A connection names its role once (`BKR_CMD_HELLO`). When `lockoutd`
is started with `--role-uid`, the caller's effective uid (from `ConnectClientInfo`)
must match the uid given for that role. The security policy decides who may open
the path at all, through `secpol_resmgr_attach`.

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

## 7. Frames, byte by byte

`evidence/protocol/frames.txt` is a byte-by-byte dump of one frame of each
kind MIDAIR sends on the process bus (SV, GOOSE TRIP, VPRES, BKR, PROBE) and
the layout of every `/dev/breaker` request and reply. It is written by
`python3 tools/frame_dump.py`, which works like this:

- **The bytes come from the project's own codec.** The script compiles a
  small helper against `qnx/common/sv.c`, `goose.c` and `ber.c` with the host's
  `cc` (its version line is at the top of the file) and calls `sv_encode()`,
  `goose_encode()`, the `ds_*_put()` dataset writers and the `goose_retx_*()`
  schedule, with the field values the real senders use (`host/svpub/svpub.c`,
  `qnx/lockoutd/lockoutd.c`, `firmware/farend/main.c`). There is no Python
  codec in the repository, so nothing is re-encoded by hand.
- **The annotation is independent.** A BER walk written in the script labels
  every byte; each frame is also decoded back by the C decoder (`sv_decode()`,
  `goose_decode()`, `ds_*_get()`) and the script fails unless both decodes
  agree on every field.
- **The values are real where they can be.** The SV frame carries the sample
  at which the detector opened the event in the development break record
  (`dev-ieee13-brk-00000`, `site/public/relay/`); the VPRES frame is the
  far-end message in that record that reported phase A lost (see
  `docs/DETECTOR.md` section 3); the TRIP and BKR bits are the feeder states
  after the committed host demo (`evidence/demo/host.json`). Source MAC
  addresses are locally administered examples. The PROBE bits are
  illustrative.

Multi-byte integers on the wire are big-endian. All BER lengths in these
frames are below 128 and take one byte; `ber_w_tl()` switches to the long form
(`0x81 nn`, `0x82 nn nn`) above that (`ber_len_size()` in `qnx/common/ber.c`).

### 7.1 The common 22-byte header

Every SV and GOOSE frame starts with the same header, written by
`eth61850_put_hdr()` and read by `eth61850_get_hdr()` (`qnx/common/sv.c`):

| offset | size | field | MIDAIR use |
|---|---|---|---|
| 0 | 6 | destination MAC | SV: `01-0C-CD-04-00-xx`, xx = feeder (`sv_feeder_mac()`). GOOSE: `01-0C-CD-01-00-xx` (`goose_mac()`), xx = `0x01` TRIP, `0x02` BKR, `0x03` PROBE (`lockoutd.c`, `svpub.c`), `0x10` + feeder for VPRES (`firmware/farend/main.c`) |
| 6 | 6 | source MAC | the sender's interface |
| 12 | 2 | Ethertype | `0x88BA` SV, `0x88B8` GOOSE |
| 14 | 2 | APPID | section 1 and 2 tables |
| 16 | 2 | Length | 8 + APDU length, counted from the APPID field (patched by `eth61850_set_len()`); the decoder refuses a Length below 8 or past the end of the buffer |
| 18 | 2 | Reserved1 | bit 15 is the Ed.2 simulation flag (`eth61850_hdr.simulation`); MIDAIR senders leave it clear |
| 20 | 2 | Reserved2 | 0 |

MIDAIR senders do not tag frames. The decoder accepts one 802.1Q tag
(`0x8100` + TCI after the source MAC), which moves everything after it by 4
bytes.

### 7.2 Sampled values

From `evidence/protocol/frames.txt`, section "SV":

```text
offset  bytes                                            field                              value
0x0000  01 0c cd 04 00 01                                eth.dst                            01-0C-CD-04-00-01 (SV multicast 01-0C-CD-04-00-xx, xx = feeder 1)
0x0006  02 00 00 00 00 51                                eth.src                            02-00-00-00-00-51 (example sender MAC)
0x000c  88 ba                                            eth.type                           0x88BA (IEC 61850-9-2 SV)
0x000e  40 01                                            APPID                              0x4001 (0x4000 + feeder 1)
0x0010  00 6b                                            Length                             107 bytes from APPID to end of APDU (frame 121 bytes)
0x0012  00 00                                            Reserved1                          0x0000 (bit 15 = simulation: clear)
0x0014  00 00                                            Reserved2                          0x0000
0x0016  60 61                                            savPdu (0x60)                      constructed, length 97
0x0018  80 01 01                                         noASDU (0x80)                      1
0x001b  a2 5c                                            seqASDU (0xA2)                     constructed, length 92
0x001d  30 5a                                            ASDU (0x30)                        constructed, length 90
0x001f  80 09 4d 49 44 41 49 52 5f 46 31                 svID (0x80)                        "MIDAIR_F1"
0x002a  82 02 09 7b                                      smpCnt (0x82)                      2427 (0..3999)
0x002e  83 04 00 00 00 01                                confRev (0x83)                     1
0x0034  85 01 01                                         smpSynch (0x85)                    1
0x0037  87 40                                            seqData (0x87)                     length 64: 8 x (INT32 value, 32-bit quality)
0x0039  ff fe 2e 17                                        Ia value                         -119273 (-119.273 A instantaneous)
0x003d  00 00 00 00                                        Ia quality                       0x00000000 (good)
0x0041  00 02 c9 b8                                        Ib value                         182712 (182.712 A instantaneous)
0x0045  00 00 00 00                                        Ib quality                       0x00000000 (good)
0x0049  ff fe ba 23                                        Ic value                         -83421 (-83.421 A instantaneous)
0x004d  00 00 00 00                                        Ic quality                       0x00000000 (good)
0x0051  00 00 00 00                                        In value                         0 (0.000 A instantaneous)
0x0055  00 00 08 00                                        In quality                       0x00000800 (test)
0x0059  ff fc d8 1d                                        Va value                         -206819 (-2068.19 V instantaneous)
0x005d  00 00 00 00                                        Va quality                       0x00000000 (good)
0x0061  00 05 53 6e                                        Vb value                         349038 (3490.38 V instantaneous)
0x0065  00 00 00 00                                        Vb quality                       0x00000000 (good)
0x0069  ff fd be 1b                                        Vc value                         -147941 (-1479.41 V instantaneous)
0x006d  00 00 00 00                                        Vc quality                       0x00000000 (good)
0x0071  00 00 00 00                                        Vn value                         0 (0.00 V instantaneous)
0x0075  00 00 08 00                                        Vn quality                       0x00000800 (test)
```

- `savPdu` (`0x60`) holds `noASDU` (`0x80`, one byte, always 1 from MIDAIR
  senders) and `seqASDU` (`0xA2`) with one `ASDU` (`0x30`). The decoder
  accepts up to `SV_MAX_ASDU` ASDUs and skips the optional `datSet`, `refrTm`,
  `smpRate`, `smpMod` and `gmIdentity` fields (`decode_asdu()` in `sv.c`).
- `svID` (`0x80`) is a VisibleString; the decoder refuses an empty one, one
  longer than `SV_SVID_MAX` or one with a byte outside 0x20..0x7E.
- `smpCnt` (`0x82`), `confRev` (`0x83`) and `smpSynch` (`0x85`) are fixed-width
  big-endian unsigned values of 2, 4 and 1 bytes (`ber_w_fixed_u()`), not
  minimal INTEGERs. `smpCnt` runs 0..3999 (`MD_SMPCNT_WRAP`); `samplerd`
  drops a frame with a larger count and counts a gap as lost samples.
- `seqData` (`0x87`) is 64 bytes: eight (INT32 value, 32-bit quality) pairs in
  the order Ia Ib Ic In Va Vb Vc Vn (`sv_pack_92le()`). Values are
  instantaneous samples: 1 mA per LSB for currents, 10 mV per LSB for voltages.
  Quality 0 is good; `0x00000800` is `SV_Q_TEST` (bit 11), which marks the In
  and Vn slots; `SV_Q_INVALID` is the low two bits.
- `samplerd` reads only APPID, `smpCnt` and the 16 words of `seqData` on its
  fast path (`sv_decode_92le_fast()`), and the detector reads only the six
  phase channels (`md_phase_channels()`).

### 7.3 GOOSE TRIP

From `evidence/protocol/frames.txt`, section "TRIP":

```text
offset  bytes                                            field                              value
0x0000  01 0c cd 01 00 01                                eth.dst                            01-0C-CD-01-00-01 (GOOSE multicast 01-0C-CD-01-00-xx, xx = 0x01)
0x0006  02 00 00 00 00 01                                eth.src                            02-00-00-00-00-01 (example sender MAC)
0x000c  88 b8                                            eth.type                           0x88B8 (IEC 61850-8-1 GOOSE)
0x000e  00 01                                            APPID                              0x0001 (TRIP)
0x0010  00 6d                                            Length                             109 bytes from APPID to end of APDU (frame 123 bytes)
0x0012  00 00                                            Reserved1                          0x0000 (bit 15 = simulation: clear)
0x0014  00 00                                            Reserved2                          0x0000
0x0016  61 63                                            goosePdu (0x61)                    constructed, length 99
0x0018  80 1b 4d 49 44 41 49 52 52 65 6c 61 79 2f 4c 4c  gocbRef (0x80)                     "MIDAIRRelay/LLN0$GO$gcbTrip"
0x0028  4e 30 24 47 4f 24 67 63 62 54 72 69 70                                              (continued)
0x0035  81 01 0e                                         timeAllowedtoLive (0x81)           14 ms
0x0038  82 15 4d 49 44 41 49 52 52 65 6c 61 79 2f 4c 4c  datSet (0x82)                      "MIDAIRRelay/LLN0$TRIP"
0x0048  4e 30 24 54 52 49 50                                                                (continued)
0x004f  83 04 54 52 49 50                                goID (0x83)                        "TRIP"
0x0055  84 08 00 00 00 00 9f 6c 8b 0a                    t (0x84)                           UtcTime 0 s + 10448011/2^24 s = 622749984 ns; quality 0x0A
0x005f  85 01 02                                         stNum (0x85)                       2
0x0062  86 01 00                                         sqNum (0x86)                       0
0x0065  87 01 00                                         simulation (0x87)                  FALSE
0x0068  88 01 01                                         confRev (0x88)                     1
0x006b  89 01 00                                         ndsCom (0x89)                      FALSE
0x006e  8a 01 02                                         numDatSetEntries (0x8A)            2
0x0071  ab 08                                            allData (0xAB)                     constructed, length 8
0x0073  84 02 00 c0                                        [0] trip F1..F8                  bit-string: 8 bits, unused 0; set: F1, F2
0x0077  84 02 00 20                                        [1] close-permit F1..F8          bit-string: 8 bits, unused 0; set: F3
```

- `gocbRef` (`0x80`), `datSet` (`0x82`) and `goID` (`0x83`) are the strings
  `send_goose()` in `qnx/lockoutd/lockoutd.c` writes.
- `timeAllowedtoLive` (`0x81`), `stNum` (`0x85`), `sqNum` (`0x86`),
  `confRev` (`0x88`) and `numDatSetEntries` (`0x8A`) are minimal unsigned BER
  integers (`ber_w_uint()`).
- `t` (`0x84`) is an 8-byte UtcTime: 4 bytes of seconds, 3 bytes of fraction
  of a second in units of 2^-24 s, and a quality byte `0x0A`
  (`goose_utc_from_ns()`). `lockoutd` sends wall-clock time; the example uses
  the decision's sample time in the record, which is why the seconds are 0.
- `simulation` (`0x87`) is written from `goose_frame.test`; `ndsCom`
  (`0x89`) is FALSE. Booleans are one byte, `0x00` or `0xFF`
  (`ber_w_bool()`).
- `stNum` 2, `sqNum` 0 and `timeAllowedtoLive` 14 are what the retransmission
  schedule gives for the first frame after one change since start:
  `goose_retx_init()` sets `stNum` to 1, `goose_retx_change()` adds one and
  restarts `sqNum` at 0, and `goose_retx_sent()` sets the time allowed to live
  to twice the time to the next frame (2 ms for the first repeat) plus 10 ms.
  `lockoutd` starts the schedule with a heartbeat of 1000 ms
  (`goose_retx_init(&L.retx, 1000, ...)` in `lockoutd.c`).
- `allData` (`0xAB`) holds two 8-bit bit-strings (`0x84`). The first byte of
  each is the number of unused bits (0); in the next byte F1 is the most
  significant bit, the first bit transmitted. Here the trip byte `0xC0` sets
  F1 and F2 and the close-permit byte `0x20` sets F3, because F1 was locked,
  F2 tripped and F3 closed. `lk_goose_bits()` (`qnx/lockoutd/lock_core.c`)
  sets a feeder's trip bit in every state except CLOSED and its close-permit
  bit only in CLOSED; a feeder that is not configured has neither.
- The decoder checks that the `goosePdu` fields come in this order
  (`order[]` in `goose_decode()`), that `numDatSetEntries` equals the number
  of entries, and that the dataset has the TRIP shape (`ds_trip_get()`).

### 7.4 GOOSE VPRES

From `evidence/protocol/frames.txt`, section "VPRES" (header, then the fields
after `goID`):

```text
offset  bytes                                            field                              value
0x0000  01 0c cd 01 00 11                                eth.dst                            01-0C-CD-01-00-11 (GOOSE multicast 01-0C-CD-01-00-xx, xx = 0x11)
0x0006  02 00 00 00 00 12                                eth.src                            02-00-00-00-00-12 (example sender MAC)
0x000c  88 b8                                            eth.type                           0x88B8 (IEC 61850-8-1 GOOSE)
0x000e  10 12                                            APPID                              0x1012 (0x1000 + 16 x feeder 1 + node 2)
0x0010  00 88                                            Length                             136 bytes from APPID to end of APDU (frame 150 bytes)
0x0012  00 00                                            Reserved1                          0x0000 (bit 15 = simulation: clear)
0x0014  00 00                                            Reserved2                          0x0000
...
0x0060  84 08 00 00 00 00 9f 6b 1b 0a                    t (0x84)                           UtcTime 0 s + 10447643/2^24 s = 622728049 ns; quality 0x0A
0x006a  85 01 02                                         stNum (0x85)                       2
0x006d  86 01 00                                         sqNum (0x86)                       0
0x0070  87 01 00                                         simulation (0x87)                  FALSE
0x0073  88 01 01                                         confRev (0x88)                     1
0x0076  89 01 00                                         ndsCom (0x89)                      FALSE
0x0079  8a 01 06                                         numDatSetEntries (0x8A)            6
0x007c  ab 18                                            allData (0xAB)                     constructed, length 24
0x007e  83 01 00                                           [0] Va present                   boolean: FALSE
0x0081  83 01 ff                                           [1] Vb present                   boolean: TRUE
0x0084  83 01 ff                                           [2] Vc present                   boolean: TRUE
0x0087  85 03 01 ba 91                                     [3] RMS Va (mV)                  integer: 113297
0x008c  85 03 04 55 b5                                     [4] RMS Vb (mV)                  integer: 284085
0x0091  85 03 04 6b f9                                     [5] RMS Vc (mV)                  integer: 289785
```

- APPID `0x1012` is `GOOSE_APPID_VPRES(1, 2)`: `0x1000` + 16 x feeder +
  node. `samplerd` accepts APPIDs `0x1000` to `0x10FF`, takes feeder and node
  from them, and drops a message for an unconfigured feeder, a node number at
  or above `MD_MAX_FAREND`, or a dataset that is not three booleans followed by
  three integers (`ds_vpres_get()`).
- The dataset is Va, Vb, Vc present (booleans) then the RMS of each phase in mV
  (minimal two's-complement INTEGERs, `ber_w_int()`: 113297 takes three
  bytes). Here node 2 reports phase A gone with 113297 mV left on it, below its
  presence threshold.
- `timeAllowedtoLive` is a fixed 20 ms in the far-end firmware and in `svpub`;
  VPRES does not use the `goose_retx_*()` schedule. The relay does not use it
  either: `edged` judges freshness from the receive time against its own limit
  (`--fresh-ms`).
- `stNum` and `sqNum`: the firmware starts `stnum` at 1, adds one and resets
  `sqnum` on every change of the present bits, and increments `sqnum` on every
  message (`send_vpres()` in `firmware/farend/main.c`); this example is a
  node's first change after power-up. `edged` counts gaps in `sqNum` within
  one `stNum` as lost messages (statistics only). The bench publisher
  `host/svpub/svpub.c` leaves both counters at 0 in its VPRES frames.
- `t` from a far-end node is time since power-up: the node has no clock source
  (comment in `firmware/farend/main.c`).

### 7.5 GOOSE BKR and PROBE

Same layout as TRIP (`evidence/protocol/frames.txt`, sections "BKR" and
"PROBE"). BKR (`0x0002`, from the breaker IED) carries the 52a bits of F1..F8
as an 8-bit bit-string (1 = closed) and a boolean "IED healthy". PROBE
(`0x0003`, from `lockoutd`) carries one 8-bit bit-string of probe-energise
requests.

### 7.6 `/dev/breaker` requests and replies

Each command is one `devctl()` on `/dev/breaker/F<n>` with
`dcmd = __DIOTF(_DCMD_MISC, 0x40 + BKR_CMD_*, uint8_t[IPC_MAX_MSG])`
(`BKR_DCMD()` in `qnx/common/bkr.c`). The numeric value of `dcmd` comes from
the QNX SDP's `devctl.h` and is not computed here. The data buffer is
`IPC_MAX_MSG` bytes in both directions: `bkr_cmd()` copies the request struct
to offset 0 and zero-fills the rest; on return the status is in the devctl
`dev_info_ptr` (the resource manager's `ret_val`) and the reply struct, if
any, is at offset 0 of the same buffer.

In `lockoutd` (`io_devctl()` in `qnx/lockoutd/lockoutd_qnx.inc`) a `dcmd` of
another class or a code below `0x40` gets `ENOSYS`; at most `IPC_MAX_MSG`
bytes are read; `handle()` refuses a request shorter than its struct with
`MIDAIR_REFUSE_BAD`. TRIP, CLOSE_REQUEST, LINECHECK and PROBE reply with
`midair_reply`; STATUS replies with `midair_bkr_status`; HELLO has no reply
data. The role a connection names in HELLO is checked against the effective
uid `ConnectClientInfo()` returned when the connection was opened, when
`lockoutd` was started with a uid for that role (`--role-uid`); which
processes may open the path at all is decided by the security policy through
`secpol_resmgr_attach()`.

The structs travel in the machine's own byte order and alignment. The layouts
in `evidence/protocol/frames.txt` come from `offsetof()` and `sizeof()` in the
same helper, built with the host compiler, not on a QNX target. Three of them:

```text
midair_trip_msg: 40 bytes, alignment 8; request, BKR_CMD_TRIP (feeder role)
  offset size  field
       0    1  feeder
       1    1  phases
       2    2  cause
       4    4  path
       8    8  sample_event
      16    8  sample_decision
      24    8  cycles_decision
      32    4  evidence_id
      36    4  span_hint

midair_reply: 16 bytes, alignment 8; reply to TRIP, CLOSE_REQUEST, LINECHECK, PROBE
  offset size  field
       0    4  result
       4    4  state
       8    8  ack_ns

midair_bkr_status: 48 bytes, alignment 8; reply to BKR_CMD_STATUS
  offset size  field
       0    1  feeder
       1    1  state
       2    1  blind
       3    1  breaker_closed
       4    1  breaker_healthy
       5    1  tokens
       6    1  linecheck_pass
       7    1  reserved
       8    2  cause
      10    1  phases
      11    1  fire_season
      12    4  span_hint
      16    4  evidence_id
      20    4  (padding)
      24    8  since_ns
      32    8  blind_ms_total
      40    4  trips
      44    4  closes
```

`midair_bkr_status` has four bytes of padding at offset 20, before the
8-byte `since_ns`. On the host build the same structs go over a local socket
behind a 4-byte prefix (feeder number and three pad bytes, `host_req` in
`qnx/common/bkr.c`).

## 8. Latency budget, break to dead line

Each stage names the code that sets it and where its number is. No value is
typed in this table: the cells are claim keys (recomputed from `evidence/` by
`tools/check_claims.py`, see `docs/CLAIMS.md`), evidence files, or code
constants by name. Host numbers are functional, not timing claims; target
measurements are still to run (`docs/PROGRESS.md`, items 7.5 and 16.5).

| # | stage | set by (code) | number lives in | status |
|---|---|---|---|---|
| 1 | Conductor parts; the station sees an event | sample period `MD_FS_HZ`; triggers `ev_di_frac`, `ev_di_min_a`, `ev_burst` (`qnx/detect/feeder.c`) | `sample_event` vs `t_evt_s` in `site/public/relay/records.json` | simulated feeder |
| 2 | SV frame to `feederd` | `samplerd` receive, ring and pulse (`qnx/samplerd/samplerd.c`); `feederd` loop (`qnx/feederd/feederd.c`, `max_latency_ns`, `deadline_misses` in `status_F<n>`) | lost samples: `lost.1f.lost`, `lost.8f.lost` of `lost.1f.sent`, `lost.8f.sent` (`evidence/lost/`) | host functional; on target: to run |
| 3 | Far end reports the lost phase | presence every half cycle (`firmware/farend/fe_logic.c`), sent at once on change and on a fixed 4 ms grid (`fe_logic.c`, `main.c`); `edged --fresh-ms` | per-node `late`, `stale_events`, `stale_ms` in `evidence/pipeline/host_break.json` (`edged`); effect of a 50 ms late link: `late50` run in `site/public/relay/records.json` | host functional |
| 4 | Detector decision, break to `md_decision` | `settle_ms`, `decide_window_ms`, the 5 ms rule in `break_far.c`, `deadline_ms` | `heldout.ieee34.full.p50_ms`, `heldout.ieee34.full.max_ms`, `heldout.ieee123.full.p50_ms`, `heldout.ieee123.full.max_ms`; station-only: `heldout.ieee34.single.p50_ms`, `heldout.ieee123.single.p50_ms` (`evidence/heldout/RESULTS.md`) | detector library on recorded waves |
| 5 | `BKR_CMD_TRIP`: lock file written and synced, GOOSE TRIP sent, hardwired line set, reply | `handle()` and `apply()` in `qnx/lockoutd/lockoutd.c`; `lockfile.c` | `ack_us` in the `feederd` trip lines and `persist_us` in the `lockoutd` trip line (`evidence/pipeline/host_break.json`, `evidence/lockout/host_e2e.json`) | host functional; on target: to run |
| 6 | Trip reaches the breaker's trip coil | GOOSE TRIP retransmission (`goose_retx_sent()`), hardwired output (`midair_gpio_set()`); modelled as `T_IO_S` (`host/eval/metrics.py`) | model stated in `evidence/heldout/RESULTS.md` ("Breaker model"); host demo: `demo.host.trip_ms` (`evidence/demo/host.json`) | modelled; host functional |
| 7 | Breaker opens | breaker IED; modelled as `T_BREAKER_S` (`host/eval/metrics.py`) | model stated in `evidence/heldout/RESULTS.md`; host demo: `demo.host.open_ms` | modelled; physical rig: to run |
| 8 | The fall the budget must beat | free fall from the conductor height (`host/sim/`) | per break `t_land` in `evidence/dev/rows.jsonl`; host demo: `demo.host.land_ms` | simulated |
| = | Dead before ground | stages 4 + 6 + 7 against stage 8 (`score()` in `host/eval/metrics.py`) | `heldout.ieee34.full.air`, `heldout.ieee123.full.air`, `heldout.both.full.covered_breaks`; host demo: `demo.host.dead_before_ground` | held-out simulation; host functional |
