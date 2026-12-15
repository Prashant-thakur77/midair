# MIDAIR rig bring-up

A staged bench bring-up of the table-top rig: the 24 V supply, the station box (NUCLEO-H743ZI2),
the far-end node (W5500-EVB-Pico), the process bus, the Raspberry Pi 5 relay, the hardwired trip
line, the pre-close line check, one drop, and a power cut with the lock held. Do the stages in
order; each one assumes the one before passed.

> [!WARNING]
> **Low voltage only.** The only energy source is a fused, current-limited 24 V DC bench supply;
> the model line peaks at about 12 V (`hardware/BOM.md`, `hardware/WIRING.md`). Never connect any
> part of the rig, the boards or the sensing circuits to mains, and never use a mains transformer
> as the source. Read [hardware/SAFETY.md](../hardware/SAFETY.md) before stage 1.

## Before you start

**Status.** Neither board has been flashed yet (`firmware/README.md`, "Not yet run on hardware";
`docs/PROGRESS.md` items 9.5, 10.2, 16.7). Pin and ADC-channel choices come from the STM32H743
datasheet and must be checked against the NUCLEO-H743ZI2 user manual (UM2407) before soldering
(`hardware/WIRING.md`). This document describes what the code says should happen; the first
bring-up is also the first test of that.

**Open item: there are no settings for the rig yet.** `scripts/deploy.sh <pi> --rig` changes only
the HMI's label for F1 (`site()` in `host/eval/target_conf.py`). The relay settings and the
far-end node list it installs are the IEEE 13 development settings
(`evidence/quickstart/15-target-conf-rig.txt`):

```text
F1 node 0 phases 7 vthr 1441.066
F1 node 1 phases 6 vthr 1441.066
F1 node 2 phases 7 vthr 166.277
F1 node 3 phases 7 vthr 1441.066
...
# MIDAIR relay settings for ieee13 (host/eval/target_conf.py)
mode full
nominal_v_ln 2401.7771198288433
oc51_pickup_a 793.4351638958663
```

The rig has one far-end node, whose firmware takes 8485 mV RMS as its default nominal phase
voltage (`v_ln_nom_mv` in `firmware/farend/main.c`), and its currents are those of 12 V bulbs.
With these files the line check in stage 7 cannot pass (it needs every configured node, and each
reported RMS must reach the node's `vthr`), and the break detector's current thresholds will not be
reached in stage 9. Stages 1 to 6 do not depend on them. Before stage 7, F1 needs a node list and
relay settings on the rig's scale, written by a script from measured rig values (the project rule
is that no setting or number is typed by hand). No script does this yet; ask Prashant before
writing one. All three `feederd` processes read the same `feeders.conf` (`qnx/image/slm-rpi5.xml`),
so a rig-only F1 also needs its own settings file in the SLM configuration.

**Record everything.** Keep a serial log of both boards for every stage (any serial terminal with
logging, 115200 8N1), and save captures and logs under `evidence/` (for example
`evidence/rig/<date>/`) so a script can read them later. Do not copy numbers into documents by
hand.

