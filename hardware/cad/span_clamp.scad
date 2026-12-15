// MIDAIR rig: span clamp for the breakable span (a fork and a tongue).
//
// Purpose: holds the free end of the breakable span at pole P3 until the
// latch pulls its pin; then the tongue leaves the fork and the span swings
// down onto the ground plate.
//   - fork:   plugs into the crossarm socket of the phase being dropped, in
//             place of that phase's insulator at P3. The far-side conductor
//             (span P3-P4) ties to the tie hole at its back.
//   - tongue: the breakable span's conductor ties to the eye at its tail. It
//             slides into the fork's slot and is held by the latch pin
//             through pin_hole_d.
//   - break-wire holes: one in the fork, one in the tongue tail. The thin
//             enamelled wire loop (to Nucleo PF15) is threaded through both
//             and pulled taut across the joint, so it parts when the tongue
//             leaves. That opening is the ground-truth "break" time stamp.
// How the phase conductor is joined electrically across the clamp is not
// specified in WIRING.md: see "Open questions" in hardware/ASSEMBLY.md. The
// parts below are mechanical only.
//
// Print settings: 0.2 mm layers, 40 % infill, 4 perimeters, PETG preferred
// (it takes repeated drops better than PLA). Fork: print lying on its y = 0
// face, the one the peg is flush with (the slot then runs up from the bed and
// the peg rests on the bed: no supports). Tongue: print flat.
// Print spare tongues; they take the wear.
//
// Key dimensions (mm) are the parameters below. peg_d must match crossarm.scad;
// pin_hole_d must match the latch pin or plunger you use (measure it).

part         = "both";  // "fork", "tongue" or "both" (laid out side by side)

fit          = 0.4;
peg_d        = 8;
peg_len      = 10;
cheek_t      = 4;       // fork cheek thickness above and below the tongue
tongue_t     = 6;       // tongue thickness
fork_len     = 28;      // fork length along the span (x)
fork_w       = 20;      // fork width (y)
slot_depth   = 16;      // how far the tongue goes into the fork
peg_flat     = 0.4;     // flat on the peg's bed side
pin_hole_d   = 3.4;     // latch pin clearance (3 mm pin by default)
tie_hole_d   = 2.5;     // conductor tie holes
wire_hole_d  = 1.0;     // break-wire holes (thin enamelled wire)
tail_len     = 18;      // tongue length outside the fork

$fn = 48;

fork_h   = tongue_t + fit + 2 * cheek_t;
tongue_w = fork_w;
pin_x    = fork_len - slot_depth / 2;       // pin position in fork coordinates

module fork() {
    difference() {
        union() {
            cube([fork_len, fork_w, fork_h]);
            // peg into the crossarm socket, under the back half. It sits
            // against the y = 0 face, with a small flat, so the part prints
            // lying on that face with the peg resting on the bed.
            difference() {
                translate([(fork_len - slot_depth) / 2, peg_d / 2, -peg_len])
                    cylinder(d = peg_d, h = peg_len + 0.01);
                translate([0, -peg_d, -peg_len - 0.1])
                    cube([fork_len, peg_d + peg_flat, peg_len + 0.2]);
            }
        }
        // slot for the tongue, open at +x and through in y
        translate([fork_len - slot_depth, -0.1, cheek_t])
            cube([slot_depth + 0.1, fork_w + 0.2, tongue_t + fit]);
        // latch pin, vertical through both cheeks
        translate([pin_x, fork_w / 2, -0.1])
            cylinder(d = pin_hole_d, h = fork_h + 0.2);
        // tie hole for the far-side conductor, across the back
        translate([(fork_len - slot_depth) / 2, -0.1, fork_h - cheek_t / 2 - 1])
            rotate([-90, 0, 0])
                cylinder(d = tie_hole_d, h = fork_w + 0.2);
        // break-wire hole, vertical, near the slot mouth at one side
        translate([fork_len - slot_depth - 2, 2.5, -0.1])
            cylinder(d = wire_hole_d, h = fork_h + 0.2);
    }
}

module tongue() {
    tl = slot_depth + tail_len;
    difference() {
        hull() {
            cube([slot_depth, tongue_w, tongue_t]);
            translate([tl - tongue_w / 4, tongue_w / 2, 0])
                cylinder(d = tongue_w / 2, h = tongue_t);
        }
        // latch pin hole: lines up with the fork's when fully inserted
        translate([slot_depth / 2, tongue_w / 2, -0.1])
            cylinder(d = pin_hole_d, h = tongue_t + 0.2);
        // eye for the breakable span's conductor
        translate([tl - tongue_w / 4, tongue_w / 2, -0.1])
            cylinder(d = tie_hole_d, h = tongue_t + 0.2);
        // break-wire hole just outside the fork mouth, same side as the fork's
        translate([slot_depth + 3, 2.5, -0.1])
            cylinder(d = wire_hole_d, h = tongue_t + 0.2);
    }
}

if (part == "fork")
    fork();
else if (part == "tongue")
    tongue();
else {
    fork();
    translate([0, fork_w + 10, 0]) tongue();
}
