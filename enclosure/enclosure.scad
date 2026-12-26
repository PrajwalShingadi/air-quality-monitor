// =====================================================================
//  Air quality monitor - parametric 3D-printable enclosure (OpenSCAD)
//  Print in PETG or ASA (ASA is best in full sun; not PLA, it softens). Units: mm.
//  1. Measure your parts and fix the numbers in "PARTS" below; check the fit with part = "inside".
//  2. Pick one part, press F6 (render), then File > Export > STL.
//  No part needs supports: every overhang is 45 degrees or less (orientations in the build guide).
//  Axes: X = width (left-right), Y = height (up), Z = depth (back wall at Z = 0, lid at front).
// =====================================================================

part = "assembly";   // views: "assembly", "exploded", "inside", "installed"
                     // printable parts: "body", "lid", "plate", "hood", "shield_plate", "shield_cap", "arm"

/* ---------- PARTS (measure yours) ---------- */
batt_holder = [64, 80, 22];      // 3 x 18650 holder, cells standing upright (W, H, D)
esp_board   = [70, 62, 30];      // ESP32 on its screw-terminal board, with wires
ws_d        = [45, 40, 11];      // Waveshare Solar Power Manager (D)
ina219      = [26, 22, 10];      // INA219 board with its screw terminal
i2c_hub     = [70, 50,  2];      // 50 x 70 perfboard: I2C sockets, DS3231 and MAX17048 plug onto it
max17048    = [25, 18,  5];
ds3231      = [38, 22, 14];
wago        = [18.8, 30, 8.4];   // WAGO 221-415 lever connector (two: 5 V and GND)
io_board    = [30, 22, 12];      // lid board: LED resistors, BC547 buzzer driver (on the lid)
oled        = [27, 27,  4];      // 0.96" OLED board
pms5003     = [50, 38, 21];      // datasheet size
ze07        = [25.4, 22.4, 18.3];
sgp41       = [40, 20,  8];      // Grove SGP41
sht40       = [14, 10,  3];

/* ---------- Main box ---------- */
wall     = 4;
in_w     = 177;  in_h = 160;  in_d = 60;      // inside space
lid_t    = 5;
r_out    = 6;                                  // corner radius
groove_w = 2.6;  groove_d = 1.5;               // gasket groove in the lid: 2 mm silicone cord, squeezed 25 %
flange_w = 14;   flange_t = 6;                 // side mounting flanges (body = 213 mm wide: fits a 220 mm bed)
gland_d  = 12.5;                               // PG7 gland / M12 vent hole
insert_d = 4.2;  insert_h = 7;                 // M3 heat-set insert
screw_d  = 3.4;
out_w = in_w + 2 * wall;                       // 185
out_h = in_h + 2 * wall;                       // 168
out_d = in_d + wall;                           // 64

/* ---------- Sensor hood (under the right part of the box) ---------- */
hood_w = 100;  hood_h = 80;  hood_d = out_d;  hood_t = 3;
hood_x = out_w - 6 - hood_w;                   // left edge of hood

/* ---------- Radiation shield ---------- */
sh_od = 100;  sh_plates = 6;  sh_pitch = 14;      // 45-degree louvres, 77 mm open centre
sh_rod_r = 40;                                 // M3 rods on this radius
arm_len = 45;

$fn = 48;

// ---------------------------------------------------------------------
module rrect(w, h, r) { translate([r, r]) offset(r) square([w - 2 * r, h - 2 * r]); }
module rbox(w, h, d, r) { linear_extrude(d) rrect(w, h, r); }

// bottom-face holes, x positions: G1 solar cable, G2 breather vent, G3 shield cable, G4 sensor hood (inside the hood)
glands_x = [22, 44, 66, hood_x + hood_w / 2];
hood_screws = [[hood_x + 8, 12], [hood_x + hood_w - 8, 12],
               [hood_x + 8, out_d - 12], [hood_x + hood_w - 8, out_d - 12]];
// shield-arm screw positions as [x, depth]: two inserts in the box top, two holes in the shield cap boss
arm_box_holes    = [[21, 32], [37, 32]];
sh_cx = -flange_w - arm_len - sh_od / 2;                            // shield centre, x
sh_depth_c = sh_od / 2 + 6;                                         // shield centre, depth from the back face
arm_shield_holes = [[sh_cx + sh_od / 2 - 2, sh_depth_c], [sh_cx + sh_od / 2 + 6, sh_depth_c]];
corner_xy = [[wall + 4, wall + 4], [out_w - wall - 4, wall + 4],
             [wall + 4, out_h - wall - 4], [out_w - wall - 4, out_h - wall - 4]];
