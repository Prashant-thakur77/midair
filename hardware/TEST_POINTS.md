# Test points

Every signal on the rig you can probe, where to put the probes, what you
should see, and what it means if you do not. Low voltage only: the only
source is the fused, current-limited 24 V DC bench supply (`SAFETY.md`).

How the expected values were found:

- Values with arithmetic next to them come from the component values in
  `BOM.md` and `WIRING.md` and the constants in the firmware
  (`firmware/station/main.c`, `firmware/farend/main.c`,
  `firmware/station/st_logic.h`). They are ideal: a real driver, real
  resistors and a real meter will read somewhat differently. They are not
  measurements.
- Values labelled "datasheet" are typical figures from the part's datasheet.
- Values labelled "estimate" are neither: treat them as rough guides.
- Nothing in this file has been measured on a built rig yet.

Meter notes: a typical handheld meter's AC volts range is calibrated for
sine waves around 50 Hz, which suits the filtered line; on a PWM pin it reads
nonsense, so use DC volts there (it reads the average). "GND" below means the
station box ground (Nucleo GND, the DRV8313 GND and the supply's negative),
unless the row says otherwise. Where a value depends on how the neutral rail
is referenced, the row says so: see Open question 1 in `ASSEMBLY.md`.

## Numbers used throughout

| Quantity | Arithmetic | Value |
|---|---|---|
| SPWM frequency | TIM1 at 200 MHz, centre-aligned, ARR 5000: 200 000 000 / (2 x 5000) | 20 kHz |
| Sine frequency | 20 kHz / 400 table entries | 50 Hz |
| Default amplitude | `pwm_amp_milli = 800` at boot | 0.8 of full scale |
| Duty cycle of each IN pin | 0.5 + 0.5 x (amp / 1000) x sin(wt) | 0.1 to 0.9 at amp 800 |
| Phase voltage peak, phase to the 3-phase star point | 24 V x 0.5 x (amp / 1000) | 9.6 V at amp 800; 12 V at amp 1000 |
| Phase voltage RMS | peak / sqrt(2) | 9.6 / 1.414 = 6.79 V at amp 800; 12 / 1.414 = 8.49 V at amp 1000 |
| Line-to-line RMS | phase RMS x sqrt(3) | 6.79 x 1.732 = 11.76 V at amp 800; 8.49 x 1.732 = 14.70 V at amp 1000 |
| DC level of every phase, to GND | 24 V x average duty 0.5 | 12 V |
| LC cut-off | 1 / (2 x pi x sqrt(1 mH x 10 uF)) = 1 / (2 x pi x 1.0e-4 s) | 1591.5 Hz, about 1.6 kHz |
| Ideal attenuation of the 20 kHz ripple | (1591.5 / 20 000)^2 for a second-order filter, unloaded | 0.0063, about -44 dB (ideal estimate) |
| Inductor ripple current, worst case (duty 0.5) | 24 V x 0.5 x (1 - 0.5) / (1 mH x 20 kHz) | 0.30 A peak to peak |
| Capacitor reactance at 50 Hz | 1 / (2 x pi x 50 x 10 uF) | 318.3 ohm |
| INA240A2 transfer | 50 mOhm x 50 V/V | 2.5 V per A |
| INA240A2 linear range around 1.65 V | +/-1.65 V / 2.5 V/A | +/-0.66 A |
| Station ADC step | 3.3 V / 4096 | 0.806 mV per count |
| Current per count | 0.806 mV / 2.5 V/A | 0.322 mA (firmware gain 21123 / 65536 = 0.3223) |
| Divider 1:12 at the ADC | phase peak / 12 | 9.6 / 12 = 0.80 V at amp 800; 12 / 12 = 1.00 V at amp 1000 |
| Voltage per count | 0.806 mV x 12 | 9.67 mV (firmware: 63373 / 65536 = 0.967 x 10 mV; far end: 9668 uV) |
| Far-end nominal | `vnom` default 8485 mV = 12 V / sqrt(2) | 8.485 V RMS = 1.0 pu |
| Far-end presence threshold | 0.6 pu x 8485 mV | 5091 mV RMS phase to neutral; 0.6 x sqrt(3) x 8485 = 8818 mV line to line |
| Opto LED current | (3.3 V - 1.2 V) / 1 kOhm, with the PC817 forward voltage of 1.2 V (datasheet typical) | about 2.1 mA |

## 1. Supply and driver

| ID | Where | Meter | You should see | If you do not |
|---|---|---|---|---|
| TP1 | Bench supply output terminals, before the fuse | DC V | 24 V, and the current-limit setting you chose on the supply's display | Supply set wrong or faulty. Do not go on. |
| TP2 | DRV8313 VM to GND, after the fuse | DC V | 24 V (the same as TP1 less a few mV across the fuse) | 0 V: fuse blown or open wire. A reading well below 24 V with the supply in current limit: a short on VM; switch off and find it. |
| TP3 | Fuse, supply off, both ends | Continuity | Beep (fuse intact) | Replace the fuse with the rated one (3 A or the supply's limit, whichever is lower) and find out why it blew. |
| TP4 | DRV8313 V3P3 pin, if the breakout brings it out | DC V | About 3.3 V (DRV8313 internal regulator, datasheet) with VM present | Driver not powered, damaged, or the breakout does not expose it. |
| TP5 | PE9, PE11, PE13 (IN1, IN2, IN3) to GND | DC V | About 1.65 V on each: the PWM runs from boot whether or not the source is enabled, and its average over a cycle is 3.3 V x 0.5 = 1.65 V | 0 V or 3.3 V steady: firmware not running or the timer pins not configured; check the station console boots. With a scope: 20 kHz, duty swinging 10 % to 90 % at 50 Hz (amp 800). |
| TP6 | PF13 (EN1-3, tied) and PF12 (nSLEEP) to GND | DC V | 0 V while the breaker is open and not probing; 3.3 V while the main contact is closed or the probe contact is closed (`st_driver_enable`) | 3.3 V with the breaker open: wiring swapped with another pin, or a short. 0 V while `status` says `"closed":1`: open wire. |
| TP7 | DRV8313 OUT1, OUT2, OUT3 to GND (before the inductors), source enabled | DC V | About 12 V each (24 V x average duty 0.5) | 0 V: driver disabled (TP6), nRESET low, or in fault (nFAULT low, if your breakout shows it). 24 V or 0 V steady: one half-bridge stuck; switch off. |
| TP8 | Same pins, source disabled (EN low) | DC V | No defined value: the outputs are high impedance, so the meter shows whatever the filter capacitors hold, drifting | Not a fault by itself. |

## 2. LC filters and the line

| ID | Where | Meter | You should see | If you do not |
|---|---|---|---|---|
| TP9 | Each filter output (after the 1 mH, at the 10 uF) to GND, source enabled | DC V | About 12 V (the DC level of the phase) | Much lower: inductor open or a short to GND after the filter. |
| TP10 | Each filter output to the neutral rail, source enabled | AC V | 6.79 V RMS at amp 800, 8.49 V RMS at amp 1000, if the neutral rail sits at the phases' star point (12 V above GND). If the neutral rail is GND, the AC part is the same but the DC meter reading between them is 12 V. See Open question 1. | Near 0 V AC: no sine (amp 0, or the driver is not switching). Very different between phases: one inductor or capacitor missing or wrong value. |
| TP11 | Between two filter outputs (A-B, B-C, C-A) | AC V | 11.76 V RMS at amp 800; 14.70 V RMS at amp 1000. Equal on all three pairs | One pair low: that pair has a phase missing. All low: amplitude lower than set (driver drop, or `amp` not what you think: check `status`). |
| TP12 | Same pair, meter on DC V | DC V | About 0 V: every phase sits at the same 12 V DC level | A few volts: one phase's duty is off-centre (firmware or wiring). |
| TP13 | Frequency at TP11, if the meter has a Hz range | Hz | 50.00 Hz (or whatever `freq <mHz>` set, 45 000 to 65 000 mHz) | 20 kHz or noisy readings: filter not filtering (capacitor open). |
| TP14 | Each inductor, supply off | Resistance | Low, a fraction of an ohm to about an ohm depending on the part (estimate; see its datasheet DCR) | Open: broken winding or joint. |
| TP15 | Each 10 uF film capacitor, supply off, one leg lifted | Capacitance (if the meter has it) | About 10 uF within its tolerance | Far off: wrong part. |

## 3. Breaker contacts and the probe path

| ID | Where | Meter | You should see | If you do not |
|---|---|---|---|---|
| TP16 | PD14 (main) and PD15 (probe) to GND | DC V | 0 V while open; 3.3 V while closed (firmware: high = closed). PD15 is high for 200 ms per probe (`probe_ms = 200`), too short for most meters: watch the relay LED or a scope | High while `status` shows open: wrong pin. |
| TP17 | Relay module input pins, same moments | DC V | Follows TP16. The module's own LED for that channel is lit when its contact is closed | Module LED lit when PD14 is 0 V: the module is active-low (see Open question 3). |
| TP18 | Across each main contact, supply off, both relays released, line side lifted (disconnected) | Resistance | Open circuit: the main contact is open, and the probe path is open too because the probe contact is released | Continuity: a contact welded or wired to NC instead of NO. About 100 ohm: the probe contact is closed or wired to NC. |
| TP19 | Same, line side lifted, probe contact held closed (bench test of the module only) | Resistance | 100 ohm (the probe resistor), within its tolerance | Open: probe resistor or contact not in the path. 0 ohm: probe resistor bypassed. |
| TP20 | Each probe resistor while probing into a dead short at the line side (bench test only) | Peak current, computed | 9.6 V / 100 ohm = 96 mA peak at amp 800; power 6.79^2 / 100 = 0.46 W RMS while it lasts (0.72 W at amp 1000) | A hot resistor without a probe running: the probe contact is stuck closed. |

## 4. Current sensing (INA240A2 on 50 mOhm)

| ID | Where | Meter | You should see | If you do not |
|---|---|---|---|---|
| TP21 | INA240 supply pin to GND | DC V | 3.3 V | No supply to the sense board. |
| TP22 | INA240 REF pins | DC V | Wired so the output sits at mid-supply. With the datasheet's mid-supply method (REF1 to 3.3 V, REF2 to GND) the output at 0 A is 3.3 / 2 = 1.65 V. See Open question 6 | Output at 0 V or 3.3 V with no current: REF pins wired for a unidirectional range. |
| TP23 | Each INA240 OUT (to PA3, PC0, PB1, PA6) with no current flowing | DC V | 1.65 V, which the ADC reads as 1.65 / 3.3 x 4096 = 2048 counts (the firmware's default offset) | A few tens of mV off: normal offset, remove it with `zero <ch>` (0 = Ia, 1 = Ib, 2 = Ic, 3 = I_plate). |
| TP24 | Across a shunt carrying current | AC mV | Shunt voltage = current x 0.05 ohm. For example 0.204 A peak through the plate shunt is 10.2 mV peak (7.2 mV RMS) | Zero with current flowing: shunt bypassed. Much larger: wrong shunt value. |
| TP25 | INA240 OUT with current flowing | AC V and DC V | DC stays at 1.65 V; the AC part is 2.5 V per A. The linear range is +/-0.66 A around 1.65 V; beyond it the output clips at the rails | Clipping with the loads on: the load current is beyond the sense range (see Open question 12). |
| TP26 | Phase currents with no loads on the line, main contact closed | Computed | The filter capacitors sit before the relays and shunts, so their current is not seen. Only the voltage dividers draw current through the shunts: with the example 110 kOhm + 10 kOhm divider (120 kOhm), 9.6 V / 120 kOhm = 0.08 mA peak, far under the `i_zero_ma = 30` mA threshold and under one ADC count (0.32 mA) | Tens of mA with nothing connected: something on the line side is loading it, or the zero is off (`zero <ch>`). |

## 5. Voltage sensing (1:12 dividers and MCP6002 buffers)

The same circuit sits at the station end (to PF3, PF5, PF10) and at the far
end (to GP26, GP27, GP28). See Open questions 1 and 7 for the parts WIRING.md
does not fix.

| ID | Where | Meter | You should see | If you do not |
|---|---|---|---|---|
| TP27 | MCP6002 supply pin to its ground | DC V | 3.3 V (station: Nucleo 3V3; far end: Pico 3V3(OUT)) | Buffer not powered: its output follows nothing. |
| TP28 | 1.65 V bias node | DC V | 3.3 V / 2 = 1.65 V if made with two equal resistors from 3.3 V | Far off: one resistor wrong or missing. |
| TP29 | Each buffer output (= ADC pin) with the line dead | DC V | 1.65 V: ADC count 2048, the firmware's default offset | Off by tens of mV: normal; remove with `zero <ch>` (4 = Va, 5 = Vb, 6 = Vc) at the station or `zero` at the far end, with the line dead. Rail (0 V or 3.3 V): divider open, or the reference wrong (Open question 1). |
| TP30 | Each buffer output with the line live | AC V and DC V | DC 1.65 V; AC 6.79 V / 12 = 0.566 V RMS at amp 800 (0.80 V peak: the pin swings 0.85 V to 2.45 V); 8.49 / 12 = 0.707 V RMS at amp 1000 (1.00 V peak: 0.65 V to 2.65 V) | DC level shifted by about 1 V: the divider is referenced to GND while the phase carries 12 V DC (Open question 1); the swing may then clip at 3.3 V. |
| TP31 | Far end, `status` on its console | Serial | `rms_mv` about 6788 on each phase at amp 800 (= 9.6 V / sqrt(2) in mV), `present` 7 (all three phases), since 6788 > 5091 mV and the line-to-line 11 757 mV > 8818 mV | `present` below 7 with the line live: a phase not reaching the far end, a divider fault, or `vnom` set wrong. `rms_mv` near 0 on all: ADC offset not zeroed or inputs not wired. |
| TP32 | Far end, during a probe (200 ms through 100 ohm per phase) | Computed | With nothing but the dividers on the far end, almost full voltage: presence passes. With a bulb on each phase, the bulb and the 100 ohm form a divider: 28.8 / (100 + 28.8) = 0.22 pu using the bulb's hot resistance 12^2 / 5 = 28.8 ohm (a cold filament is lower, so less still). That is under 0.6 pu, so presence fails (Open question 8) | Not a rig fault: it is a test-design question. |

## 6. Hardwired trip line (Pi 5 GPIO17 to Nucleo PF14)

| ID | Where | Meter | You should see | If you do not |
|---|---|---|---|---|
| TP33 | Pi 5 header pin 11 (GPIO17) to Pi GND (pin 9) | DC V / Hz | Healthy: toggles every 5 ms, a 100 Hz square wave; DC meter reads about 3.3 x 0.5 = 1.65 V average. Must open: toggles every 20 ms, 25 Hz, same average | 0 V or 3.3 V steady: `lockoutd --gpio 17` not running, or the Pi is down: that is what the station box should treat as "relay lost". |
| TP34 | Across the 1 kOhm resistor | DC V | While the LED is on: about 3.3 - 1.2 = 2.1 V (2.1 mA). Toggling: about half of that on a DC meter | 3.3 V across it: LED shorted or reversed (no drop). 0 V with GPIO17 high: LED open. |
| TP35 | Nucleo PF14 to Nucleo GND | DC V / Hz | Same rate as TP33 (inverted: the transistor pulls PF14 low while the LED is on). LED off: 3.3 V through the internal pull-up; LED on: near 0 V (PC817 saturation voltage, datasheet: 0.2 V or less) | Steady 3.3 V while GPIO17 toggles: opto output not connected, or emitter not on Nucleo GND. Steady low: transistor wired the wrong way round. |
| TP36 | Station `status`, field `hw` | Serial | 1 (healthy pattern) while the relay keeps the feeder closed; 2 (trip pattern); 3 (static: no edge for 40 ms); 0 before two matching edges or with `hw 0` | 3 with the Pi running: see TP35. Only edge spacing matters, not polarity. |
| TP37 | Isolation: Pi GND to Nucleo GND, everything powered | Resistance (power off) / DC V | No connection: the opto isolates them. (Through a shared laptop USB they may still meet; that is a ground loop, not a fault of the opto) | A direct short across the opto: wiring error. |

## 7. Break wire and span clamp

| ID | Where | Meter | You should see | If you do not |
|---|---|---|---|---|
| TP38 | Nucleo PF15 to GND, loop intact | DC V | Near 0 V: the loop ties the pulled-up pin to GND | 3.3 V: loop broken or enamel not scraped at the ends. |
| TP39 | Same, loop parted (after a release) | DC V | 3.3 V through the internal pull-up. The rising edge stamps the break time | Stays low: the loop did not part, or a second path to GND exists. |
| TP40 | The loop alone, disconnected | Resistance | A few ohms or less (estimate: thin wire, short loop) | Open: broken; replace the loop before arming. |
| TP41 | Station console after a drop | Serial | One line `{"timing":{"break_to_trip_rx_us":...,"trip_rx_to_open_us":...,"open_to_izero_us":...,"break_to_izero_us":...,"stnum":...,"reason":1}}`. `reason` 1 = GOOSE TRIP, 2 = hardwired line, 3 = relay lost in fire season | No line: the box never saw the break (TP39), never opened, or the current never fell under 30 mA on all phases. |

## 8. Ground plate

| ID | Where | Meter | You should see | If you do not |
|---|---|---|---|---|
| TP42 | Tray to neutral rail, supply off | Resistance | 47 ohm plus 0.05 ohm (plate shunt) | Open: plate not connected; 0 ohm: resistor bypassed. |
| TP43 | Tray to GND, supply off | Resistance | Not a direct connection: the tray goes to neutral through the resistor only | Continuity: the tray touches GND or the table frame somewhere; find it. |
| TP44 | Plate current with a phase lying on the tray | Computed | At most phase peak / 47 ohm, if the neutral is stiff: 9.6 / 47 = 0.204 A peak at amp 800 (0.255 A at amp 1000). The plate INA240 output swings 0.204 x 2.5 = 0.51 V either side of 1.65 V. A floating star-point neutral is soft (318 ohm per phase at 50 Hz), so expect less | No swing on PA6 with the wire on the plate: plate shunt or INA240 not in the return. |
| TP45 | 47 ohm resistor dissipation, wire resting on the plate | Computed | 6.79^2 / 47 = 0.98 W at amp 800; 8.49^2 / 47 = 1.53 W at amp 1000. SAFETY.md asks for twice that rating: at least 3.1 W, so a 5 W part | Resistor too hot to touch after a short test: lower rating than it should be. |
| TP46 | LED strip | Look | Lit while the plate carries current, dark otherwise | The driver circuit is not specified yet (Open question 11). |

## 9. Serial consoles

Station box: ST-LINK virtual COM port, 115200 8N1. Far-end node: UART0 (GP0
TX, GP1 RX) through the debug probe, 115200 8N1.

| ID | Command | You should see | If you do not |
|---|---|---|---|
| TP47 | Station reset | `{"boot":"midair-station","feeder":1,"link":"up","mac":"02:4d:..."}`. `"down"`: no Ethernet link within 5 s; `"init_failed"`: the MAC did not start | No line: wrong COM port, or baud rate not 115200. `down`: cable or switch. |
| TP48 | Station `status` before the relay is running | `"closed":0,"probing":0`, `"alarms":6` (4 = never heard from the relay + 2 = hardwired line static, after 40 ms), `"hw":3`, `"amp":800`, `sv_sent` rising by 4000 a second, `sv_fail` 0, `overruns` 0. Red and yellow LEDs on | `alarms` 4 and `hw` 0: `hw 0` was set. `sv_fail` rising: Ethernet not up. `overruns` rising: the main loop is too slow. |
| TP49 | Station `status` with the relay running and permitting close | `"closed":1`, `"alarms":0`, `"hw":1` (with the hardwired line wired), `goose_rx` rising. Green LED on, red off, yellow off | `closed` stays 0: the relay is not permitting this feeder (check its HMI), or the feeder number differs (`feeder <n>`). |
| TP50 | Far-end reset | `{"boot":"midair-farend","w5500":0,"mac":"02:4d:..."}`. `-1`: the W5500 did not answer (SPI, reset); `-2`: the raw socket did not open | `-1`: board fault or wrong image. |
| TP51 | Far-end `status` | `"feeder":1,"node":0,"phases":7,"vnom_mv":8485`, `sent` rising by 250 a second (every 4 ms), `link` 1 with a cable in | `link` 0: cable or switch. `send_fail` rising: W5500 buffer full. |

Settings typed on either console live in RAM only: they return to the
defaults above at every reset.

## 10. Process bus

Capture on the laptop with `build/host/capture <iface> <seconds>` (raw
sockets: run it with the privileges your system requires for them).

| ID | Frame | You should see | If you do not |
|---|---|---|---|
| TP52 | SV from the station box | Ethertype 0x88BA, APPID 0x4001 (0x4000 + feeder 1), destination 01:0c:cd:04:00:01, svID `MIDAIR_F1`, 4000 frames a second (TIM2: 200 MHz / 50 000 = 4 kHz), smpCnt counting 0 to 3999 | None: station link down (TP47). Fewer than 4000 a second: frames lost (check `sv_fail`, `overruns`). |
| TP53 | GOOSE BKR from the station box | APPID 0x0002, destination 01:0c:cd:01:00:02; repeats quickly after each change, then slows to the 1000 ms heartbeat | None: station box not running its main loop. |
| TP54 | GOOSE VPRES from the far-end node | APPID 0x1010 (0x1000 + 16 x feeder 1 + node 0), destination 01:0c:cd:01:00:11, every 4 ms (250 a second) and at once on a change | None: far-end link (TP51). |
| TP55 | GOOSE TRIP from the relay | APPID 0x0001, destination 01:0c:cd:01:00:01, trip and close-permit bit strings, one bit per feeder | None: the relay is not running or not on this switch. |

## 11. Board LEDs

| LED | Meaning (firmware) |
|---|---|
| Nucleo LD1 green | Main contact closed |
| Nucleo LD3 red | Main contact open |
| Nucleo LD2 yellow | Alarm: TRIP dataset lost, hardwired line static, or never heard from the relay |
| Relay module channel LEDs | Coil energised on that channel |
| Switch port LEDs | Link on each of the four cables |
