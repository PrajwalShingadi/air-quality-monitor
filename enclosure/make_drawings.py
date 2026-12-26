"""make_drawings.py - 2D dimensioned drawings of the enclosure (numbers match enclosure.scad)
Run: python make_drawings.py   ->  drawings/ga_drawing.png, drawings/layout_drawing.png
"""
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.patches import FancyBboxPatch, Rectangle, Circle, Polygon

# ---- numbers from enclosure.scad ----
wall, in_w, in_h, in_d, lid_t, r_out = 4, 177, 160, 60, 5, 6
flange_w, flange_t = 14, 6
out_w, out_h, out_d = in_w + 2 * wall, in_h + 2 * wall, in_d + wall
hood_w, hood_h = 100, 80
hood_x = out_w - 6 - hood_w
sh_od, sh_plates, sh_pitch, arm_len = 100, 6, 14, 45
sh_h = sh_plates * sh_pitch + 12
sh_cx = -flange_w - arm_len - sh_od / 2
sh_z0 = out_h - sh_h
sh_depth_c = sh_od / 2 + 6
glands = [(22, "G1 solar"), (44, "G2 vent"), (66, "G3 shield"), (hood_x + hood_w / 2, "G4 sensor hood")]
corner = [(8, 8), (out_w - 8, 8), (8, out_h - 8), (out_w - 8, out_h - 8)]

INK, THIN, DIM, HID, FILL = "#1b1b1b", 0.8, "#1f5fa8", "#777777", "#eef1f4"
FS = 9


def box(ax, x, y, w, h, r=0, lw=1.6, fc=FILL, ec=INK, ls="-", z=2):
    if r:
        p = FancyBboxPatch((x + r, y + r), w - 2 * r, h - 2 * r, boxstyle=f"round,pad={r}", lw=lw, fc=fc, ec=ec, ls=ls, zorder=z)
    else:
        p = Rectangle((x, y), w, h, lw=lw, fc=fc, ec=ec, ls=ls, zorder=z)
    ax.add_patch(p)


def dim(ax, p1, p2, off, text, horiz=True, fs=FS):
    """dimension between p1 and p2; off = distance of the dimension line from p1/p2 (signed)"""
    (x1, y1), (x2, y2) = p1, p2
    kw = dict(color=DIM, lw=0.7, zorder=5)
    if horiz:
        yl = y1 + off
        ax.plot([x1, x1], [y1, yl + (2 if off > 0 else -2)], **kw)
        ax.plot([x2, x2], [y2, yl + (2 if off > 0 else -2)], **kw)
        ax.annotate("", (x1, yl), (x2, yl), arrowprops=dict(arrowstyle="<|-|>", color=DIM, lw=0.7, shrinkA=0, shrinkB=0, mutation_scale=8), zorder=5)
        ax.text((x1 + x2) / 2, yl + (1.5 if off > 0 else -1.5), text, ha="center", va="bottom" if off > 0 else "top", color=DIM, fontsize=fs, zorder=6,
                bbox=dict(fc="white", ec="none", pad=0.6))
    else:
        xl = x1 + off
        ax.plot([x1, xl + (2 if off > 0 else -2)], [y1, y1], **kw)
        ax.plot([x2, xl + (2 if off > 0 else -2)], [y2, y2], **kw)
        ax.annotate("", (xl, y1), (xl, y2), arrowprops=dict(arrowstyle="<|-|>", color=DIM, lw=0.7, shrinkA=0, shrinkB=0, mutation_scale=8), zorder=5)
        ax.text(xl + (1.5 if off > 0 else -1.5), (y1 + y2) / 2, text, ha="left" if off > 0 else "right", va="center", color=DIM, fontsize=fs,
                rotation=90, rotation_mode="anchor" if False else "default", zorder=6, bbox=dict(fc="white", ec="none", pad=0.6))


def label(ax, xy, txt, xytext, fs=FS):
    ax.annotate(txt, xy, xytext, fontsize=fs, color=INK, ha="center", va="center",
                arrowprops=dict(arrowstyle="-", color=INK, lw=0.6, shrinkA=2, shrinkB=0), zorder=7,
                bbox=dict(fc="white", ec="#999999", lw=0.5, pad=1.5, boxstyle="round,pad=0.25"))