plate_holes = [[81, 30], [170, 88], [50, 152], [170, 138]];   // in gaps between the parts

module body() {
  difference() {
    union() {
      difference() {
        rbox(out_w, out_h, out_d, r_out);
        translate([wall, wall, wall]) rbox(in_w, in_h, out_d, r_out - 2);
      }
      // lid-screw pillars in the four corners (full depth)
      for (c = corner_xy) translate([c[0] - 6, c[1] - 6, 0]) cube([12, 12, out_d]);
      // bosses for the mounting plate on the back wall
      for (p = plate_holes) translate([p[0], p[1], 0]) cylinder(d = 10, h = wall + 6);
      // side mounting flanges on the back face
      for (fx = [-flange_w, out_w]) translate([fx, 0, 0]) cube([flange_w, out_h, flange_t]);
      // boss under the top wall (top left) for the two shield-arm inserts
      translate([16, out_h - wall - 10, 24]) cube([26, 10.01, 16]);
    }
    // heat-set inserts: lid screws, plate bosses, hood screws (from below)
    for (c = corner_xy) translate([c[0], c[1], out_d - insert_h]) cylinder(d = insert_d, h = insert_h + 1);
    for (p = plate_holes) translate([p[0], p[1], wall + 6 - insert_h]) cylinder(d = insert_d, h = insert_h + 1);
    for (s = hood_screws) translate([s[0], -1, s[1]]) rotate([-90, 0, 0]) cylinder(d = insert_d, h = insert_h + 1);
    for (a = arm_box_holes) translate([a[0], out_h - insert_h, a[1]]) rotate([-90, 0, 0]) cylinder(d = insert_d, h = insert_h + 1);
    // cable glands and breather vent in the bottom face (water drips away from them)
    for (gx = glands_x) translate([gx, -1, out_d / 2]) rotate([-90, 0, 0]) cylinder(d = gland_d, h = wall + 2);
    // flange slots for hose clamps (pole) or screws (wall)
    for (fx = [-flange_w / 2, out_w + flange_w / 2], fy = [out_h * 0.25, out_h * 0.75])
      translate([fx, fy, -1]) hull() for (dy = [-10, 10]) translate([0, dy, 0]) cylinder(d = 6, h = flange_t + 2);
  }
}

module lid() {
  difference() {
    rbox(out_w, out_h, lid_t, r_out);
    // gasket groove on the inside face, over the centre of the box rim (the flat 4 mm rim squeezes the cord)
    translate([0, 0, -1]) linear_extrude(groove_d + 1) difference() {
      translate([wall / 2 - groove_w / 2, wall / 2 - groove_w / 2])
        rrect(out_w - wall + groove_w, out_h - wall + groove_w, r_out - 1);
      translate([wall / 2 + groove_w / 2, wall / 2 + groove_w / 2])
        rrect(out_w - wall - groove_w, out_h - wall - groove_w, r_out - 3);
    }
    // countersunk M3 screws
    for (c = corner_xy) translate([c[0], c[1], -2]) {
      cylinder(d = screw_d, h = lid_t + 4);
      translate([0, 0, lid_t + 2 - 1.8]) cylinder(d1 = screw_d, d2 = 6.6, h = 1.81);
    }
    // OLED window (22 x 11 viewing area) with a 1 mm recess inside for an acrylic pane
    translate([133 - 13, 118, -2]) cube([26, 15, lid_t + 4]);
    translate([133 - 16, 114, -2]) cube([32, 23, 3]);
    // RGB LED (5 mm) under the window
    translate([133, 96, -2]) cylinder(d = 5.3, h = lid_t + 4);
    // buzzer pocket: wall thinned to 1.2 mm so the sound carries
    translate([133, 60, -2]) cylinder(d = 14, h = 2 + lid_t - 1.2);
    // QR sticker recess (70 x 90 sticker) on the outside
    translate([14, 38, lid_t - 0.4]) cube([72, 92, 1]);
  }
}

