# Photos of the built rig

This folder holds photos of the real, built rig. It is empty until the rig
exists: no renders, mock-ups or edited images go here. Until then the
workspace's bench view shows the rig as a simulation and says so.

## How to shoot

- Phone camera at its highest resolution, plain light background, even light
  from the LED panel (no flash glare on the boards).
- Every wiring close-up must show the pin labels or silkscreen legibly, so a
  reader can check it against `../WIRING.md`.
- Shoot with the bench supply off unless the shot is about a reading; never
  hold the camera in the span's fall path while the latch is armed
  (`../SAFETY.md`).
- Name files `NN-short-name.jpg` with the shot number below, for example
  `07-opto-trip-line.jpg`. Keep the originals; resize copies for the README
  only if needed.
- If a shot shows a multimeter or console reading, it is a record of that
  reading, not a result: results come from scripts into `evidence/`.

## Shot list

| # | Shot | What it must show |
|---|---|---|
| 01 | Whole rig, wide | All four poles, the line, the ground plate on its tile, the base board, the boards and the switch, with the bench supply in frame |
| 02 | Whole rig, from the camera position used for the drops | The breakable span, the plate and the latch, as the slow-motion clips will see them |
| 03 | Bench supply and fuse | The supply's current-limit setting on its display and the inline fuse holder on the output |
| 04 | DRV8313 breakout | VM and GND from the fuse, IN1-3, EN (tied), nSLEEP wires, with the breakout's labels readable |
| 05 | LC filters | All three inductors and film capacitors, the neutral rail they go to |
| 06 | Relay contacts | Main and probe contacts, the three 100 ohm probe resistors on their standoffs, and the relay inputs from PD14 and PD15 |
| 07 | Opto-coupled trip line | Pi 5 GPIO17 and GND, the 1 kOhm resistor, the PC817, and the wires to Nucleo PF14 and GND |
| 08 | Current sensing | The three phase shunts and INA240A2 boards, plus the plate-return shunt and its INA240A2 |
| 09 | Voltage sensing, station end | Dividers and MCP6002 buffers, the 1.65 V bias, the wires to PF3, PF5 and PF10 |
| 10 | Nucleo, top | Every wire on the Zio and morpho connectors, labels readable, plus the Ethernet and USB cables |
| 11 | Far-end node | W5500-EVB-Pico with GP26-28 wiring, its dividers and buffers, UART0 to the debug probe, Ethernet |
| 12 | Process-bus switch | The four cables to the Pi 5, the Nucleo, the far-end node and the laptop |
| 13 | Span clamp, armed | Fork, tongue, latch pin in place, and the enamelled break-wire loop threaded through both |
| 14 | Span clamp, released | The same view after a drop: the tongue out, the break-wire loop parted |
| 15 | Latch mount | The solenoid or servo on its mount over the P3 crossarm |
| 16 | Ground plate | Aluminium tray on the tile, the 47 ohm resistor on its standoff, the plate shunt, the LED strip |
| 17 | Ground plate lit | The LED strip lit with the span lying on the plate, taken during a planned drop |
| 18 | Branch loads | Bulbs, motor and bridge rectifier, the switched capacitor bank and the fused branch |
| 19 | Crew panel | Push buttons, the two key switches and the buzzer |
| 20 | Station console | The station box's `status` line and a timing record after a drop, on the laptop screen |
| 21 | Far-end console | The far-end node's `status` line showing all three phases present |
| 22 | Pi 5 | The Pi 5 with its heatsink, the microSD, the Ethernet cable and the GPIO header wiring |
| 23 | Printed parts | One of each printed part laid out next to a ruler |
| 24 | Meter checks | One photo per first-power-up check in `../ASSEMBLY.md` that you want on record, meter display and probe points both visible |