def shield_front(ax, cx, z0):
    for i in range(sh_plates):
        zb = z0 + i * sh_pitch
        ax.add_patch(Polygon([(cx - sh_od / 2, zb), (cx + sh_od / 2, zb), (cx + sh_od / 2 - 9, zb + 9), (cx - sh_od / 2 + 9, zb + 9)],
                             closed=True, fc="white", ec=INK, lw=1.2, zorder=3))
    zc = z0 + sh_plates * sh_pitch
    ax.add_patch(Polygon([(cx - sh_od / 2, zc), (cx + sh_od / 2, zc), (cx + sh_od / 2 - 12, zc + 12), (cx - sh_od / 2 + 12, zc + 12)],
                         closed=True, fc="white", ec=INK, lw=1.2, zorder=3))
    for rx in (-40, 40):
        ax.plot([cx + rx, cx + rx], [z0, zc + 12], color=HID, lw=0.7, ls=(0, (4, 2)), zorder=4)


def title_block(fig, title, sheet):
    ax = fig.add_axes([0.62, 0.015, 0.37, 0.085]); ax.axis("off")
    ax.add_patch(Rectangle((0, 0), 1, 1, fill=False, lw=1.2, transform=ax.transAxes))
    ax.plot([0, 1], [0.5, 0.5], color=INK, lw=0.6, transform=ax.transAxes)
    for x in (0.55, 0.78):
        ax.plot([x, x], [0, 0.5], color=INK, lw=0.6, transform=ax.transAxes)
    ax.text(0.02, 0.75, title, fontsize=11, weight="bold", va="center", transform=ax.transAxes)
    ax.text(0.02, 0.25, "IoT air quality monitor · 3D-printed enclosure", fontsize=8.5, va="center", transform=ax.transAxes)
    ax.text(0.565, 0.25, "Units: mm · Rev B", fontsize=8.5, va="center", transform=ax.transAxes)
    ax.text(0.795, 0.25, sheet, fontsize=8.5, va="center", transform=ax.transAxes)


# =====================================================================
# Sheet 1: general arrangement - front, right side, bottom
# =====================================================================
fig = plt.figure(figsize=(16.5, 11.7), dpi=150)
fig.text(0.02, 0.975, "General arrangement and final dimensions", fontsize=16, weight="bold", va="top")
fig.text(0.02, 0.948, "Third-angle projection. Device as mounted, lid facing you. Sizes of bought parts vary: measure yours and change enclosure.scad.",
         fontsize=10, va="top", color="#444444")

# ---- front view ----
ax = fig.add_axes([0.02, 0.30, 0.60, 0.62]); ax.set_aspect("equal"); ax.axis("off")
ax.set_xlim(-200, 250); ax.set_ylim(-125, 215)
ax.text(-200, 208, "FRONT VIEW", fontsize=11, weight="bold")
for fx in (-flange_w, out_w):
    box(ax, fx, 0, flange_w, out_h, lw=1.2)
    for fz in (out_h * 0.25, out_h * 0.75):
        box(ax, fx + flange_w / 2 - 3, fz - 13, 6, 26, r=2.9, lw=0.8, fc="white")
box(ax, 0, 0, out_w, out_h, r=r_out)
box(ax, 14, 38, 72, 92, lw=0.8, fc="white"); ax.text(50, 84, "QR sticker\n70 × 90\n(0.4 mm recess)", ha="center", va="center", fontsize=8.5)
box(ax, 120, 118, 26, 15, lw=0.9, fc="#2b2b2b"); ax.text(133, 138, "OLED", ha="center", fontsize=8)
ax.add_patch(Circle((133, 96), 2.65, fc="#d33", ec=INK, lw=0.8, zorder=3)); ax.text(140, 96, "RGB LED Ø5", va="center", fontsize=8)
ax.add_patch(Circle((133, 60), 7, fc="none", ec=HID, ls=(0, (3, 2)), lw=0.8, zorder=3)); ax.text(124, 60, "buzzer behind\n1.2 mm skin", va="center", ha="right", fontsize=8)
for cx, cz in corner:
    ax.add_patch(Circle((cx, cz), 3.3, fc="white", ec=INK, lw=0.8, zorder=3))