module plate() {                                   // pegboard: M3 holes on a 10 mm grid
  pw = in_w - 2; ph = in_h - 2; pt = 2.5;
  translate([wall + 1, wall + 1, wall + 6]) difference() {
    rbox(pw, ph, pt, 3);
    for (x = [10 : 10 : pw - 5], y = [10 : 10 : ph - 5]) translate([x, y, -1]) cylinder(d = 3.3, h = pt + 2, $fn = 16);
    for (c = [[0, 0], [pw - 14, 0], [0, ph - 14], [pw - 14, ph - 14]]) translate([c[0] - 1, c[1] - 1, -1]) cube([15, 15, pt + 2]);
    for (p = plate_holes) translate([p[0] - wall - 1, p[1] - wall - 1, -1]) cylinder(d = screw_d, h = pt + 2);
  }
}

module louvres(len, n, pitch) {                   // downward-sloping slots, rain runs off
  for (i = [0 : n - 1]) translate([0, 10 + i * pitch, 0]) rotate([45, 0, 0]) cube([len, 3, 12], center = true);
}

module hood() {
  translate([hood_x, -hood_h, 0]) difference() {
    cube([hood_w, hood_h, hood_d]);
    translate([hood_t, -1, hood_t]) cube([hood_w - 2 * hood_t, hood_h - hood_t + 1, hood_d - 2 * hood_t]);
    // louvres on the front and both sides
    translate([hood_w / 2, 0, hood_d]) louvres(hood_w - 16, 6, 10);
    for (sx = [0, hood_w]) translate([sx, 0, hood_d / 2]) rotate([0, 90, 0]) louvres(hood_d - 16, 6, 10);
    // top: opening around the sensor-cable gland, and screw holes into the box inserts
    translate([hood_w / 2, hood_h - hood_t - 1, hood_d / 2]) rotate([-90, 0, 0]) cylinder(d = 26, h = hood_t + 2);
    for (s = hood_screws) translate([s[0] - hood_x, hood_h - hood_t - 1, s[1]]) rotate([-90, 0, 0]) cylinder(d = screw_d, h = hood_t + 2);
    // zip-tie slots in the top for the PMS5003 and ZE07-CO
    for (zx = [14, 40, 64, 86], zz = [16, hood_d - 16]) translate([zx - 2, hood_h - hood_t - 1, zz - 2]) cube([4, hood_t + 2, 4]);
  }
  // open bottom: glue stainless mesh across it with neutral-cure silicone
}

module shield_plate() {                            // one 45-degree louvre of the radiation shield
  difference() {
    union() {
      rotate_extrude($fn = 96) polygon([[sh_od / 2 - 2.5, 0], [sh_od / 2, 0], [sh_od / 2 - 9, 9], [sh_od / 2 - 11.5, 9]]);
      for (a = [0, 120, 240]) rotate([0, 0, a]) translate([sh_rod_r, 0, 0]) cylinder(d = 9, h = sh_pitch);   // stacking standoffs
    }
    for (a = [0, 120, 240]) rotate([0, 0, a]) translate([sh_rod_r, 0, -1]) cylinder(d = screw_d, h = sh_pitch + 2);
  }
}

module shield_cap() {                              // solid roof with the arm boss and the sensor-board hanger
  difference() {
    union() {
      difference() {
        cylinder(d1 = sh_od, d2 = sh_od - 24, h = 12, $fn = 96);
        translate([0, 0, -0.01]) cylinder(d1 = sh_od - 6, d2 = sh_od - 24, h = 9, $fn = 96);
      }
      for (a = [0, 120, 240]) rotate([0, 0, a]) translate([sh_rod_r, 0, 0]) cylinder(d = 9, h = 9.01);
      translate([sh_od / 2 - 6, -10, 0]) cube([16, 20, 12]);        // arm boss
    }
    for (a = [0, 120, 240]) rotate([0, 0, a]) translate([sh_rod_r, 0, -1]) cylinder(d = screw_d, h = 14);
    for (dx = [-2, 6]) translate([sh_od / 2 + dx, 0, -1]) cylinder(d = insert_d, h = 14);   // M3 inserts for the arm
    for (dx = [-12, 12]) translate([dx, 0, -1]) cylinder(d = 3, h = 14);   // hanger for the sensor board
  }
}

module arm() {                                     // flat plate from the box top to the shield cap (plan view: x, depth)
  linear_extrude(5) difference() {
    hull() for (p = concat(arm_box_holes, arm_shield_holes)) translate(p) circle(d = 12);
    for (p = concat(arm_box_holes, arm_shield_holes)) translate(p) circle(d = screw_d);
  }
}

module shield() {
  for (i = [0 : sh_plates - 1]) translate([0, 0, i * sh_pitch]) color("white") shield_plate();
  translate([0, 0, sh_plates * sh_pitch]) color("white") shield_cap();
}

