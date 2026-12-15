# Printed parts

OpenSCAD sources for the parts of the table-top rig that are 3D printed. Every
file opens with a header that says what the part is for, how to print it and
which parameters set its key dimensions. Values marked "placeholder" in a
file are not documented sizes: measure the part you bought (dowel, resistor,
solenoid, servo, wire) and set the parameter before printing.

Low voltage only: the line these parts carry is driven from a fused,
current-limited 24 V DC supply and peaks at about 12 V (see `../SAFETY.md`).
The insulators are for looks and conductor support, not for isolation.

## Parts

| File | Part | Qty to fit | Qty to print | Material | Layer / infill | Orientation |
|---|---|---|---|---|---|---|
| `crossarm.scad` | Crossarm cap for a dowel pole, sockets A, B, C, N | 4 (one per pole, P1 to P4) | 4 | PLA or PETG | 0.2 mm / 30 % gyroid, 3 perimeters | upside down, arm on the bed |
| `insulator.scad` | Pin insulator, peg into a crossarm socket | 15 (4 poles x 4 sockets, less the one socket at P3 the fork takes) | 18 (3 spare) | PLA or PETG | 0.2 mm / 20 %, 3 perimeters | upright, peg down, 5 mm brim |
| `span_clamp.scad` (`part="fork"`) | Fork of the span clamp at P3, takes the dropped phase's socket | 1 | 2 (1 spare) | PETG | 0.2 mm / 40 %, 4 perimeters | on its y = 0 face (the face the peg is flush with) |
| `span_clamp.scad` (`part="tongue"`) | Tongue on the free end of the breakable span | 1 | 4 (3 spare: they take the wear of repeated drops) | PETG | 0.2 mm / 40 %, 4 perimeters | flat |
| `latch_mount.scad` | Saddle on the P3 crossarm carrying the solenoid or SG90 over the fork | 1 | 1 (print a draft first to fit-check the actuator) | PETG | 0.2 mm / 40 %, 4 perimeters | as modelled, supports from the build plate under the platform |
| `resistor_standoff.scad` | Cradle that keeps a 5 W resistor off the base board | 4 (3 probe resistors of 100 ohm, 1 ground-plate resistor of 47 ohm) | 4 | PETG or ASA (not PLA) | 0.2 mm / 30 %, 3 perimeters | flat |

Not printed (bought or made from stock, see `../BOM.md`): the 1.2 m wooden
dowels and their weighted bases, the aluminium ground-plate tray and its
ceramic tile, and the base board for the electronics.

## Parameters that must agree between files

| Parameter | Files | Default |
|---|---|---|
| `peg_d` (insulator peg and crossarm socket) | crossarm, insulator, span_clamp | 8 mm |
| `arm_w`, `arm_h` (crossarm section) | crossarm, latch_mount | 18 mm, 14 mm |
| `pitch` (socket spacing) | crossarm, latch_mount | 60 mm |
| `fork_h` (= `tongue_t + fit + 2 x cheek_t`) | span_clamp, latch_mount | 6 + 0.4 + 2 x 4 = 14.4 mm |
| pin position from the socket (6 mm along the arm, 14 mm across it) | span_clamp, latch_mount (`pin_dx`, `pin_dy`) | from the span_clamp defaults: peg at fork (x 6, y 4), pin at fork (x 20, y 10), so 20 - 6 = 14 and 10 - 4 = 6 |
| `pin_hole_d` / `plunger_clear` | span_clamp, latch_mount | 3.4 mm (for a 3 mm pin) / 7 mm |

If you change one, change the other files to match.

## Rendering

`openscad` was not installed on the machine these sources were written on,
so no STL or PNG previews are checked in, and the sources have not been
rendered yet: render each one and look at it before printing. With OpenSCAD
installed:

    cd hardware/cad
    openscad -o crossarm.stl crossarm.scad
    openscad -o insulator.stl insulator.scad
    openscad -o span_clamp_fork.stl   -D 'part="fork"'   span_clamp.scad
    openscad -o span_clamp_tongue.stl -D 'part="tongue"' span_clamp.scad
    openscad -o latch_mount_solenoid.stl -D 'latch="solenoid"' latch_mount.scad
    openscad -o latch_mount_sg90.stl     -D 'latch="sg90"'     latch_mount.scad
    openscad -o resistor_standoff.stl resistor_standoff.scad

    # previews
    for f in *.scad; do openscad -o "${f%.scad}.png" --imgsize=1200,900 --viewall --autocenter "$f"; done

Override any parameter the same way, for example
`-D dowel_d=22 -D 'labels=false'`.

## Notes

- The crossarm sockets are, from left to right on the labelled face, A, B, C
  and N. Keep the same phase in the same socket on every pole so the colours
  run straight.
- How the phase conductor is joined electrically across the span clamp, and
  how the latch is actuated and powered, are not specified yet: see "Open
  questions" in `../ASSEMBLY.md`. The span clamp and latch mount are
  mechanical parts only.
- The break-wire holes in the fork and the tongue are 1.0 mm for thin
  enamelled wire. Scrape the enamel off only at the two ends that go to the
  station box.