box(ax, hood_x, -hood_h, hood_w, hood_h, lw=1.4)
for i in range(6):
    ax.add_patch(Rectangle((hood_x + 8, -hood_h + 10 + i * 10 - 1.5), hood_w - 16, 3, fc="white", ec=INK, lw=0.6, zorder=3))
ax.text(hood_x + hood_w / 2, -hood_h - 5, "open bottom with stainless mesh", ha="center", va="top", fontsize=8)
shield_front(ax, sh_cx, sh_z0)
arm_x0, arm_x1 = sh_cx + sh_od / 2 - 2 - 6, 37 + 6
box(ax, arm_x0, out_h, arm_x1 - arm_x0, 5, lw=1.0, fc="#d6d9dd")
ax.text((arm_x0 + arm_x1) / 2, out_h + 7, "arm", ha="center", va="bottom", fontsize=8)
ax.text(sh_cx, sh_z0 - 6, "radiation shield\n(SGP41 + SHT40 inside)", ha="center", va="top", fontsize=8.5)
# dimensions
dim(ax, (0, out_h), (out_w, out_h), 12, "185 box")
dim(ax, (-flange_w, out_h), (out_w + flange_w, out_h), 26, "213 with flanges (printed body)")
dim(ax, (sh_cx - sh_od / 2, sh_z0), (out_w + flange_w, sh_z0), -(sh_z0 + 112), "358 overall width")
dim(ax, (sh_cx - sh_od / 2, sh_z0), (sh_cx + sh_od / 2, sh_z0), -30, "Ø100")
dim(ax, (sh_cx + sh_od / 2, out_h - 30), (-flange_w, out_h - 30), -8, "45 gap", fs=8)
dim(ax, (out_w + flange_w, 0), (out_w + flange_w, out_h), 12, "168", horiz=False)
dim(ax, (hood_x + hood_w, -hood_h), (arm_x1, out_h + 5), 48, "253 overall height", horiz=False)
dim(ax, (hood_x + hood_w, -hood_h), (hood_x + hood_w, 0), 8, "80", horiz=False, fs=8)
dim(ax, (hood_x, -hood_h), (hood_x + hood_w, -hood_h), -20, "100 sensor hood")
dim(ax, (sh_cx - sh_od / 2, sh_z0), (sh_cx - sh_od / 2, out_h), -8, "96", horiz=False, fs=8)
dim(ax, (0, -4), (hood_x, -4), -50, "79", fs=8)
ax.text(-flange_w / 2, out_h * 0.5, "slots for\nhose clamps\nor M5 screws", ha="right", va="center", fontsize=7.5, color="#444444",
        transform=ax.transData, x=-flange_w - 2) if False else None
label(ax, (-flange_w / 2, out_h * 0.25 - 10), "flange slots: hose\nclamps or M5 screws", (-80, -30))

# ---- right side view ----
ax2 = fig.add_axes([0.63, 0.30, 0.17, 0.62]); ax2.set_aspect("equal"); ax2.axis("off")
ax2.set_xlim(-60, 130); ax2.set_ylim(-125, 215)
ax2.text(-60, 208, "RIGHT SIDE VIEW", fontsize=11, weight="bold")
# depth axis: 0 = back (pole side, left), +ve = towards the viewer of the front view (right)
box(ax2, 0, 0, out_d, out_h, lw=1.6)
box(ax2, out_d, 0, lid_t, out_h, lw=1.6, fc="#dde2e7")
box(ax2, 0, 0, flange_t, out_h, lw=1.0, fc="#d6d9dd")
box(ax2, 0, -hood_h, out_d, hood_h, lw=1.4)
for i in range(6):
    ax2.add_patch(Rectangle((8, -hood_h + 10 + i * 10 - 1.5), out_d - 16, 3, fc="white", ec=INK, lw=0.6, zorder=3))
for i in range(sh_plates + 1):
    zb = sh_z0 + i * sh_pitch
    t = 12 if i == sh_plates else 9
    ax2.add_patch(Polygon([(sh_depth_c - 50, zb), (sh_depth_c + 50, zb), (sh_depth_c + 50 - t, zb + t), (sh_depth_c - 50 + t, zb + t)], closed=True,
                          fc="white", ec="#888888", lw=0.9, zorder=1))
