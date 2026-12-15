// MIDAIR rig: crossarm (one per pole, 4 in all).
//
// Purpose: caps the top of a 1.2 m wooden dowel pole and carries four
// insulator sockets in a row: phases A, B, C and the neutral N. The dowel goes
// into a blind socket from below and is held with one M3 screw.
//
// Print settings: 0.2 mm layers, 30 % gyroid infill, 3 perimeters, PLA or
// PETG. Print upside down (the top face of the arm on the bed, socket opening
// up): no supports needed.
//
// Key dimensions (all in mm) are the parameters below. Measure your dowel
// and set dowel_d before printing; the default is a placeholder, not a
// documented size.

dowel_d       = 25;    // measured dowel diameter (placeholder: measure yours)
fit           = 0.4;   // clearance added to every bore
wall          = 4;     // wall around the dowel socket
socket_depth  = 35;    // how far the dowel goes in
arm_len       = 220;   // overall length of the arm
arm_w         = 18;    // arm width (the latch mount saddle uses the same value)
arm_h         = 14;    // arm height
pitch         = 60;    // spacing between insulator sockets
peg_d         = 8;     // insulator peg diameter (insulator.scad uses the same value)
peg_floor     = 2;     // material left under each blind peg socket
screw_d       = 2.8;   // M3 self-tapping pilot (use 3.3 for a through bolt)
labels        = true;  // engrave A B C N on the front face
label_size    = 6;
label_depth   = 0.6;

$fn = 64;

hub_d = dowel_d + fit + 2 * wall;
// socket positions along the arm: A, B, C, N
pos   = [-1.5 * pitch, -0.5 * pitch, 0.5 * pitch, 1.5 * pitch];
names = ["A", "B", "C", "N"];

module crossarm() {
    difference() {
        union() {
            translate([-arm_len / 2, -arm_w / 2, socket_depth])
                cube([arm_len, arm_w, arm_h]);
            cylinder(d = hub_d, h = socket_depth + arm_h);
        }
        // dowel socket, open at the bottom
        translate([0, 0, -0.01])
            cylinder(d = dowel_d + fit, h = socket_depth + 0.01);
        // blind insulator sockets, open at the top
        for (x = pos)
            translate([x, 0, socket_depth + peg_floor])
                cylinder(d = peg_d + fit, h = arm_h);
        // M3 screw into the dowel
        translate([0, 0, socket_depth / 2])
            rotate([0, 90, 0])
                cylinder(d = screw_d, h = hub_d);
        // labels on the front (-y) face
        if (labels)
            for (i = [0 : 3])
                translate([pos[i], -arm_w / 2 + label_depth, socket_depth + arm_h / 2 - label_size / 2])
                    rotate([90, 0, 0])
                        linear_extrude(height = label_depth + 0.1)
                            text(names[i], size = label_size, halign = "center");
    }
}

crossarm();