**What you need on the bench:** the parts in `hardware/BOM.md` (the expected reading at each
probe point, with its arithmetic, is in `hardware/TEST_POINTS.md`); a multimeter; an oscilloscope or
logic analyser for stage 6; a laptop on the process-bus switch with Wireshark or `tcpdump`; the
host build (`make build`) for `build/host/capture`; the firmware images from `scripts/build-fw.sh`
([QUICKSTART.md](QUICKSTART.md#9-firmware-images-optional)); the Pi 5 image and deploy from
[QUICKSTART.md](QUICKSTART.md#11-raspberry-pi-5-qnx-80-aarch64).

## Why the stages are in this order

The station box never energises the line on its own. Its source driver is enabled only while the
main contact is closed or the probe contact is on (`st_driver_enable()` in
`firmware/station/st_logic.c`), and it closes only on the relay's close permit in the GOOSE TRIP
dataset (it powers up open: `st_init()`). The probe also comes only from the relay (GOOSE PROBE,
published by `lockoutd`). So the first time the line carries voltage is the line-check probe in
stage 7, after the Pi 5 has joined; "line energised" is stage 8. The hardwired trip line is driven
by `lockoutd` on the Pi, so it is checked after the Pi joins too.

| Stage | What | Needs |
|---|---|---|
| 1 | Supply, current limit, no load | supply, fuse |
| 2 | Station box firmware alone | Nucleo, USB, DRV8313 on the supply |
| 3 | Process bus traffic | switch, laptop |
| 4 | Far-end node VPRES | Pico, dividers at the far end |
| 5 | The Pi 5 relay joins | Pi 5 with the MIDAIR image |
| 6 | Hardwired line edges | opto-coupler, scope or logic analyser |
| 7 | The line-check probe | rig settings (open item above) |
| 8 | Line energised, in service | stage 7 passed |
| 9 | One drop | latch, break wire, ground plate, camera |
| 10 | Power cut with the lock held | F1 locked after stage 9 |

## Stage 1: supply with a current limit and no load

**Setup.** Bench supply alone, output off, nothing connected. Fuse in the positive output lead:
3 A or the supply's limit, whichever is lower (`hardware/SAFETY.md`).

**Steps.**

1. Set the output voltage to 24 V and the current limit at or below the fuse rating. For the first
   power-up of new hardware, start the limit low and raise it only when a stage needs it.
2. Turn the output on with nothing connected; read the voltage on the supply and with a multimeter
   at the end of the fused lead.
3. Turn the output off. Short the leads, turn the output on for a moment, and watch the supply go
   into constant-current at the limit. Off again; remove the short.

**Expected.** The supply's own display: the set voltage with no load and about zero current; in
the short, the constant-current indicator and the limit you set.

**Pass criteria.** The multimeter agrees with the display at the fused end; the supply limits in
the short; the fuse holds.

**If it fails.** A supply that does not limit is not used for this rig. A blown fuse in step 3
means the limit is above the fuse rating: lower the limit, replace the fuse.

## Stage 2: the station box firmware alone

**Setup.** NUCLEO-H743ZI2 on USB (ST-LINK), nothing else connected to it for steps 1 to 4. Then
the DRV8313 and the LC filters wired per `hardware/WIRING.md` ("DRV8313 and the line"), the
DRV8313's VM on the stage 1 supply, and no load on the line.

**Steps.**

1. Flash: copy `build-fw/station/station.bin` to the `NOD_H743ZI2` USB drive (`firmware/README.md`).
2. Open the ST-LINK virtual COM port at 115200 8N1 with logging on; press the reset button.
3. Type `status` twice, a few seconds apart.
4. Type `hw 0` (the hardwired line is not wired until stage 6) and `feeder 1`.
5. Power off; wire the DRV8313 and filters; power the Nucleo, then turn the supply on.
6. Measure AC voltage phase to neutral at the filter outputs; read the supply's current.
7. With the current and voltage sensors connected and nothing flowing (supply on, line open), type
   `zero 0` to `zero 6` (channels 0 to 6 are Ia, Ib, Ic, I_plate, Va, Vb, Vc, the order in
   `send_sv()` in `firmware/station/main.c`). The firmware starts with default gains (`cal[]` in
   the same file); change one with `cal <ch> <gain_q16>` only against a reference meter, and record
   what you set.

**Expected.** The firmware's own lines (formats from `firmware/station/main.c`):

- Boot: `{"boot":"midair-station","feeder":1,"link":"up"|"down"|"init_failed","mac":"02:4d:..."}`.
  The box waits up to 5 s for the Ethernet link at power-up; with no cable, `"link":"down"`.
- `status`: `{"feeder":..,"closed":..,"probing":..,"alarms":..,"hw":..,"fire":..,"amp":..,"sv_sent":..,"sv_fail":..,"goose_rx":..,"goose_bad":..,"overruns":..,"opens":..,"closes":..}`.
- Every accepted command answers with a `status` line; anything else gets
  `{"error":"unknown command"}`.
- LEDs (`firmware/station/board.h`): red on (open), green off, yellow on (alarm).
- `"alarms"` has bit 4 (no TRIP dataset since power-up); with `hw 1` (the default) also bit 2
  (hardwired line static) (`firmware/station/st_logic.h`).

**Pass criteria.**

- `"closed":0`, `"probing":0`: the box powered up open.
- `"sv_sent"` larger in the second `status` than in the first (the box samples and publishes even
  with no relay); `"sv_fail"` and `"overruns"` stay 0.
- After `hw 0`, `"alarms"` is 4 and `"hw"` no longer matters.
- Step 6: no AC voltage on the filter outputs and the supply current at the driver's idle draw: the
  source stays off while the contact is open.

**If it fails.**

- No boot line: wrong port or speed, or the copy to `NOD_H743ZI2` did not finish; re-flash.
- `"link":"init_failed"`: Ethernet (RMII) set-up failed; this is part of the open bench check
  (`docs/PROGRESS.md` 9.5).
- `"overruns"` rising: the main loop misses sample halves; stop any serial flood and report it.
- Voltage on the line in step 6: power down at once. The driver enable (PF13) and sleep (PF12)
  must be low while open; check the wiring against `hardware/WIRING.md` and `apply_outputs()`.
- More: [TROUBLESHOOTING.md](TROUBLESHOOTING.md#rig-firmware-and-leds).

## Stage 3: process bus traffic seen on the wire

**Setup.** The unmanaged switch; the station box's RJ45 and the laptop on it. Power the switch
before the box (speed and duplex are matched only at the box's boot).

**Steps.**

1. On the laptop, capture the two IEC 61850 Ethertypes:

   ```sh
   sudo tcpdump -i <iface> -e -nn 'ether proto 0x88ba or ether proto 0x88b8'
   ```

   or in Wireshark the display filter `sv || goose`, or MIDAIR's own decoder (raw socket, so root):

   ```sh
   sudo build/host/capture <iface> 10 0 evidence/rig/<date>/stage3.pcap
   ```

2. For comparison, open `evidence/interop/midair_frames.pcap` (frames from MIDAIR's encoders on the
   development host) in Wireshark.

**Expected** (field values from `docs/PROTOCOL.md` and `firmware/station/main.c`):

- SV: Ethertype `0x88BA`, destination `01:0c:cd:04:00:01`, APPID `0x4001`, svID `MIDAIR_F1`,
  `smpCnt` counting 0 to 3999 and wrapping, about 4,000 frames per second.
- GOOSE BKR from the box: Ethertype `0x88B8`, APPID `0x0002`, goID `BKR`, datSet
  `MIDAIRBreaker/LLN0$BKR`, repeated (heartbeat) with `stNum` changing only when the box's state
  changes.
- `capture` ends with a line `summary: sv=... goose=... rejected=... other=...`
  (`host/tools/capture.c`).

**Pass criteria.** Both kinds present; `rejected=0`; Wireshark marks no frame malformed; SV
`smpCnt` steps by one.

**If it fails.** No frames: the laptop's interface is wrong or down, or the box booted before
the switch (`"link":"down"`: reset the box). Frames rejected by `capture` but shown by Wireshark:
capture both and compare with `evidence/interop/midair_frames.pcap`; it is a codec mismatch to
report. SV missing but BKR present: check `"sv_fail"` on the box.

## Stage 4: the far-end node publishes VPRES

**Setup.** W5500-EVB-Pico with the three dividers and buffers at the far end of the line
(`hardware/WIRING.md`, "Far-end node"); its RJ45 on the switch; a debug probe on UART0 (GP0/GP1).
The line is still dead (stage 2), so the inputs sit at 0 V.

**Steps.**

1. Flash: hold BOOTSEL while plugging in USB, copy `build-fw/farend/farend.uf2` to `RPI-RP2`.
2. Open UART0 at 115200 8N1 with logging; reset.
3. Type `feeder 1`, `node 0`, `phases 7`, then `zero` (inputs at 0 V now), then `status`. Settings
   live in RAM only (no flash write in `firmware/farend/main.c`): repeat this after every power-up.
4. Capture on the laptop as in stage 3.

**Expected** (formats from `firmware/farend/main.c`):

- Boot: `{"boot":"midair-farend","w5500":0,"mac":"02:4d:..."}`; `"w5500"` -1 means the chip's
  version register did not read back, -2 that the MACRAW socket did not open
  (`firmware/farend/w5500.c`).
- `status`: `{"feeder":1,"node":0,"phases":7,"vnom_mv":..,"present":..,"rms_mv":[..,..,..],"sent":..,"send_fail":..,"overruns":..,"link":..}`.
- On the wire: GOOSE APPID `0x1010` (`0x1000 + 16 x feeder + node`, `docs/PROTOCOL.md`), goID
  `VPRES`, datSet `MIDAIRFarEnd1_0/LLN0$VPRES`, every 4 ms and at once on a change.

**Pass criteria.** `"w5500":0`; `"link":1`; `"present":0` and `"rms_mv"` near zero on a dead
line; `"sent"` rising between two `status` lines; `"send_fail"` and `"overruns"` stay 0; VPRES
frames at a steady 4 ms period in the capture.

**If it fails.** See [TROUBLESHOOTING.md](TROUBLESHOOTING.md#rig-firmware-and-leds). `"present"`
not 0 on a dead line means the offsets were not zeroed or a buffer bias is wrong (the MCP6002
stages are biased at 1.65 V).

## Stage 5: the Pi 5 relay joins

**Setup.** Raspberry Pi 5 with the MIDAIR image, deployed with `scripts/deploy.sh <pi> --rig`
([QUICKSTART.md](QUICKSTART.md#11-raspberry-pi-5-qnx-80-aarch64)); its Ethernet on the switch; a
USB-UART or the debug probe on the Pi's serial console. Station box `hw 0` still.

**Steps.**

1. Boot the Pi. From the laptop: `scripts/target-test.sh <pi>`.
2. Capture on the laptop as in stage 3.
3. On the station box, `status`.
4. On the Pi: `on -T midair_crew_t -u 2007:2000 /data/midair/bin/bkrctl status 1` (a root shell
   with no MIDAIR type is refused by design: refusal 4 in `scripts/target-test.sh`).
5. Read `/data/midair/log/lockoutd.log`.

**Expected.**

- `evidence/target/<pi>/target-test.txt` ends with `N passed, 0 failed`.
- New on the wire: GOOSE TRIP from the Pi, APPID `0x0001` (`docs/PROTOCOL.md`), published by
  `lockoutd` from its boot.
- Station `status`: `"alarms"` no longer has bit 4, `"goose_rx"` rising, `"closed":0`. On a first
  boot every feeder is LOCKED (no lock file yet, "unknown is locked"), so the trip bit is set and
  the box stays open.
- `bkrctl status 1` prints the JSON of `qnx/tools/bkrctl.c`, with `"state":2` (LOCKED),
  `"breaker_healthy":1` once the box's BKR is heard, and `"blind":0` once `feederd_F1` is
  connected. On a first boot `"cause":100` (no valid lock file).
- `lockoutd.log` has JSON events (`qnx/lockoutd/lockoutd.c`): `boot`, then `goose_up`,
  `feederd_connected` for each feeder, and `breaker_health` for F1 with `"healthy":true`.

**Pass criteria.** `target-test.sh` passes; the box hears TRIP and stays open; F1 LOCKED with a
healthy breaker and not blind.

**If it fails.** `"healthy":false` for F1: the Pi does not hear the box's BKR (check the
interface `cgem0` in `qnx/image/slm-rpi5.xml` and stage 3 again). Box still has bit 4: the box
does not hear TRIP (switch, or the box's `feeder` setting). `target-test.sh` failures:
[TROUBLESHOOTING.md](TROUBLESHOOTING.md#qnx-target-and-qemu).

## Stage 6: hardwired trip line edges

**Setup.** The opto-coupler between the Pi and the box per `hardware/WIRING.md` ("Hardwired trip
line"): Pi GPIO17 through 1 kOhm to the opto LED; opto transistor collector to Nucleo PF14, emitter
to Nucleo GND. Scope or logic analyser on PF14 (Zio D4). `lockoutd` runs with `--gpio 17,-1,-1`
(`qnx/image/slm-rpi5.xml`) and must have been built with `MIDAIR_RPI_GPIO_INCLUDE`.

**Steps.**

1. On the box: `hw 1`, then `status`.
2. Look at PF14 on the scope while F1 is LOCKED.
3. Unplug the opto's output wire for a moment; `status`; plug it back; `status`.

**Expected** (`hardware/WIRING.md`, `firmware/station/st_logic.h`): the line toggles every 20 ms
while the feeder must be open and every 5 ms while it may stay closed; no edges for 40 ms means
the relay is lost. Polarity does not matter. `"hw"` in `status`: 0 unknown, 1 healthy pattern,
2 trip pattern, 3 static. LEDs: yellow on while any alarm bit is set.

**Pass criteria.** With F1 LOCKED: edges every 20 ms on the scope and `"hw":2`. Unplugged: `"hw":3`,
`"alarms"` has bit 2, yellow on, and the contact does not move (normal season; `"fire":0`). Plugged
back: `"hw":2` and bit 2 clears.

**If it fails.** No edges at all: `lockoutd.log` says `built without the rpi_gpio client; --gpio
drives no pin`, so rebuild with `MIDAIR_RPI_GPIO_INCLUDE`; or the opto is wired backwards (check
the LED with a meter). Edges on the scope but `"hw"` stays 3: PF14 is not the pin the edges reach
(Zio D4 on this board; check against UM2407).

## Stage 7: the line-check probe

**Setup.** Stages 1 to 6 passed. **The rig settings from "Before you start" are installed**;
without them this stage fails by design of the current files. The line has its load (the 12 V
bulbs, `hardware/BOM.md`). Hands clear of the line. Station box and far-end node set as in stages
2 and 4.

**Steps.**

1. Open the control room at `http://<pi>:8080/`, Lockout screen, feeder F1.
2. Two different crew members confirm a close. The demo crew file holds two ids whose PINs are in
   `host/eval/target_conf.py` (`CREW`); `crew.txt` says to replace them for any real use. From a
   shell instead: `on -T midair_crew_t -u 2007:2000 /data/midair/bin/bkrctl close 1 <crew id> <PIN>`,
   once per crew member.
3. Watch the station box's serial log, the far-end node's `status`, the capture, and
   `/data/midair/log/linecheck.log`.

**Expected.**

- First confirmation: "Recorded. A second, different crew member must confirm within 60 seconds."
  (`bkrctl`: `tokens`). Second: "Two crew agree. The line check is running now ..." (`bkrctl`:
  `linecheck`, state 3, `CLOSE_PENDING_TEST`). Words from `qnx/crewd/cw_proto.c`.
- On the wire: GOOSE PROBE, APPID `0x0003`, for at most 250 ms (`LK_PROBE_MAX_NS`,
  `qnx/lockoutd/lock_core.h`).
- The box turns its probe contact on for its probe window (`probe_ms`, 200 ms by default in
  `firmware/station/main.c`), which energises the line through 100 ohm per phase; `"probing":1`
  if you catch it.
- The far-end node reports all three phases present during the probe.
- `linecheck.log` prints one line (`qnx/linecheck/linecheck.c`):
  `{"ev":"linecheck","feeder":1,"result":"pass","missing":0,...,"why":"every node saw every phase",...}`.
- `lockoutd.log`: `linecheck_result` with `"pass":1`, then a `close`.

**Pass criteria.** `"result":"pass"`; the probe on the wire for no longer than 250 ms; then the
close (stage 8).

**If it fails.** `linecheck.log` gives the reason in `"why"`:

| `why` | Meaning | Do |
|---|---|---|
| `far end did not see the probe on every phase` | A phase did not reach the node during the probe, or its RMS is below `vthr` | Check the line and the far-end `status`; check `vthr` is on the rig's scale |
| `no far-end node configured` | `farend.conf` has no F1 line | Install the rig's node list |
| `no VPRES table: cannot hear the far end` | `samplerd` is not running | See [SLM restarts](TROUBLESHOOTING.md#slm-restarts) |
| `breaker reported closed: the probe needs it open` | The box says its contact is closed | Check the box's `status` |
| `lockoutd refused the probe (<code>)` | Usually `-10`: breaker IED unhealthy | Back to stage 5 |

A failed line check locks the feeder again with cause 102. That is the behaviour, not a fault:
the close must not happen while a phase is missing.

## Stage 8: the line energised, in service

**Setup.** Stage 7 passed.

**Steps.**

1. Station `status`; far-end `status`.
2. On the Pi: `on -T midair_crew_t -u 2007:2000 /data/midair/bin/mdstat 1` (feederd's live
   status, `qnx/tools/mdstat.c`).
3. Measure phase-to-neutral AC voltage at the far end with the multimeter.
4. Switch the events that must not trip, one at a time: a bulb branch, the motor, the capacitor
   bank (`hardware/BOM.md`).

**Expected.**

- Station: `"closed":1`, `"closes"` up by one, green LED on, red off; yellow off with every alarm
  clear; the hardwired line now toggles every 5 ms (`"hw":1`).
- Far end: `"present":7`; `"rms_mv"` on each phase near the line's RMS.
- `mdstat`: `samples` rising, `lost_samples` steady, `v_rms` and `i_rms` non-zero, the far-end
  node fresh.
- The control room shows F1 in service.
- No trip on the events in step 4.

**Pass criteria.** All of the above, the multimeter agreeing with the far-end `rms_mv` and the
station's voltage channels within your calibration, the ground-plate LED strip dark, and the
supply not in current limit.

**If it fails.** The box closed but the far end shows a phase missing: wiring after the main
contact (`hardware/WIRING.md`). The supply limits: a short or too low a limit, so open the line
(power off the supply) before looking. A trip on a non-break event is a finding: record it
(serial log, `/data/midair/events/F1/`), do not retune by hand.

## Stage 9: one drop

**Setup.** Stage 8 in service. The breakable span on the solenoid latch or servo; the thin
enamelled break-wire loop through the span clamp to PF15 and GND; the ground plate on its tile with
47 ohm to neutral and the LED strip; the camera at 240 fps on a tripod. **Keep hands and the
camera out of the span's fall path while the latch is armed** (`hardware/SAFETY.md`).

**Steps.**

1. Start the serial logs of both boards and a capture on the laptop; start the camera.
2. Arm the latch; step back; release it.
3. After the wire lands: station `status`; the control room's fall clock; on the Pi,
   `ls /data/midair/events/F1/`.
4. Try to close F1 with two crew (stage 7 steps).

**Expected.**

- The station box prints one timing record on its own clock (`firmware/README.md`):

  ```text
  {"timing":{"break_to_trip_rx_us":...,"trip_rx_to_open_us":...,"open_to_izero_us":...,"break_to_izero_us":...,"stnum":...,"reason":1}}
  ```

  `reason` 1 = GOOSE TRIP, 2 = hardwired line, 3 = relay lost in fire season. These are measured
  by a device that is not the relay.
- `"opens"` up by one; red LED on.
- `lockoutd.log`: a `trip` event for feeder 1 with the detector's cause (`qnx/detect/md_types.h`;
  1 is a break confirmed by far-end voltage loss); F1 LOCKED.
- The recorder writes `F1/<UTC time>_<cause>/record.cfg`, `record.dat` and `event.json` under
  `/data/midair/events/` (`docs/PROTOCOL.md` section 6).
- The far end shows the broken phase missing.
- Step 4: the line check fails on the broken phase and F1 stays LOCKED (cause 102).

**Pass criteria.** A timing record printed; the ground-plate LED strip stays dark when the wire
lands (the plate is not energised); F1 LOCKED; the close refused. Whether the wire was dead before
it landed is read from the record and the slow-motion video by a script, not by eye: the physical
campaign that turns drops into numbers (`docs/PROGRESS.md` 16.7) is still to be written and run.

**If it fails.**

- No timing record: the box prints one only after a rising edge on PF15 (the break-wire loop
  opening), then its contact opening, then every phase current falling below its current-zero
  level (`i_zero_ma`, 30 mA by default in `firmware/station/main.c`; `st_on_break()` and
  `st_on_current()` in `firmware/station/st_logic.c`). Check the loop, then whether the contact
  opened (`"opens"`), then the current channels' zero offsets. If the contact opened on the
  hardwired line before any GOOSE TRIP arrived, `break_to_trip_rx_us` is 0.
- No trip, line still live, strip lit: cut the 24 V supply first. Then: is F1 running the rig
  settings ("Before you start")? Does `mdstat 1` show the far-end node fresh before the drop?
- `reason` 2 instead of 1: the hardwired line beat GOOSE. Not a failure, but capture both and
  report it.

## Stage 10: power cut with the lock held

**Setup.** F1 LOCKED after stage 9 (the wire still down or re-hung but not yet line-checked). Note
the station's `"closes"` and `"opens"`.

**Steps.**

1. On the Pi: `on -T midair_crew_t -u 2007:2000 /data/midair/bin/bkrctl status 1`; keep the line.
2. Pull the Pi 5's power. Wait. On the box: `status`.
3. Restore the Pi's power; let it boot (SLM starts `lockoutd` first, and on the MIDAIR image the
   network only after it: `qnx/image/rpi5/midair-start.build`).
4. `bkrctl status 1` again; station `status` again.
5. One crew member tries to close F1.

**Expected.**

- With the Pi down: the box's hardwired line goes static (`"hw":3`, alarm bit 2), then the TRIP
  dataset expires (alarm bit 1); yellow on. In normal season the contact stays where it is: open.
- After boot: `lockoutd.log` has a `boot` event with `"lock_file":"valid"`; `bkrctl status 1`
  shows the same `"state"` and `"cause"` as in step 1; the hardwired line shows the trip pattern
  (`"hw":2`); the box's alarms clear and it stays open.
- Step 5: "Recorded. A second, different crew member must confirm within 60 seconds." and no
  close.

**Pass criteria.** Same state and cause before and after; the station's `"closes"` unchanged
across the whole stage (the box never closed); the one-person close does not close.

**If it fails.** `"lock_file":"none_or_invalid"` with every feeder LOCKED (cause 100): still safe
(unknown is locked), but the lock file did not survive; check the storage under
`/data/midair/lock/`. `"closes"` went up: stop and report it; this is the hazard the lock exists
for (`docs/HAZARDS.md` H2 and H5).