box(ax2, 26, out_h, 36, 5, lw=1.0, fc="#d6d9dd")
ax2.add_patch(Rectangle((-42, -120), 40, 330, fc="none", ec=HID, lw=0.8, ls=(0, (8, 3, 2, 3)), zorder=1))
ax2.text(-22, -118, "Ø40 pole\n(example)", ha="center", va="bottom", fontsize=7.5, color="#555555", rotation=90)
dim(ax2, (0, out_h), (out_d + lid_t, out_h), 10, "69")
dim(ax2, (0, out_h), (sh_depth_c + sh_od / 2, out_h), 22, "106 incl. shield")
dim(ax2, (0, -hood_h), (out_d, -hood_h), -12, "64", fs=8)
ax2.text(out_d - 2, 20, "lid 5 →", fontsize=7.5, va="center", ha="right")
ax2.text(sh_depth_c + 22, sh_z0 - 4, "shield\n(beyond)", ha="center", va="top", fontsize=7.5, color="#555555")

# ---- bottom view ----
ax3 = fig.add_axes([0.02, 0.06, 0.60, 0.24]); ax3.set_aspect("equal"); ax3.axis("off")
ax3.set_xlim(-200, 250); ax3.set_ylim(-45, 125)
ax3.text(-200, 112, "BOTTOM VIEW (looking up)", fontsize=11, weight="bold")
ax3.text(out_w + 24, out_d + 2, "front (lid)", fontsize=8, color="#555555")
ax3.text(out_w + 24, 2, "back (pole / wall)", fontsize=8, color="#555555")
# vertical axis = depth, front (lid) at the top
box(ax3, 0, 0, out_w, out_d, r=r_out, lw=1.6)
box(ax3, 0, out_d, out_w, lid_t, lw=1.2, fc="#dde2e7")
for fx in (-flange_w, out_w):
    box(ax3, fx, 0, flange_w, flange_t, lw=1.0, fc="#d6d9dd")
box(ax3, hood_x, 0, hood_w, out_d, lw=1.0, fc="#f8f8f8", ls=(0, (5, 2)))
for gx in range(int(hood_x) + 3, int(hood_x + hood_w) - 3, 8):
    ax3.plot([gx, gx], [3, out_d - 3], color="#bbbbbb", lw=0.6, zorder=2)
for gx, name in glands:
    ax3.add_patch(Circle((gx, out_d / 2), 6.25, fc="white", ec=INK, lw=1.0, zorder=4))
    ax3.plot([gx - 8, gx + 8], [out_d / 2, out_d / 2], color=INK, lw=0.4, zorder=4); ax3.plot([gx, gx], [out_d / 2 - 8, out_d / 2 + 8], color=INK, lw=0.4, zorder=4)
ax3.add_patch(Circle((sh_cx, sh_depth_c), sh_od / 2, fc="white", ec=INK, lw=1.2, zorder=2))
ax3.add_patch(Circle((sh_cx, sh_depth_c), 38.5, fc="white", ec=INK, lw=0.8, zorder=2))
ax3.text(sh_cx, sh_depth_c, "shield\nØ77 opening", ha="center", va="center", fontsize=7.5)
ax3.text(hood_x + hood_w / 2, out_d / 2 + 12, "sensor hood (G4 inside)", ha="center", fontsize=7.5, bbox=dict(fc="white", ec="none", pad=0.5), zorder=6)
for k, (gx, name) in enumerate(glands):
    dim(ax3, (0, out_d + lid_t), (gx, out_d / 2), 8 + 9 * k, str(int(gx)), fs=8)
    label(ax3, (gx, out_d / 2 - 6.25), name, (gx + (0 if k < 3 else 0), -12 - 11 * (k % 3)), fs=7.5)
dim(ax3, (0, 0), (glands[0][0], out_d / 2), -14, "32", horiz=False, fs=8)
fig.text(0.02, 0.045, "Glands G1, G3, G4: PG7 (cable 3–6.5 mm) in Ø12.5 holes.  G2: M12 breather vent.  All openings face down, so rain runs off them.",
         fontsize=9, color="#333333")

