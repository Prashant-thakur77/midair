# Building the table-top rig

This guide builds the MIDAIR demonstration rig step by step: a model
three-phase feeder on four poles, a span that really parts and falls onto a
ground plate, the station box that drives and measures it, the far-end node,
the process bus and the hardwired trip line from the Pi 5 relay.

**Low voltage only.** The only energy source for the line is a fused,
current-limited 24 V DC bench supply; the line peaks at about 12 V. No part
of the rig, the boards or the sensing circuits connects to mains, and a mains
transformer is never used as the source. Read `SAFETY.md` before you start.

Read these first, in this order: `SAFETY.md`, `BOM.md`, `WIRING.md`,
`../firmware/README.md`. Every pin and part below is taken from those files
and the firmware sources (`../firmware/station/board.h`,
`../firmware/station/main.c`, `../firmware/farend/main.c`). Where they leave
something open or disagree, this guide does not guess: the step points to a
numbered entry in [Open questions](#open-questions) at the end. Read that list
before buying parts; questions 1, 2 and 3 change what you wire.

What to expect at each probe point, with the arithmetic, is in
`TEST_POINTS.md` (TP numbers below refer to it). The block diagram is
`img/rig-block.svg`. Printed parts are in `cad/`.

Nothing in this guide has been run on a built rig yet. Values with arithmetic
are computed from component values; values marked "estimate" are rough
guides; values marked "datasheet" are the part maker's typical figures.

## Effort (estimates)

All times are estimates for one person who has done similar builds; first
builds take longer.

| Step | Hands-on time (estimate) |
|---|---|
| 0. Print the parts | 1 h of setup; roughly 15 to 25 h of unattended printer time (estimate, printer-dependent) |
| 1. Base board, poles, crossarms and the line | 2 to 3 h |
| 2. LC filters | 1 to 1.5 h |
| 3. DRV8313 | 1 h |
| 4. Main and probe contacts | 2 to 3 h |
| 5. Shunts and INA240A2 | 2 h |
| 6. Dividers and MCP6002 buffers | 2 to 3 h |
| 7. Opto-coupled trip line | 0.5 to 1 h |
| 8. Breakable span, latch, break wire | 2 to 4 h |
| 9. Ground plate and return shunt | 1 to 2 h |
| 10. Far-end node | 1 to 1.5 h |
| 11. Process bus | 0.5 h |
| 12. Firmware | 1 to 2 h the first time (the toolchain download is most of it) |
| 13. First full power-up | 2 to 3 h |
| **Total** | **about 18 to 28 h hands-on, plus printing** (estimate) |

Skill level (estimate): intermediate hobby electronics. You should be able to
solder through-hole parts on perfboard or terminal strips, read a board
pinout, use a multimeter on DC volts, AC volts, resistance, continuity and
diode test, copy a file to a board that shows up as a USB drive, and type
commands into a serial terminal. No mains work is involved at any point.

## Tools

- Temperature-controlled soldering iron, solder, flux, desoldering braid
- Wire strippers, flush cutters, small pliers, crimp tool for ring terminals
  and ferrules (and for header crimps if you make your own jumper leads)
- Digital multimeter with DC V, AC V (50 Hz true RMS preferred), resistance,
  continuity, diode test; a capacitance range and a Hz range help
- The 24 V DC bench supply from the BOM, with its current limit, and an inline
  fuse holder with 3 A fuses (or fuses at the supply's limit, if lower)
- Oscilloscope (optional, useful for the PWM and the 5 ms / 20 ms trip-line
  pattern; not required: every check below has a multimeter or console form)
- 3D printer and the filament named in `cad/README.md`
- Drill and bits for the base board and the pole bases, screwdrivers, M3
  screws and nuts, cable ties, heat-shrink and a heat gun, labels or a label
  printer, a spirit level or square
- Perfboard or screw-terminal strips for the filters, contacts and sensing
- A laptop with a serial terminal (115200 8N1), the repository built
  (`build/host/capture`), and two free USB ports (ST-LINK and the debug probe)
- Safety glasses for soldering and for the drops

## Conventions used below

- **Phases**: A = DRV8313 OUT1 = IN1 = PE9; B = OUT2 = IN2 = PE11; C = OUT3 =
  IN3 = PE13. This follows the firmware: TIM1 CH1 drives the reference phase,
  CH2 lags it by a third of a cycle and CH3 leads it by a third
  (`TIM1_UP_IRQHandler`). Keep one wire colour per phase all the way to P4,
  plus a separate colour for the neutral (BOM: 0.5 mm2 tinned copper).
- **GND** is the station box ground: Nucleo GND, DRV8313 GND and the bench
  supply negative (see Open question 5). The Pi 5 ground is separate and
  stays separate (the opto in step 7 isolates it).
- **Nucleo pins** are given by port and pin (PF14) because that is what the
  firmware uses. The Zio connector label from `WIRING.md` follows in
  brackets. Some of those labels do not match the NUCLEO-H743ZI2 header map:
  see Open question 2 before you wire PF12, PF13, PF14, PF15 and PF3.
- Label every wire at both ends as you fit it.

## Low-voltage safety checkpoint

Run this list before the **first power-up of every step** that applies power,
and again whenever you have changed wiring. Steps below say "LV checkpoint"
and add their own items.

1. The only power sources on the bench are the 24 V DC bench supply, USB from
   the laptop, the Pi 5's own 27 W supply and the switch's own adapter. Nothing
   on the rig is wired to mains; no mains transformer is anywhere in the rig.
2. Bench supply output **off**. Voltage set to 24 V. Current limit set to the
   value the step gives (start low; raise it only when the step's checks
   pass).
3. The inline fuse is fitted on the supply's positive output, rated 3 A or the
   supply's limit, whichever is lower (`SAFETY.md`).
4. With the supply disconnected, measure resistance from DRV8313 VM to GND: it
   must not be a dead short. It may start low and rise as the meter charges
   the board's capacitors; that is normal.
5. Power resistors (probe and plate) sit on their standoffs, off the table
   surface. The ground plate sits on its tile.
6. If the latch is armed, nobody's hands and no camera are in the span's fall
   path. If you do not need the span armed for the step, leave it lowered.
7. Nothing on the table is earthed through a person: do not hold a conductor
   and a grounded object at once while probing.
8. Keep one hand near the supply's output switch for the first few seconds and
   watch its current display: if it sits at the current limit, switch off and
   find out why before going on.

---

## Step 0: Print the parts

1. Measure the dowel diameter and the 5 W resistor body, and set `dowel_d` in
   `cad/crossarm.scad` and `body` in `cad/resistor_standoff.scad`.
2. Render and look at each part (`cad/README.md`, "Rendering"), then print the
   quantities in `cad/README.md`: 4 crossarms, 18 insulators, 2 forks,
   4 tongues, 1 latch mount (a draft first), 4 resistor standoffs.
3. Leave the latch mount until you have the solenoid or servo in hand (step 8);
   its footprint parameters are placeholders.

**Check before moving on:** an insulator peg pushes into a crossarm socket by
hand and stays put; a tongue slides into a fork and its pin hole lines up with
the fork's (look through it). If not, adjust `fit` and reprint one pair first.

## Step 1: Base board, poles, crossarms and the line

1. **Base board.** Choose a rigid board for the electronics (not in the BOM:
   Open question 14). Mark out zones left to right in the order of the power
   path: supply input and fuse; DRV8313; LC filters; relay contacts and probe
   resistors; shunts and INA240 boards; voltage dividers and buffers; the
   Nucleo; and, kept apart at one edge, the opto-coupler for the trip line
   with its Pi side towards the Pi.
2. **Poles.** Fix each 1.2 m dowel upright on its weighted base (Open question
   14). Check each with a level or square.
3. **Crossarms.** Push a crossarm onto each dowel, label face all on the same
   side, and fix it with the M3 screw. Socket order on the labelled face:
   A, B, C, N.
4. **Layout.** Stand the poles in a line P1, P2, P3, P4, with P1 next to the
   base board (station end) and P4 at the far end. The breakable span is
   P2-P3: when its free end is released at P3 it swings about P2, so it lands
   within one span length of P2. Leave room on the table for the ground-plate
   tile there (step 9). Span lengths are not documented (Open question 14).
5. **Insulators.** Push an insulator into every socket except the socket at P3
   for the phase you will drop (Open question 10): the span clamp fork goes
   there in step 8.
6. **String the line.** Run four conductors, A, B, C and N, from P1 to P4,
   laid in the insulator slots and tied down in the neck groove. Leave a tail
   at P1 to reach the base board and at P4 to reach the branch end (loads and
   far-end node). For the phase you will drop, for now join span P2-P3 to
   span P3-P4 at P3 with a temporary joint; step 8 replaces it.

**Check before moving on (multimeter, nothing powered):**

- Continuity end to end, P1 tail to P4 tail, on each of A, B, C and N: well
  under 1 ohm. Arithmetic: 0.5 mm2 copper is 0.0172 ohm mm2/m / 0.5 mm2 =
  0.034 ohm per metre, so even 10 m of conductor is 0.34 ohm.
- No continuity between any two of A, B, C, N (six pairs): open circuit.
- Each pole stands without help and does not tip when you gently pull one
  crossarm end sideways.

## Step 2: Per-phase LC filter

Parts: 3 x 1 mH inductors (2 A or more), 3 x 10 uF film capacitors.

1. Mount the three inductors and three capacitors in the filter zone on
   perfboard or terminal strips, one inductor and one capacitor per phase.
2. Per phase: the inductor's input is the terminal that will take the
   DRV8313 output (step 3); its output is the **filter node** of that phase.
3. Per phase: the 10 uF capacitor goes from the filter node to the **neutral
   rail**, a bus shared by the three capacitors. The line's neutral conductor
   N (step 1) and the plate resistor (step 9) will also land on it.
4. Do not connect the neutral rail to GND until Open question 1 is settled:
   where the neutral rail sits decides how the voltage sensing in step 6 is
   referenced. The line's N conductor and the plate return land on it as the
   steps below say.
5. Label each filter node A, B or C.

The cut-off is 1 / (2 x pi x sqrt(1 mH x 10 uF)) = 1 / (2 x pi x 1.0e-4 s) =
1591.5 Hz, about 1.6 kHz, as `WIRING.md` says: the 50 Hz sine passes and the
20 kHz PWM does not.

**Check before moving on (multimeter, nothing powered):**

- Resistance through each inductor: low, a fraction of an ohm to about an ohm
  depending on the part (TP14).
- Resistance from each filter node to the neutral rail: starts low and climbs
  towards open circuit as the meter charges the capacitor. A steady low
  reading means a shorted capacitor or a wiring short.
- If your meter has a capacitance range: about 10 uF per capacitor (TP15).
- No continuity between the filter nodes of different phases.

## Step 3: DRV8313 wiring

Pin names below are the DRV8313's own; breakouts label them in different ways.

1. **Power.** Bench supply positive -> inline fuse holder (3 A, or the supply's
   limit if lower) -> DRV8313 VM. Supply negative -> DRV8313 GND. Use wire
   rated for at least the fuse current.
2. **Outputs.** OUT1 -> phase A inductor input; OUT2 -> phase B; OUT3 ->
   phase C.
3. **Logic, from the Nucleo** (do not plug these into the Nucleo until step 12
   has flashed it):
   - PE9 (Zio D6) -> IN1
   - PE11 (Zio D5) -> IN2
   - PE13 (Zio D3) -> IN3
   - PF13 (WIRING.md: Zio D7; see Open question 2) -> EN1, EN2 and EN3, tied
     together at the breakout
   - PF12 (WIRING.md: Zio D8; see Open question 2) -> nSLEEP
   - Nucleo GND -> DRV8313 GND (Open question 5)
4. **nRESET and nFAULT.** `WIRING.md` does not say how these are wired and the
   firmware does not read nFAULT. The driver does not run with nRESET low.
   Leave the breakout's own pull-ups in place and see Open question 4.
   `SAFETY.md`: keep the DRV8313's own over-current protection enabled.
5. Leave the logic wires unconnected at the Nucleo end for this step's power
   test. The DRV8313 logic inputs have internal pull-downs (datasheet), so the
   driver stays asleep with its outputs off.

**LV checkpoint**, plus: current limit about 0.2 A for this test (estimate:
the driver asleep draws far less; the low limit catches a short quickly).

**Check before moving on (multimeter, supply on):**

- TP1: 24 V at the supply terminals. TP2: 24 V from VM to GND after the fuse.
- TP4: about 3.3 V on V3P3, if your breakout brings it out (datasheet).
- The supply's current display shows next to nothing. If it sits at the
  0.2 A limit, switch off: there is a short on VM or an output.
- Switch the supply off again before the next step.

## Step 4: Main and probe relay contacts with 100 ohm probe resistors

`WIRING.md`: "Main relay contacts in series with each phase after the filter;
the probe relay bridges the main contacts through a 100 ohm resistor per
phase." Relay channel 1 is the main contact, driven by PD14 (Zio D10); channel
2 is the probe contact, driven by PD15 (Zio D9). The firmware drives both
**high = closed**. Read Open question 3 first: a two-channel module has one
contact per channel, and this circuit needs three of each.

1. Mount the relay contacts in the breaker zone. Use the normally-open (NO)
   contacts so a de-energised relay leaves the line open: the firmware's
   power-up state is both contacts open and the source off.
2. Per phase, **main path**: filter node -> main contact (COM to NO) -> the
   **line-side node** of that phase.
3. Per phase, **probe path**: filter node -> probe contact (COM to NO) -> 100
   ohm 5 W resistor -> the same line-side node. Each resistor sits on a
   printed standoff (`cad/resistor_standoff.scad`).
4. The neutral is not switched: `WIRING.md` puts contacts on the phases only.
5. **Relay inputs**: PD14 -> channel 1 input; PD15 -> channel 2 input; module
   GND -> Nucleo GND. Module VCC needs 5 V; where it comes from is not
   documented (Open question 3). Leave the inputs unconnected at the Nucleo
   end until step 12.

Probe resistor rating: 6.79^2 / 100 = 0.46 W RMS into a dead short at
amp 800, 8.49^2 / 100 = 0.72 W at amp 1000 (TP20), well inside 5 W even if a
probe sticks.

**LV checkpoint** for the module's 5 V only: the 24 V supply stays off in
this step.

**Check before moving on (multimeter):**

- 24 V supply off, module unpowered, line-side nodes lifted: open circuit
  across each main contact and each probe path (TP18).
- Power the module's VCC and GND from 5 V and drive one input at a time by
  hand to the level your module needs to energise (3.3 V from the Nucleo's
  3V3 pin for an active-high module; see Open question 3). Channel 1
  energised: under 1 ohm across each main contact. Channel 2 energised: 100
  ohm (within the resistor's tolerance) from each filter node to its
  line-side node through the probe path (TP19).
- Both released again: open circuit on all six paths.

## Step 5: Shunts and INA240A2 current sensing

Four INA240A2 boards on 50 mOhm shunts: three phases, plus the ground-plate
return (fitted in step 9).

1. Per phase: line-side node (step 4) -> 50 mOhm shunt -> the line conductor
   for that phase (the P1 tail from step 1). The shunts come after the relays,
   so the probe current is measured too.
2. INA240A2 per phase: IN+ and IN- straight to the two shunt pads (short
   twisted pair). Wire all four boards the same way round; the sign
   convention is not documented (Open question 17).
3. INA240 VS -> Nucleo 3V3; GND -> Nucleo GND. Fit a 0.1 uF bypass capacitor
   from VS to GND at the chip (datasheet recommendation) if the board has
   none.
4. REF1 and REF2: the firmware assumes the output sits at 1.65 V with no
   current (offset 2048 counts). With VS = 3.3 V, the datasheet's mid-supply
   connection is REF1 to VS and REF2 to GND. `WIRING.md` does not say: see
   Open question 6.
5. Outputs: Ia -> PA3 (A0), Ib -> PC0 (A1), Ic -> PB1 (A3).

Shunt rating: at the 3 A fuse rating, 3^2 x 0.05 = 0.45 W; `SAFETY.md` asks
for twice the expected dissipation, so use shunts of 1 W or more.

The sense range is +/-1.65 V / (0.05 ohm x 50 V/V) = +/-0.66 A per phase
before the output clips.

**LV checkpoint**: only USB power from the laptop to the Nucleo in this
step; the 24 V supply stays off.

**Check before moving on (multimeter, Nucleo on USB, 24 V off):**

- TP21: 3.3 V on each INA240 VS.
- TP23: each OUT at about 1.65 V with no current flowing. A reading at 0 V or
  3.3 V means REF is wired for a one-direction range (step 5.4).
- Resistance across each shunt: well under 1 ohm (most meters cannot resolve
  50 mOhm; you are only checking it is not open).

## Step 6: Voltage dividers and MCP6002 buffers

Six channels in all: Va, Vb, Vc at the station end (to the Nucleo) and Va,
Vb, Vc at the end of the branch (to the far-end node, step 10). Each is a 1:12
divider into an MCP6002 voltage follower, biased so that a dead line reads
1.65 V. Read Open questions 1 and 7 first: `WIRING.md` does not fix the
resistor values, where the divider's low end connects, or how the 1.65 V bias
is made.

1. **Divider.** One choice that gives exactly 1:12 is 110 kOhm over 10 kOhm,
   1 %: 10 / (110 + 10) = 1/12. The 110 kOhm end goes to the phase.
2. **Reference.** The low end of the divider goes to the reference that Open
   question 1 settles. What the firmware needs at the ADC pin, from its
   calibration constants: a dead line reads 1.65 V (2048 counts), and a live
   line swings by the phase-to-neutral voltage / 12 around it.
3. **Bias.** 1.65 V from two equal resistors from 3.3 V to GND (3.3 / 2 =
   1.65 V), stiff enough or buffered for the six channels (Open question 7).
4. **Buffer.** Divider node -> MCP6002 non-inverting input; output tied to its
   inverting input; output -> ADC pin. Power the MCP6002 from 3.3 V so its
   output can never leave the ADC's 0 to 3.3 V range.
5. **Station end**: tap A, B and C at the P1 end of the line, after the
   shunts. Outputs: Va -> PF3, Vb -> PF5, Vc -> PF10 (WIRING.md: "morpho /
   A5"; PF10 is A5; see Open question 2 for PF3 and PF5). MCP6002 supply from
   Nucleo 3V3 and GND.
6. **Far end**: build the second set now on its own small board; it is
   connected in step 10.

With this divider, the ADC sees 9.6 V / 12 = 0.80 V peak at the default
amp 800 (the pin swings 0.85 V to 2.45 V) and 12 V / 12 = 1.00 V peak at
amp 1000 (0.65 V to 2.65 V). One ADC count is 3.3 V / 4096 x 12 = 9.67 mV of
line voltage, which is the firmware's default gain (63373 / 65536 x 10 mV).

**LV checkpoint**: USB power only; the 24 V supply stays off.

**Check before moving on (multimeter):**

- Supply off: each divider measures 120 kOhm end to end and 10 kOhm across its
  bottom resistor (with the example values).
- Nucleo on USB, line dead: TP27 3.3 V on the MCP6002 supply; TP28 1.65 V on
  the bias; TP29 about 1.65 V on PF3, PF5 and PF10.
- Do not take the first live reading here: that is step 13, at low amplitude,
  after Open question 1 is settled. A buffer output that sits near 3.3 V or
  0 V on a live line means the reference is wrong (TP30).

## Step 7: Opto-coupled hardwired trip line

`WIRING.md`: Pi 5 GPIO17 -> 1 kOhm -> opto LED anode; LED cathode -> Pi GND.
Opto transistor collector -> Nucleo PF14 (internal pull-up); emitter ->
Nucleo GND. PC817 pins (DIP-4): 1 anode, 2 cathode, 3 emitter, 4 collector.

1. Pi side: Pi 5 header pin 11 (GPIO17) -> 1 kOhm -> PC817 pin 1. PC817 pin 2
   -> Pi 5 header pin 9 (GND).
2. Station side: PC817 pin 4 -> Nucleo PF14 (WIRING.md: Zio D4; see Open
   question 2). PC817 pin 3 -> Nucleo GND.
3. Keep the two sides apart on the board and never join Pi GND to Nucleo GND:
   the opto is what keeps a dead or rebooting Pi from disturbing the station
   box.
4. `lockoutd --gpio 17` drives the line: an edge every 5 ms while the feeder
   may stay closed, every 20 ms while it must be open; no edges for 40 ms means
   the Pi is down or the wire is cut. Only the spacing of edges matters, not
   polarity.

LED current: (3.3 V - 1.2 V) / 1 kOhm = 2.1 mA with the PC817's typical
1.2 V forward voltage (datasheet). PF14's internal pull-up (about 40 kOhm,
STM32H7 datasheet range 30 to 50 kOhm) needs only 3.3 V / 40 kOhm = 83 uA to
be pulled low, so the opto has plenty of margin.

**Check before moving on (multimeter, Pi and Nucleo off):**

- Diode test across PC817 pins 1 (red probe) and 2: a forward drop of roughly
  1 to 1.2 V; reversed: open.
- Through the 1 kOhm: Pi GPIO17 wire end to PC817 pin 1 reads 1 kOhm.
- TP37: no continuity between Pi GND (header pin 9) and Nucleo GND.

The live check (TP33 to TP36) is part of step 13.

## Step 8: Breakable span with latch and break-wire loop

1. **Which phase.** Pick the phase the span will drop and write it down; it
   is not fixed in `WIRING.md` (Open question 10).
2. **Fork.** Push the span clamp fork (`cad/span_clamp.scad`, `part="fork"`)
   into the P3 crossarm socket of that phase, slot facing P2.
3. **Conductors.** Remove the temporary joint from step 1. Tie the far-side
   conductor (span P3-P4 of that phase) through the fork's back tie hole. Tie
   the free end of span P2-P3 through the tongue's eye. At P2 the span stays
   tied on its insulator: that is the hinge it swings about.
4. **Electrical joint across the clamp.** The phase must be continuous through
   the clamp while it is latched and must part when the tongue leaves. How is
   not documented: make it as decided in Open question 10. It must not rely on
   the break-wire loop.
5. **Latch mount.** Fit the actuator to the printed latch mount
   (`cad/latch_mount.scad`, solenoid or SG90). Seat the saddle on the P3
   crossarm half a socket pitch (30 mm with the defaults) from the fork's
   socket and fix it with a cable tie through the slot under the arm. Align
   the pin or plunger with the fork's pin hole.
6. **Actuation.** BOM: a 12 V solenoid latch or an SG90 servo, released from
   the bench supply or by hand. How it is powered and triggered is not
   documented (Open question 9). Until that is settled, release by hand
   (pull the pin).
7. **Break-wire loop.** Thin enamelled wire from Nucleo PF15 (WIRING.md: Zio
   D2; see Open question 2) up the pole to the fork's 1 mm hole, across the
   joint to the tongue's 1 mm hole, and back down to Nucleo GND. Pull it taut
   across the joint so it parts when the tongue leaves. Scrape the enamel off
   only at the two ends that land on the Nucleo pins.

**Safety:** while the pin is in and the span hangs from the clamp, the latch
is armed: keep hands and the camera out of the fall path (`SAFETY.md`). No
power is applied in this step.

**Check before moving on (multimeter, nothing powered):**

- TP40: the break-wire loop alone, PF15 lead to GND lead: a few ohms or less.
- Armed: the dropped phase is continuous from P1 to P4 (under 1 ohm), through
  the clamp's joint.
- Release by hand once, with the span over a soft pad: the tongue leaves the
  fork, the span swings down, the loop reads open (no continuity) and the
  dropped phase reads open from P1 to P4. Re-arm with a new loop.

## Step 9: Ground-plate tray and its return shunt

`BOM.md`: aluminium tray on a tile, 47 ohm to neutral, red LED strip and
driver triggered by plate current. `WIRING.md`: one 50 mOhm shunt in the
ground-plate return.

1. Put the ceramic tile on the table where the span landed in step 8, and the
   aluminium tray on the tile.
2. Bond a lead to the tray: an M3 screw, ring terminal and nut through the
   tray's rim.
3. Tray lead -> 47 ohm resistor on a printed standoff -> 50 mOhm plate shunt
   -> neutral rail. Rating: 6.79^2 / 47 = 0.98 W at amp 800, 8.49^2 / 47 =
   1.53 W at amp 1000 with a stiff neutral; `SAFETY.md` asks for twice that,
   at least 3.1 W, so a 5 W resistor (TP45). The BOM gives no rating (Open
   question 11).
4. Fourth INA240A2 across the plate shunt, wired as in step 5, output to
   I_plate -> PA6 (Zio D12).
5. LED strip and its driver: not specified (Open question 11). Leave it off
   until it is.

**Check before moving on (multimeter, nothing powered):**

- TP42: tray to neutral rail, 47 ohm (the 0.05 ohm shunt is too small to see).
- TP43: tray to GND, no direct connection.
- With the Nucleo on USB: the plate INA240 OUT at about 1.65 V (TP23).

## Step 10: Far-end node

W5500-EVB-Pico at the end of the branch (P4).

1. Mount the far-end board and its divider/buffer board (from step 6) near
   P4.
2. Tap A, B and C at the branch end. Outputs: Va -> GP26 (ADC0, Pico pin 31),
   Vb -> GP27 (ADC1, pin 32), Vc -> GP28 (ADC2, pin 34). Buffer supply from
   3V3(OUT) (pin 36) and GND; use AGND (pin 33) for the buffer and divider
   reference ground if Open question 1 puts it at GND.
3. Do not use GP16 to GP20: they are the on-board W5500's SPI (GP16 MISO,
   GP17 CS, GP18 SCK, GP19 MOSI, GP20 RST).
4. Serial: UART0, GP0 TX (pin 1) -> debug probe RX; GP1 RX (pin 2) <- debug
   probe TX; GND (pin 3) -> probe GND. 115200 8N1. See Open question 15 if you
   have one debug probe for both the Pi and the Pico.
5. Power from its USB connector.

**LV checkpoint**: USB power only.

**Check before moving on (multimeter, Pico on USB, line dead):**

- 3.3 V on 3V3(OUT) (pin 36).
- About 1.65 V on GP26, GP27 and GP28 (TP29).

## Step 11: Process-bus switch and cabling

1. Power the 5-port gigabit unmanaged switch from its own adapter.
2. Four short Cat6 cables: Pi 5 eth0, the Nucleo's RJ45, the W5500-EVB-Pico's
   RJ45, and the laptop.
3. No IP configuration: SV and GOOSE are plain Ethernet frames on one segment.

**Check before moving on:** the switch's link LED lights for each connected
port as each board powers up. The console checks of the links (station boot
line `"link":"up"`, far-end `status` `"link":1`) come in step 12, once the
boards have firmware.

## Step 12: Flashing firmware

Commands from `../firmware/README.md`. Do this with the 24 V supply **off**:
the firmware boots with both contacts open and the source off, but do not rely
on an unflashed board's pin states with the line powered.

1. Build both images:

       scripts/fetch-fw-deps.sh   # pinned, checksummed toolchain, CMSIS, HAL, Pico SDK into .deps/
       scripts/build-fw.sh        # -> build-fw/station/station.bin, build-fw/farend/farend.uf2

2. **Station box**: plug the Nucleo's ST-LINK USB into the laptop and copy
   `build-fw/station/station.bin` to the `NOD_H743ZI2` drive it presents.
3. **Far-end node**: hold BOOTSEL while plugging in its USB, then copy
   `build-fw/farend/farend.uf2` to the `RPI-RP2` drive.
4. Open a serial terminal at 115200 8N1 on the ST-LINK's virtual COM port
   (station) and on the debug probe (far end).
5. Now connect the logic wires left open in steps 3 and 4 at the Nucleo end:
   PE9, PE11, PE13, PF13, PF12, PD14, PD15, and their GND.

**Check before moving on (serial console and multimeter, 24 V still off):**

- Station boot line (TP47): `{"boot":"midair-station","feeder":1,"link":"up",...}`.
- Station `status` (TP48): `"closed":0`, `"probing":0`, `"alarms":6` (never
  heard from the relay + hardwired line static), `"hw":3`, `"amp":800`, and
  `sv_sent` rising by about 4000 each second while `sv_fail` stays 0.
- TP5: PE9, PE11 and PE13 each read about 1.65 V on DC volts (the PWM runs
  from boot; its average is 3.3 V x 0.5).
- TP6 and TP16: PF12, PF13, PD14 and PD15 read 0 V (source off, contacts
  open). Red and yellow LEDs on, green off.
- Far-end boot line (TP50): `"w5500":0`. Far-end `status` (TP51): `"link":1`,
  `sent` rising by about 250 each second.
- With the line dead, remove the offsets: station `zero 0` to `zero 6` (one
  command per channel: 0 Ia, 1 Ib, 2 Ic, 3 I_plate, 4 Va, 5 Vb, 6 Vc), far end
  `zero`. Settings are not kept across a reset: repeat after each power-up.

## Step 13: First full power-up

Settle Open questions 1, 3, 4 and 5 before this step; question 1 decides
whether the voltage readings below are valid. Disconnect the branch loads for
the first power-up (Open questions 8 and 12).

The station box only runs the source while its main or probe contact is
closed, and it only closes on a live TRIP dataset from the relay with this
feeder's close-permit bit set. So the line cannot be energised without the
relay running (Open question 16).

**LV checkpoint**, plus: current limit about 0.5 A for the first run
(estimate: with no loads, the filter capacitors draw 6.79 V / 318.3 ohm =
21 mA RMS per phase at amp 800, and the inductor ripple circulates mostly
through the capacitors; 0.5 A leaves margin and still trips quickly on a
fault). The span hangs latched; nobody reaches into its fall path.

Power-up order:

1. **Switch** on.
2. **Laptop**: serial consoles open for the station box and the far-end node;
   start a capture on the laptop's switch port
   (`build/host/capture <iface> <seconds>`).
3. **Far-end node** on USB: boot line, then `status` (TP50, TP51).
4. **Station box** on USB: boot line, then `status` (TP47, TP48). Type
   `amp 300` so the first energisation is gentle: the phase peak becomes
   24 V x 0.5 x 0.3 = 3.6 V (2.55 V RMS, line to line 2.55 x 1.732 = 4.41 V
   RMS).
5. **Relay**: boot the Pi 5 with the MIDAIR QNX image on the switch (or run
   the relay in QEMU on the laptop, see the README's "On QNX 8.0", with its
   network bridged to the laptop's switch port; then there is no hardwired line, so type `hw 0` on the station
   box). Check:
   - capture shows GOOSE TRIP frames, APPID 0x0001 (TP55);
   - station `status`: `goose_rx` rising, the "never heard" alarm gone;
   - with the Pi 5 and its trip line wired, `"hw":1` and PF14 toggling
     (TP33 to TP36); `"alarms":0`.
6. **Bench supply** output on. TP2: 24 V at VM. The supply current reads next
   to nothing: the driver is still asleep (TP6, PF12 and PF13 at 0 V).
7. **Close through the relay.** The relay sets the close permit only for a
   feeder in its CLOSED_OK state; on a relay with no lock file yet, the feeder
   starts locked, so the close goes through the relay's own release and
   pre-close line check (the station closes the probe contact for 200 ms,
   with the source on, and the far-end node must report all three phases
   present). Follow the relay's close procedure from its HMI.
   - During the probe: the probe relay clicks once and the source runs for
     200 ms.
   - Then the station `status` shows `"closed":1`; green LED on, red off.
8. **Measure at amp 300** (TP9 to TP13): about 12 V DC from each filter node
   to GND; 4.41 V RMS between any two phases; 0 V DC between phases; 50 Hz.
9. **Raise to amp 800** (`amp 800`) and repeat: 11.76 V RMS line to line,
   6.79 V RMS phase to neutral (TP10, TP11). Far-end `status`: `rms_mv` about
   6788 on each phase and `"present":7` (TP31).
10. **Sense check** (TP23 to TP30): INA240 outputs at 1.65 V DC with the loads
    off; buffer outputs at 1.65 V DC with 0.566 V RMS of 50 Hz on them.
11. **Opening test without a drop.** Type `fire 1` on the station box, then
    unplug the relay's Ethernet cable at the switch. Within the TRIP
    dataset's time-allowed-to-live the box opens (`"closed":0`, red LED on).
    Plug the cable back in; `fire 0` and the relay's close procedure bring it
    back. With the Pi 5's
    trip line wired, switching the Pi off (in fire season) also opens the box
    once the line has been static for 40 ms.
12. **Raise the current limit** in steps, only after all the above pass, and
    never above the fuse rating. Add the branch loads one at a time, once
    Open questions 8 and 12 are settled.

First drop, only after step 13 passes: span latched with a fresh break-wire
loop, camera on its tripod outside the fall path, the relay closed and the
station box at the amplitude you want; release the latch; the station box
prints one `timing` line (TP41), the plate INA240 shows the plate current
(TP44) and the relay trips.

Power-down order: bench supply output off first (the line goes dead), then
the boards and the Pi.

---

## Open questions

Things `WIRING.md`, `BOM.md` and the firmware leave open or disagree on. Each
one says which step it affects. None of them has been decided here.

1. **What the neutral rail is referenced to** (steps 2, 6, 9, 10, 13).
   `WIRING.md` puts the filter capacitors "to the neutral rail" and the plate
   resistor "to neutral", but does not say where the neutral rail sits
   relative to GND. The DRV8313 outputs swing between 0 and 24 V, so every
   filtered phase carries a 12 V DC level (24 V x average duty 0.5) plus the
   sine.
   - If the neutral rail is left floating as the star point of the three
     capacitors, it settles near 12 V above GND and phase-to-neutral is pure
     AC, peaking at 12 V at amp 1000 (matching "peaks at about 12 V"); but it
     is soft: each capacitor is 1 / (2 x pi x 50 Hz x 10 uF) = 318.3 ohm at
     50 Hz, so a 47 ohm plate fault or a bulb from one phase to neutral will
     pull it a long way.
   - If the neutral rail is tied to GND, every phase-to-neutral load sees 12 V
     DC plus the sine, and a 1:12 divider referenced to GND would sit near
     12 / 12 = 1.0 V plus the bias, not at 1.65 V.
   - The voltage sensing ("1:12 dividers into MCP6002 buffers biased at
     1.65 V") and the firmware's calibration (zero at 2048 counts with the
     inputs at 0 V) assume the ADC sees phase-to-neutral voltage centred on
     1.65 V. With a neutral 12 V above GND, a divider referenced to GND
     cannot do that without a differential stage or AC coupling, neither of
     which is in the BOM. The far-end node's GND reference relative to the
     rig is also not stated.
2. **Zio connector labels for PF12 to PF15 and PF3** (steps 3, 6, 7, 8).
   `WIRING.md` gives PF15 = D2, PF14 = D4, PF13 = D7, PF12 = D8 and PF3 =
   "morpho", which follows the NUCLEO-144 Zio map. The firmware uses PF12,
   PF13, PF14, PF15 and PF3 by port and pin, so confirm each against the board's
   own user manual (UM2407) or the silkscreen before wiring, and wire by pin
   name if a label disagrees. `WIRING.md` and `board.h` both ask for this check;
   it has not been done on a board.
3. **Relay contacts: count, input polarity and supply** (step 4). `BOM.md`
   lists one "5 V two-channel opto-isolated relay module (or two SSRs)";
   `WIRING.md` needs main contacts in series with each of three phases and a
   probe contact per phase, which is three contacts per function, six in all.
   A two-channel module has two. Also: the firmware drives PD14 and PD15 high
   = closed from 3.3 V outputs, while many opto relay modules switch on with
   the input pulled low and expect 5 V logic; and the source of the module's
   5 V VCC is not documented. If SSRs are used, they must conduct both ways
   (the phase current is AC).
4. **DRV8313 nFAULT and nRESET** (step 3). `SAFETY.md` says "do not bypass its
   nFAULT handling", but no pin is assigned to nFAULT in `WIRING.md` and the
   firmware does not read it. nRESET is not mentioned; the driver needs it
   high to run.
5. **Common ground** (steps 3, 5, 6). `WIRING.md` does not state that Nucleo
   GND, DRV8313 GND, the INA240 grounds and the bench supply's negative are
   joined, though the logic signals (IN1-3, EN, nSLEEP) and the sensor outputs
   need it. Where the single ground point is (and how it relates to the
   neutral, question 1) is not documented.
6. **INA240A2 reference pins, the ACS712 alternative, and the sense range**
   (steps 5, 9). The firmware's defaults assume an output centred at 1.65 V
   (offset 2048) and 2.5 V per A; `WIRING.md` does not say how REF1 and REF2
   are wired. The BOM's alternative, the ACS712-5A, runs from 5 V with its
   output centred at 2.5 V and 185 mV per A (datasheet), so it needs a
   different calibration and its output can exceed the 3.3 V ADC range. The
   INA240 path's linear range is +/-0.66 A (+/-1.65 V / 2.5 V per A), which
   the BOM's loads can exceed (question 12).
7. **Divider values, channel count and the bias source** (steps 6, 10). The BOM
   row says "Resistor divider (1:12) + MCP6002 buffer biased at 1.65 V,
   3 + 3", without resistor values. Three channels at each end make six
   dividers and six op-amp channels (three dual MCP6002 packages); it is not
   clear whether "3 + 3" means that, or three dividers plus three buffers in
   all. How the 1.65 V bias is generated and whether it is buffered is not
   documented.
8. **The pre-close probe with branch loads connected** (step 13). The probe
   energises the line through 100 ohm per phase for 200 ms, and the far-end
   node must report all phases present (0.6 pu or more). With one 12 V 5 W
   bulb per phase at the branch end, its hot resistance is 12^2 / 5 = 28.8
   ohm, so the far end sees 28.8 / (100 + 28.8) = 0.22 pu, and a cold
   filament is lower still. The line check would then fail whenever the
   bulbs are connected. Whether loads are switched off for the probe, or the
   probe resistor or threshold differ on the rig, is not documented.
9. **Latch power and trigger** (step 8). The BOM allows a 12 V solenoid latch
   or an SG90 servo, released from "bench supply / manual". The rig's only
   supply is 24 V, so a 12 V solenoid needs its own regulated 12 V or a
   24 V part; an SG90 needs about 5 V and a 50 Hz pulse train. No firmware
   pin drives either, and no trigger (button, timer, laptop) is documented.
10. **The breakable span's electrical joint, and which phase drops** (steps 1,
    8). How the dropped phase is joined across the span clamp so that it is
    continuous while latched and parts on release is not documented (the span
    is light, so a friction connector such as a banana plug may not pull
    apart under its own weight). Which phase is dropped is not documented.
11. **Ground-plate LED strip and driver; plate resistor rating** (step 9). The
    BOM lists "red LED strip + driver triggered by plate current" with no
    circuit, supply voltage or trigger threshold. The 47 ohm resistor has no
    power rating in the BOM; the arithmetic in step 9 suggests 5 W.
12. **Branch loads** (step 13). The BOM lists 12 V 5 W bulbs (three per
    branch), a 12 V DC motor behind a bridge rectifier, a 220 uF switched
    capacitor bank and a polyfuse or fast-fuse branch, but `WIRING.md` does
    not say where or how they connect (phase to neutral or line to line,
    which phases). Two points to settle first:
    - A 220 uF part is usually an electrolytic, which is polarised. Connected
      across a pure AC voltage (phase to neutral with a star-point neutral, or
      line to line) it is reverse-biased every half cycle and can fail.
      Do not connect a polarised capacitor to the line until this is
      decided; a non-polarised (bipolar) capacitor avoids the problem.
    - Current: one bulb at 9.6 V peak (amp 800) on its hot resistance of
      28.8 ohm draws 9.6 / 28.8 = 0.33 A peak; three on one phase would draw
      about 1.0 A peak, beyond the +/-0.66 A INA240 range (question 6).
13. **Crew panel** (not in this guide). The BOM lists push buttons, two key
    switches and a buzzer for the crew panel ("HMI / crewd"); no pins or
    wiring are documented.
14. **Mechanical sizes not in the BOM** (steps 0, 1). The base board for the
    electronics, the weighted pole bases, the dowel diameter, the pole spacing
    and the span lengths are not specified. The CAD files use a 25 mm dowel as
    a placeholder parameter.
15. **One debug probe, two consoles** (step 10). The BOM has one "Raspberry Pi
    debug probe or USB-UART" for the Pi's serial console; `WIRING.md` also
    uses a debug probe for the far-end node's UART0. Watching both at once
    needs a second USB-UART.
16. **Energising the line without the relay** (step 13). The station firmware
    enables the source only while a contact is closed or probing, and closes
    only on the relay's TRIP dataset with the close-permit bit set; the host
    `inject trip` tool sends the permit bits as 0. There is no serial command
    to run the source on its own for a bench check of the driver and filters,
    so the first live check of steps 2 and 3 needs the relay running.
17. **Current sign convention** (step 5). Which way round the shunts and
    INA240 inputs go (positive = towards the line, or towards the source) is
    not documented. All four must at least agree; the relay's detection may
    depend on it.
18. **Hardwired line polarity, wording only** (step 7). `WIRING.md` says
    polarity does not matter, only edge spacing; `st_logic.h` documents the
    line level as "1 = LED on", while `main.c` passes the raw PF14 level,
    which is 1 when the LED is off (the transistor pulls PF14 low). The
    decoder only uses edge spacing, so behaviour is unaffected; the comment
    and the wiring disagree on what "1" means.