// ---------- dummy components, for checking the fit ----------
module dummy(pos, size, col) { color(col) translate(pos) cube(size); }
// layout (box coordinates, mm from the outside bottom-left corner; glands are in the bottom face, Y = 0)
module inside_parts() {
  z0 = wall + 6 + 2.5;                             // top of the mounting plate
  dummy([12,  22, z0], batt_holder, "SteelBlue");            // bottom left (cable channel below it)
  dummy([86,  16, z0], esp_board,   "DimGray");              // bottom right, above the sensor-hood gland
  dummy([160, 16, z0], wago,        "Gold");                 // 5 V
  dummy([160, 50, z0], wago,        "Gold");                 // GND
  dummy([8,  106, z0], ws_d,        "ForestGreen");          // above the cells
  dummy([58, 106, z0], ina219,      "MediumPurple");         // 0x41 solar
  dummy([58, 132, z0], ina219,      "MediumPurple");         // 0x40 load
  dummy([90, 106, z0 + 6], i2c_hub, "DarkSeaGreen");         // on 6 mm spacers
  dummy([96, 132, z0 + 8 + 8.5], ds3231,   "RoyalBlue");     // plugged into the hub
  dummy([96, 110, z0 + 8 + 8.5], max17048, "Orange");
}
module lid_parts() {
  color("Black") translate([133 - oled[0] / 2, 112, out_d - oled[2] - 1]) cube(oled);
  color("Tan") translate([148, 40, out_d - io_board[2] - 1]) cube(io_board);
  color("White") translate([14.5, 38.5, out_d + lid_t - 0.3]) cube([71, 91, 0.4]);   // QR sticker
  color("Red") translate([133, 96, out_d - 6]) cylinder(d = 5, h = 6);
  color("Black") translate([133, 60, out_d - 10]) cylinder(d = 12, h = 9);
}
module hood_parts() {
  color("SlateGray") translate([hood_x + 10, -hood_t - pms5003[1], 12]) cube([pms5003[0], pms5003[1], pms5003[2]]);
  color("Silver") translate([hood_x + 66, -hood_t - ze07[1], 18]) cube([ze07[0], ze07[1], ze07[2]]);
}

/* ---------- Site parts (for the installed view only) ---------- */
panel = [340, 230, 18];   // 10 W, 12 V panel - sizes vary by maker, measure yours
pole_d = 40;

// box parts are modelled lying on their back; rotate([90,0,0]) stands them upright:
// box (x, y, z) -> world (x, -z, y), so the lid faces the viewer and Y becomes height
module box_group(gap) {
  color("LightGray") body();
  color("Gainsboro") plate();
  inside_parts();
  translate([0, 0, out_d + gap]) color("Silver") lid();
  translate([0, 0, gap]) lid_parts();
  translate([0, -gap, 0]) { color("LightGray") hood(); hood_parts(); }
}
sh_h = sh_plates * sh_pitch + 12;
sh_pos = [sh_cx, -sh_depth_c, out_h - sh_h];
module assembly(gap = 0) {
  rotate([90, 0, 0]) box_group(gap);
  translate(sh_pos - [gap, 0, 0]) shield();
  color("DarkGray") translate([0, 0, out_h + gap / 2]) mirror([0, 1, 0]) arm();   // depth -> world -y
}
module installed() {
  assembly(0);
  color("DimGray") translate([out_w / 2, pole_d / 2 + 2, -400]) cylinder(d = pole_d, h = 400 + out_h + 95);
  // panel above the box, tilted 15 degrees towards the viewer (south)
  color("MidnightBlue") translate([out_w / 2, -60, out_h + 90]) rotate([15, 0, 0]) translate([-panel[0] / 2, -panel[1] / 2, 0])
    cube([panel[0], panel[1], panel[2]]);
  color("DimGray") translate([out_w / 2 - 15, -10, out_h + 10]) cube([30, 30, 90]);
}

if (part == "assembly") assembly(0);
if (part == "exploded") assembly(70);
if (part == "installed") installed();
if (part == "inside") { color("LightGray") body(); color("Gainsboro") plate(); inside_parts(); }
if (part == "body") body();
if (part == "lid") lid();
if (part == "plate") plate();
if (part == "hood") hood();
if (part == "shield_plate") shield_plate();
if (part == "shield_cap") shield_cap();
if (part == "arm") arm();