# ---- notes + parts table ----
axn = fig.add_axes([0.81, 0.30, 0.18, 0.62]); axn.axis("off")
notes = [
    ("PRINTED PARTS (PETG or ASA)", True),
    ("Body  213 × 168 × 64", False), ("Lid  185 × 168 × 5", False), ("Mounting plate  175 × 158 × 2.5", False),
    ("Sensor hood  100 × 80 × 64", False), ("Shield plate ×6  Ø100 × 14", False), ("Shield cap  110 × 100 × 12", False),
    ("Arm  110 × 36 × 5", False), ("", False),
    ("HARDWARE", True),
    ("M3 heat-set inserts ×16 (Ø4.2 × 7)", False), ("M3 × 12 countersunk ×4 (lid)", False), ("M3 × 8 ×8, M3 × 10 ×4 (arm)", False),
    ("M3 threaded rod ×3, 110 mm + nuts", False), ("PG7 glands ×3, M12 vent ×1", False), ("2 mm silicone cord, 0.7 m", False),
    ("Hose clamps ×2 for the pole", False), ("Stainless mesh 100 × 64", False), ("Acrylic 32 × 23 × 1 window", False), ("", False),
    ("OVERALL", True), ("358 W × 253 H × 106 D", False), ("Box alone 185 × 168 × 69", False), ("Weight ≈ 1.5 kg with cells", False),
]
y = 1.0
for t, bold in notes:
    axn.text(0, y, t, fontsize=9.5 if bold else 9, weight="bold" if bold else "normal", va="top", transform=axn.transAxes)
    y -= 0.04
title_block(fig, "Enclosure – general arrangement", "Sheet 1 of 2")
fig.savefig("drawings/ga_drawing.png", facecolor="white"); fig.savefig("drawings/ga_drawing.pdf", facecolor="white")
plt.close(fig)

# =====================================================================
# Sheet 2: internal layout (lid off) + inside of the lid
# =====================================================================
parts = [  # name, x, y, w, h, colour, text
    ("battery", 12, 22, 64, 80, "#cfe0ef", "3 × 18650 holder\n64 × 80"),
    ("esp", 86, 16, 70, 62, "#d9d9d9", "ESP32 on screw-\nterminal board\n70 × 62"),
    ("w5", 160, 16, 18.8, 30, "#f6e3a1", "WAGO\n5 V"),
    ("wg", 160, 50, 18.8, 30, "#f6e3a1", "WAGO\nGND"),
    ("ws", 8, 106, 45, 40, "#cfe8cf", "Waveshare\nSolar Power\nManager (D)\n45 × 40"),
    ("ina41", 58, 106, 26, 22, "#e3dbf3", "INA219\n0x41 solar"),
    ("ina40", 58, 132, 26, 22, "#e3dbf3", "INA219\n0x40 load"),
    ("hub", 90, 106, 70, 50, "#e4efe6", ""),
    ("ds", 96, 132, 38, 22, "#cdd8f5", "DS3231"),
    ("max", 96, 110, 25, 18, "#f7dcc2", "MAX17048"),
]
fig = plt.figure(figsize=(16.5, 11.7), dpi=150)
fig.text(0.02, 0.975, "Internal layout and lid", fontsize=16, weight="bold", va="top")
fig.text(0.02, 0.948, "Box seen from the front with the lid off. Parts sit on the 2.5 mm pegboard plate (M3 holes on a 10 mm grid), held with M3 nylon standoffs or cable ties.",
         fontsize=10, va="top", color="#444444")
ax = fig.add_axes([0.02, 0.10, 0.56, 0.83]); ax.set_aspect("equal"); ax.axis("off")
ax.set_xlim(-45, 230); ax.set_ylim(-75, 205)
ax.text(-45, 198, "INSIDE THE BOX (front view, lid removed)", fontsize=11, weight="bold")
box(ax, 0, 0, out_w, out_h, r=r_out, fc="#f2f2f2")
box(ax, wall, wall, in_w, in_h, r=r_out - 2, fc="white", lw=1.0)
for cx, cz in corner:
    box(ax, cx - 6, cz - 6, 12, 12, lw=0.8, fc="#d0d0d0")
    ax.add_patch(Circle((cx, cz), 2.1, fc="white", ec=INK, lw=0.6, zorder=3))
