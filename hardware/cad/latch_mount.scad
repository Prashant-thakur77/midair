// MIDAIR rig: latch mount at pole P3 (one).
//
// Purpose: a saddle that sits over the P3 crossarm next to the span clamp's
// fork (span_clamp.scad) and carries the release actuator on a platform above
// the fork, so the latch pin drops vertically through the fork and the tongue.
// BOM.md allows either actuator:
//   latch = "solenoid": a 12 V pull solenoid stands on the platform, plunger
//                       down through the clearance hole into the fork. Set
//                       sol_hole_spacing and plunger_clear from your part.
//   latch = "sg90":     an SG90 servo sits in a window in an upright wall on
//                       the platform, shaft horizontal; a bent-wire pin hangs
//                       from the horn tip through the clearance hole into the
//                       fork, and a horn turn of about 60 degrees lifts it out.
// The saddle is held to the arm with a cable tie through the slot under it.
// The actuator dimensions below are placeholders for common parts: measure
// the one you bought and fit-check a draft print before the final one.
//
// Print settings: 0.2 mm layers, 40 % infill, 4 perimeters, PETG. Print as
// modelled, saddle walls on the bed: the roof of the arm channel is an 18 mm
// bridge, and the platform overhang needs supports from the build plate.
// In "sg90" mode print a draft first and check the window against the servo.
//
// Key dimensions (mm) are the parameters below. arm_w and arm_h must match
// crossarm.scad; fork_h and pin_from_socket follow span_clamp.scad defaults.

latch            = "solenoid";   // "solenoid" or "sg90"

fit              = 0.4;
arm_w            = 18;           // crossarm width  (crossarm.scad)
arm_h            = 14;           // crossarm height (crossarm.scad)
pitch            = 60;           // crossarm socket pitch (crossarm.scad)
wall             = 3;
saddle_len       = 24;
tie_drop         = 5;            // saddle walls below the arm, for the cable tie
fork_h           = 14.4;         // span_clamp.scad: tongue_t + fit + 2 x cheek_t
gap              = 3;            // clearance between the fork top and the platform
plat_t           = 4;
plat_size        = [46, 36];     // platform around the pin position
pin_clear        = 8;            // clearance hole over the fork pin
// The saddle sits pitch/2 from the dropped phase's socket. With the
// span_clamp.scad defaults the pin is 6 mm along the arm and 14 mm across it
// from the socket centre, so from the saddle centre:
pin_dx           = 6 - pitch / 2;
pin_dy           = 14;

// solenoid (placeholder footprint: measure yours)
sol_hole_spacing = 20;
sol_hole_d       = 3.3;          // M3 clearance
plunger_clear    = 7;

// SG90 (placeholder footprint: check yours)
sg_body          = [22.8, 12.2]; // body length x width through the window
sg_screw_spacing = 27.8;
sg_screw_d       = 2.0;          // pilot for the servo's self-tapping screws
sg_shaft_offset  = 5.5;          // shaft distance from the body centre along its length
horn_r           = 14;           // horn hole used for the pin, from the shaft
sg_wall_h        = 34;
sg_shaft_z       = 22;           // shaft height above the platform top

$fn = 48;

z_plat = arm_h + fork_h + gap;                  // platform underside (arm bottom = 0)
in_w   = arm_w + fit;
out_w  = in_w + 2 * wall;

module saddle() {
    difference() {
        translate([-saddle_len / 2, -out_w / 2, -tie_drop])
            cube([saddle_len, out_w, tie_drop + arm_h + fit + wall]);
        // channel for the arm, open at the bottom
        translate([-saddle_len / 2 - 0.1, -in_w / 2, -tie_drop - 0.1])
            cube([saddle_len + 0.2, in_w, tie_drop + arm_h + fit + 0.1]);
        // cable-tie slot through both walls, under the arm
        translate([-2, -out_w / 2 - 0.1, -tie_drop + 1])
            cube([4, out_w + 0.2, 2.5]);
    }
}

module post_and_platform() {
    top_of_saddle = arm_h + fit + wall;
    // post from the saddle up to the platform
    translate([-saddle_len / 2, -out_w / 2, top_of_saddle - 0.01])
        cube([saddle_len, out_w, z_plat + plat_t - top_of_saddle + 0.01]);
    // platform: the post top hulled with a plate around the pin
    hull() {
        translate([-saddle_len / 2, -out_w / 2, z_plat])
            cube([saddle_len, out_w, plat_t]);
        translate([pin_dx - plat_size[0] / 2, pin_dy - plat_size[1] / 2, z_plat])
            cube([plat_size[0], plat_size[1], plat_t]);
    }
}

module solenoid_cuts() {
    translate([pin_dx, pin_dy, z_plat - 0.1])
        cylinder(d = plunger_clear, h = plat_t + 0.2);
    for (s = [-1, 1])
        translate([pin_dx + s * sol_hole_spacing / 2, pin_dy, z_plat - 0.1])
            cylinder(d = sol_hole_d, h = plat_t + 0.2);
}

// upright wall beside the pin, servo window in it, shaft along y
module sg90_wall() {
    wy = pin_dy + pin_clear / 2 + 2;            // wall just past the pin, on the far side
    shaft_x = pin_dx - horn_r;                  // horn level: tip over the pin
    x0 = shaft_x - sg_screw_spacing / 2 - 6;
    wl = sg_screw_spacing + 12 + horn_r;
    // footing that ties the wall into the platform
    hull() {
        translate([x0, wy - 1, z_plat])
            cube([wl, wall + 1, plat_t]);
        translate([pin_dx - plat_size[0] / 2, wy - 1, z_plat])
            cube([plat_size[0], wall + 1, plat_t]);
    }
    difference() {
        translate([x0, wy, z_plat + plat_t - 0.01])
            cube([wl, wall, sg_wall_h]);
        translate([shaft_x + sg_shaft_offset - sg_body[0] / 2 - fit / 2, wy - 0.1,
                   z_plat + plat_t + sg_shaft_z - sg_body[1] / 2 - fit / 2])
            cube([sg_body[0] + fit, wall + 0.2, sg_body[1] + fit]);
        for (s = [-1, 1])
            translate([shaft_x + sg_shaft_offset + s * sg_screw_spacing / 2, wy - 0.1,
                       z_plat + plat_t + sg_shaft_z])
                rotate([-90, 0, 0])
                    cylinder(d = sg_screw_d, h = wall + 0.2);
    }
}

module latch_mount() {
    difference() {
        union() {
            saddle();
            post_and_platform();
        }
        if (latch == "solenoid")
            solenoid_cuts();
        else
            translate([pin_dx, pin_dy, z_plat - 0.1])
                cylinder(d = pin_clear, h = plat_t + 0.2);
    }
    if (latch == "sg90")
        sg90_wall();
}

latch_mount();
