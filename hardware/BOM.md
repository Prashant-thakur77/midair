# Bill of materials

A table-top model of a three-phase feeder. Low voltage only: the line is made
from a 24 V DC supply and peaks at about 12 V. See `SAFETY.md`.

| Item | Qty | Role in MIDAIR | Connects to |
|---|---|---|---|
| Raspberry Pi 5 (4 or 8 GB), official 27 W PSU, 32 GB A2 microSD, heatsink/fan | 1 | QNX 8.0 target: samplerd, feederd, lockoutd, edged, linecheck, recorder, crewd, labeller | process-bus switch (eth0); GPIO17 to the hardwired-line opto |
| Raspberry Pi debug probe or USB-UART | 1 | serial console when the network is down | Pi UART |
| STM32 NUCLEO-H743ZI2 | 1 | station box: sine source, merging unit (SV), breaker IED (GOOSE), independent timing | `firmware/station/`, pins in `WIRING.md` |
| W5500-EVB-Pico | 1 | far-end node: voltage presence (GOOSE VPRES) | `firmware/farend/` |
| 5-port gigabit unmanaged switch, 4 short Cat6 cables | 1 | process bus | all boards |
| DRV8313 breakout (or L6234) | 1 | three-phase SPWM driver from 24 V DC | Nucleo TIM1 CH1-3, enable, nSLEEP |
| 1 mH inductor (2 A or more) + 10 uF film capacitor | 3 | LC filter per phase (cut-off about 1.6 kHz): 50 Hz sine on the line | DRV8313 outputs |
| 24 V DC bench supply with current limit (or 24 V 3 A adapter + 3 A fuse) | 1 | the only energy source | DRV8313 VM |
| INA240A2 + 50 mOhm shunt (or ACS712-5A) | 4 | current sensing: three phases + ground-plate return | Nucleo ADC1 |
| Resistor divider (1:12) + MCP6002 buffer biased at 1.65 V | 3 + 3 | voltage sensing at the station end and at the far end | Nucleo ADC3; Pico ADC0-2 |
| 5 V two-channel opto-isolated relay module (or two SSRs) | 1 | the visible breaker contact and the probe contact | Nucleo PD14, PD15 |
| 100 ohm resistor (5 W) per phase | 3 | probe energise path for the pre-close line check | probe relay |
| Opto-coupler (e.g. PC817) + 1 kOhm | 1 | hardwired trip line, Pi to Nucleo | Pi GPIO17, Nucleo PF14 |
| 12 V solenoid latch or SG90 servo | 1 | releases the breakable span repeatably | bench supply / manual |
| Thin enamelled wire loop through the span clamp | 1 | ground-truth "break happened" time stamp | Nucleo PF15 |
| Aluminium tray on a tile, 47 ohm to neutral, red LED strip + driver triggered by plate current | 1 | visible "live wire on the ground", safe and repeatable | plate shunt |
| 4 wooden dowels (1.2 m) on weighted bases, 3D-printed crossarms and insulators | 4 | poles | - |
| 0.5 mm2 tinned copper, a colour per phase, plus a neutral | - | conductors | - |
| 12 V 5 W bulbs (3 per branch), small 12 V DC motor behind a bridge rectifier, 220 uF switched capacitor bank, polyfuse / fast fuse branch | - | events that must not trip | line |
| Push buttons, 2 key switches (two-person release), buzzer | - | crew panel | HMI / crewd |
| Phone with 240 fps slow motion, tripod, LED panel | - | filming the drops | - |

## Printed parts

OpenSCAD sources in `cad/`; print settings and parameters are in each file's
header and in `cad/README.md`.

| Part | File | Qty to fit | Qty to print | Material |
|---|---|---|---|---|
| Crossarm (sockets A, B, C, N) | `cad/crossarm.scad` | 4 | 4 | PLA or PETG |
| Pin insulator | `cad/insulator.scad` | 15 | 18 | PLA or PETG |
| Span clamp fork (at P3, in the dropped phase's socket) | `cad/span_clamp.scad`, `part="fork"` | 1 | 2 | PETG |
| Span clamp tongue (free end of the breakable span) | `cad/span_clamp.scad`, `part="tongue"` | 1 | 4 | PETG |
| Latch mount (solenoid or SG90) | `cad/latch_mount.scad` | 1 | 1 | PETG |
| Standoff for a 5 W resistor (3 x 100 ohm probe, 1 x 47 ohm plate) | `cad/resistor_standoff.scad` | 4 | 4 | PETG or ASA |