for name, x, y, w, h, c, t in parts:
    box(ax, x, y, w, h, fc=c, lw=1.1, z=3 if name not in ("ds", "max") else 4)
    if t:
        ax.text(x + w / 2, y + h / 2, t, ha="center", va="center", fontsize=8.2, zorder=6)
ax.text(125, 159.5, "I2C hub board 70 × 50 (DS3231 and MAX17048 plug in)", ha="center", va="center", fontsize=7.2, zorder=6)
for k in range(6):
    box(ax, 140 + (k % 2) * 9, 112 + (k // 2) * 11, 7, 6, fc="white", lw=0.6, z=5)
    ax.text(143.5 + (k % 2) * 9, 115 + (k // 2) * 11, f"P{k + 1}", ha="center", va="center", fontsize=5.5, zorder=6)
ax.text(152, 110, "JST-XH", ha="center", va="top", fontsize=6.5, zorder=6)
box(ax, 16, out_h - wall - 10, 26, 10, fc="#c8c8c8", lw=0.8, z=4)
ax.text(29, out_h - wall - 5, "arm boss", ha="center", va="center", fontsize=6.5, zorder=6)
for hx, hy in [(81, 30), (170, 88), (50, 152), (170, 138)]:
    ax.add_patch(Circle((hx, hy), 2.8, fc="#555555", ec=INK, lw=0.6, zorder=5))
ax.text(170, 92, "plate\nscrew", fontsize=6.5, ha="center", va="bottom")
# glands on the bottom face
for gx, name in glands:
    ax.add_patch(Rectangle((gx - 6.25, -1), 12.5, wall + 2, fc="#888888", ec=INK, lw=0.6, zorder=4))
    ax.text(gx, -8, name, ha="center", va="top", fontsize=7.5, rotation=0)
box(ax, hood_x, -hood_h * 0.55, hood_w, hood_h * 0.55, fc="none", lw=0.8, ls=(0, (5, 2)))
ax.text(hood_x + hood_w / 2, -40, "sensor hood below\n(PMS5003, ZE07-CO)", ha="center", fontsize=7.5, color="#555555")
# cable routes
route = dict(lw=2.2, alpha=0.55, zorder=4, solid_capstyle="round")
ax.plot([22, 22, 8, 8, 20, 20], [3, 18, 18, 120, 120, 112], color="#c0392b", **route)          # solar
ax.plot([66, 66, 83, 83, 144, 144], [3, 18, 18, 94, 94, 124], color="#2e86c1", **route)        # shield I2C to P2
ax.plot([129, 129, 158, 158], [3, 12, 12, 30], color="#27ae60", **route)                       # hood cable
ax.text(-3, 60, "solar\ncable", fontsize=7.5, color="#c0392b", ha="right", va="center")
ax.text(85, 52, "shield\ncable", fontsize=7.5, color="#2e86c1", ha="left", va="center")
ax.text(186, 12, "hood\ncable", fontsize=7.5, color="#27ae60", ha="left", va="center")
dim(ax, (0, out_h), (out_w, out_h), 10, "185")
dim(ax, (wall, out_h), (out_w - wall, out_h), 22, "177 inside")
dim(ax, (out_w, 0), (out_w, out_h), 12, "168", horiz=False)
dim(ax, (out_w, wall), (out_w, out_h - wall), 26, "160 inside", horiz=False)
dim(ax, (0, 0), (12, 0), -50, "12", fs=7.5)
dim(ax, (0, 0), (86, 0), -58, "86", fs=7.5)
dim(ax, (0, 0), (160, 0), -66, "160", fs=7.5)
dim(ax, (0, 0), (12, 22), -12, "22", horiz=False, fs=7.5)
dim(ax, (0, 0), (8, 106), -24, "106", horiz=False, fs=7.5)
fig.text(0.02, 0.05, "Depth inside: 60 mm. Tallest part (ESP32 board with wires) about 30 mm above the plate; lid parts hang 13 mm down from the lid.",
        fontsize=9, color="#333333")

# ---- lid, seen from inside ----
ax2 = fig.add_axes([0.60, 0.40, 0.38, 0.53]); ax2.set_aspect("equal"); ax2.axis("off")
ax2.set_xlim(-45, 200); ax2.set_ylim(-15, 190)
ax2.text(-10, 184, "INSIDE OF THE LID (taken off and laid face-down to the right of the box)", fontsize=10.5, weight="bold")
# opened to the left: mirror x
def mx(x): return out_w - x
box(ax2, 0, 0, out_w, out_h, r=r_out, fc="#f2f2f2")
for cx, cz in corner:
    ax2.add_patch(Circle((mx(cx), cz), 1.7, fc="white", ec=INK, lw=0.6, zorder=3))
box(ax2, mx(133) - 16, 114, 32, 23, fc="#dfe9f3", lw=0.8)
box(ax2, mx(133) - oled_w if False else mx(133) - 13.5, 112, 27, 27, fc="#3a3a3a", lw=0.9, z=4)
ax2.text(mx(133), 125.5, "OLED\n27 × 27", color="white", ha="center", va="center", fontsize=7.5, zorder=6)
ax2.add_patch(Circle((mx(133), 96), 3, fc="#d33", ec=INK, lw=0.8, zorder=4))
ax2.text(mx(133) + 6, 96, "RGB LED", va="center", fontsize=8)
ax2.add_patch(Circle((mx(133), 60), 7, fc="#333333", ec=INK, lw=0.8, zorder=4))
ax2.text(mx(133) + 10, 60, "buzzer", va="center", fontsize=8)
box(ax2, mx(148) - 30, 40, 30, 22, fc="#e8d7b9", lw=0.9, z=4)
ax2.text(mx(148) - 15, 51, "lid board\n30 × 22", ha="center", va="center", fontsize=7.5, zorder=6)
box(ax2, mx(86), 38, 72, 92, fc="none", lw=0.6, ls=(0, (3, 3)))
ax2.text(mx(50), 84, "QR sticker is on\nthe outside here", ha="center", va="center", fontsize=8, color="#666666")
ax2.plot([mx(163), mx(163), mx(190)], [62, 80, 80], color="#7d3c98", lw=2.2, alpha=0.6)
ax2.plot([mx(133), mx(133), mx(190)], [139, 150, 150], color="#7d3c98", lw=2.2, alpha=0.6)
ax2.text(mx(190) - 2, 115, "to the box:\nlid cable and\nOLED cable,\n30 cm each\n(service loop)", fontsize=7.5, color="#7d3c98", va="center", ha="right")
dim(ax2, (0, 0), (out_w, 0), -10, "185")
dim(ax2, (out_w, 0), (out_w, out_h), 6, "168", horiz=False)

# ---- part list for sheet 2 ----
axn = fig.add_axes([0.60, 0.10, 0.38, 0.27]); axn.axis("off")
rows = [("Part", "Size (W × H × D)", "Fixing"),
        ("3 × 18650 holder", "64 × 80 × 22", "2 × M3 + cable tie"),
        ("ESP32 + terminal board", "70 × 62 × 30", "4 × M3 nylon standoffs"),
        ("Waveshare (D)", "45 × 40 × 11", "4 × M3 standoffs"),
        ("INA219 × 2", "26 × 22 × 10", "2 × M2.5/M3 standoffs"),
        ("I2C hub (DS3231, MAX17048)", "70 × 50 × 25", "4 × M3 × 6 mm spacers"),
        ("WAGO 221-415 × 2", "18.8 × 30 × 8.4", "cable tie through the plate"),
        ("OLED, LED, buzzer, lid board", "see lid view", "M2 screws / hot glue"),
        ("Silica gel 10 g", "free space top right", "loose")]
for r, row in enumerate(rows):
    for c, t in enumerate(row):
        axn.text([0, 0.40, 0.68][c], 1 - r * 0.105, t, fontsize=9, weight="bold" if r == 0 else "normal", va="top", transform=axn.transAxes)
axn.plot([0, 1], [0.93, 0.93], color=INK, lw=0.6, transform=axn.transAxes)
title_block(fig, "Enclosure – internal layout", "Sheet 2 of 2")
fig.savefig("drawings/layout_drawing.png", facecolor="white"); fig.savefig("drawings/layout_drawing.pdf", facecolor="white")
plt.close(fig)
print("ok")
