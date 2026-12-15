// MIDAIR rig: pin insulator (one per conductor per pole).
//
// Purpose: plugs into a crossarm socket and carries one conductor. The
// conductor lies in the slot across the head and is tied down with a turn of
// thin wire or a cable tie in the neck groove. The sheds are only for looks;
// the rig is low voltage and needs no creepage distance.
//
// Print settings: 0.2 mm layers (0.12 mm for a smoother head), 20 % infill,
// 3 perimeters, PLA or PETG. Print upright, peg down, with a 5 mm brim (the
// peg is a small footprint): the shed undersides are 45 degree cones, so no
// supports are needed. Print several at once so each layer has time to cool.
//
// Key dimensions (mm) are the parameters below. peg_d must match crossarm.scad.

peg_d        = 8;      // peg diameter (the crossarm socket is peg_d + fit)
peg_len      = 10;     // peg length (crossarm socket depth is arm_h - peg_floor = 12)
peg_chamfer  = 0.8;    // lead-in on the peg tip
body_d       = 12;     // core diameter
shed_d       = 22;     // shed (skirt) diameter
n_sheds      = 3;
shed_gap     = 5;      // straight core between sheds
shed_lip     = 1.5;    // vertical rim on each shed
head_d       = 12;
head_h       = 9;
slot_w       = 2.6;    // conductor slot width: insulated 0.5 mm2 wire, measure yours
slot_depth   = 4;
neck_depth   = 1.2;    // tie groove around the head
neck_w       = 2;

$fn = 64;

shed_cone = (shed_d - body_d) / 2;          // 45 degree underside
stage_h   = shed_cone + shed_lip + shed_gap;
body_h    = n_sheds * stage_h;

module peg() {
    translate([0, 0, -peg_len]) {
        cylinder(d1 = peg_d - 2 * peg_chamfer, d2 = peg_d, h = peg_chamfer);
        translate([0, 0, peg_chamfer])
            cylinder(d = peg_d, h = peg_len - peg_chamfer + 0.01);
    }
}

module body() {
    for (i = [0 : n_sheds - 1])
        translate([0, 0, i * stage_h]) {
            cylinder(d = body_d, h = stage_h + 0.01);
            translate([0, 0, shed_gap]) {
                cylinder(d1 = body_d, d2 = shed_d, h = shed_cone);
                translate([0, 0, shed_cone])
                    cylinder(d = shed_d, h = shed_lip);
            }
        }
}

module head() {
    translate([0, 0, body_h])
        difference() {
            cylinder(d = head_d, h = head_h);
            // conductor slot across the top
            translate([-head_d, -slot_w / 2, head_h - slot_depth])
                cube([2 * head_d, slot_w, slot_depth + 0.1]);
            // tie groove
            translate([0, 0, head_h - slot_depth - neck_w - 1])
                difference() {
                    cylinder(d = head_d + 1, h = neck_w);
                    translate([0, 0, -0.1])
                        cylinder(d = head_d - 2 * neck_depth, h = neck_w + 0.2);
                }
        }
}

module insulator() {
    peg();
    body();
    head();
}

insulator();
