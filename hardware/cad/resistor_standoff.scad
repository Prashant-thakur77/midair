// MIDAIR rig: standoff for a 5 W ceramic (cement) power resistor.
//
// Purpose: SAFETY.md asks for the probe resistors and the ground-plate
// resistor to be kept off the table surface because they get warm under
// fault tests. This cradle holds one rectangular 5 W resistor by its two ends
// only, raised clear_h above the base board, open underneath and at the sides
// for air, and screws to the base board. Use one for each 100 ohm probe
// resistor (3) and one for the 47 ohm ground-plate resistor (1).
//
// Print settings: 0.2 mm layers, 30 % infill, 3 perimeters. PETG or ASA, not
// PLA: PLA softens at a lower temperature than a resistor body can reach in a
// long fault test.
//
// Key dimensions (mm) are the parameters below. Measure the resistor body
// (rectangular cement resistors vary by maker) and set body[] to it.

body      = [22, 10, 9];   // resistor body length, width, height (placeholder: measure yours)
fit       = 0.6;
clear_h   = 12;            // air gap from the base board to the resistor body
saddle_w  = 5;             // length of body held by each end saddle
wall      = 3;
lip       = 2.5;           // how far the saddle walls rise up the body sides
base_t    = 3;
screw_d   = 3.4;           // M3 clearance into the base board

$fn = 40;

in_w  = body[1] + fit;
out_w = in_w + 2 * wall;
total = body[0] + 2 * wall + 16;    // room for a screw tab at each end

module saddle(x) {
    translate([x, -out_w / 2, 0])
        difference() {
            cube([saddle_w, out_w, base_t + clear_h + lip]);
            // cradle: the body sits on the step at clear_h + base_t
            translate([-0.1, (out_w - in_w) / 2, base_t + clear_h])
                cube([saddle_w + 0.2, in_w, lip + 0.1]);
        }
}

module standoff() {
    difference() {
        union() {
            // base rail with a screw tab at each end
            translate([-total / 2, -out_w / 2, 0])
                cube([total, out_w, base_t]);
            // end saddles under the two ends of the body
            saddle(-body[0] / 2 + 1);
            saddle(body[0] / 2 - saddle_w - 1);
            // end stops so the resistor cannot slide out lengthwise
            for (s = [-1, 1])
                translate([s > 0 ? body[0] / 2 + fit / 2 : -body[0] / 2 - fit / 2 - wall,
                           -out_w / 2, 0])
                    cube([wall, out_w, base_t + clear_h + lip]);
        }
        // slot in each end stop for the resistor lead
        for (s = [-1, 1])
            translate([s * (body[0] / 2 + fit / 2 + wall / 2) - wall, -1.5, base_t + clear_h - 1])
                cube([2 * wall, 3, lip + body[2]]);
        // screw holes in the tabs
        for (s = [-1, 1])
            translate([s * (total / 2 - 4), 0, -0.1])
                cylinder(d = screw_d, h = base_t + 0.2);
        // open the rail between the saddles for air
        translate([-body[0] / 2 + saddle_w + 2, -in_w / 2, -0.1])
            cube([body[0] - 2 * saddle_w - 4, in_w, base_t + 0.2]);
    }
}

standoff();
