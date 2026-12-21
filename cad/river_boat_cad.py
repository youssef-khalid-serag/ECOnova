"""
River Cleaner Boat - parametric CAD (CadQuery)
=============================================
Generates every printable part as STL and the laser-cut parts as DXF.

    pip install cadquery
    python river_boat_cad.py

Boat coordinate system (used by the deck / ramp / assembly):
    X = forward->aft (bow at X=0, pontoons run X 0..800)
    Y = port(-) / starboard(+), centreline Y=0
    Z = up, Z=0 is the bottom of the pontoons
All units in mm. Change the parameters below and re-run.
"""
import math
import os
import cadquery as cq

HERE = os.path.dirname(os.path.abspath(__file__))
STL = os.path.join(HERE, "stl")
DXF = os.path.join(HERE, "dxf")
os.makedirs(STL, exist_ok=True)
os.makedirs(DXF, exist_ok=True)

# ----------------------------------------------------------------- parameters
# Acrylic electronics tube (measure YOUR tube and edit these 3 lines)
TUBE_OD = 110.0
TUBE_ID = 104.0
TUBE_LEN = 180.0
FIT = 0.4                      # diametral clearance spigot -> tube
SPIG_D = TUBE_ID - FIT
ORING_W, ORING_DEPTH = 3.2, 2.4  # groove for 3 mm O-ring cord (or fill with silicone)

# GA25-370 gear motor
GA25_SHAFT_D = 4.0
GA25_FLAT = 3.5                # across-flat of the D shaft
GA25_BOSS = 9.0                # clearance for gearbox front boss
GA25_HOLE_SPACING = 17.0       # 2 x M3 on the gearbox face
GA25_BODY_D = 25.0

# L298N module mounting-hole square (measure yours: usually 36-38)
L298N_HOLES = 37.0

# Hull layout
PONTOON_D = 110.0              # PVC pipe OD
PONTOON_L = 560.0
PONTOON_Y = 175.0              # pontoon centreline offset from Y=0
DECK_T = 5.0
DECK_X0, DECK_X1 = 220.0, 700.0
DECK_HALF_W = 240.0
DECK_Z = PONTOON_D             # deck underside sits on top of pontoons
WATERLINE_Z = 55.0             # ~half-submerged at full load (see README)

# Paddle wheels (propulsion)
WHEEL_R = 60.0
WHEEL_W = 50.0
WHEEL_DIP = 30.0               # how deep the paddles bite
WHEEL_X = 625.0
WHEEL_Y = PONTOON_Y
AXIS_Z = WATERLINE_Z - WHEEL_DIP + WHEEL_R      # 85
AXIS_DROP = DECK_Z - AXIS_Z                      # axis below deck underside

# Ramp / conveyor
RAMP_INNER_W = 200.0
RAMP_PLATE_T = 5.0
RB = (35.0, 40.0)              # bottom roller centre (x, z)
RT = (245.0, 215.0)            # top roller centre (x, z)
TOP_ROLLER_D = 40.0
BOT_ROLLER_D = 30.0
RAMP_HALF = 35.0               # half width of the side-plate strip
BIN_X0, BIN_X1 = 275.0, 475.0
BIN_W, BIN_H = 190.0, 90.0
CYL_X = 550.0
STRAP_X = (290.0, 420.0, 530.0)      # pontoon strap stations
SADDLE_X = (45.0, 80.0)              # ramp-to-pontoon saddles

M3, M3_TAP, M4, M4_TAP = 3.3, 2.6, 4.4, 3.4


def save(wp, name):
    cq.exporters.export(wp, os.path.join(STL, name + ".stl"), tolerance=0.05, angularTolerance=0.15)
    print("  stl/" + name + ".stl")


def cyl(d, h, x=0, y=0, z=0):
    return cq.Workplane("XY").circle(d / 2).extrude(h).translate((x, y, z))


def box(x0, x1, y0, y1, z0, z1):
    return (cq.Workplane("XY").box(x1 - x0, y1 - y0, z1 - z0, centered=False)
            .translate((x0, y0, z0)))


def d_bore(depth, z0=0.0):
    """D-shaped bore for the GA25 shaft along +Z starting at z0."""
    d = GA25_SHAFT_D + 0.25
    flat = GA25_FLAT - GA25_SHAFT_D / 2 + 0.1
    c = cyl(d, depth)
    keep = box(-d, flat, -d, d, 0, depth)
    return c.intersect(keep).translate((0, 0, z0))


def grub_hole(z, length, zbottom):
    """Radial M3 set-screw hole along +X at height z, plus an M3 nut trap
    that opens on the bottom face (zbottom) so the nut slides in from there."""
    h = cq.Workplane("YZ").circle(M3 / 2).extrude(length).translate((0, 0, z))
    trap = box(3.6, 6.3, -3.1, 3.1, zbottom - 1.0, z + 3.1)
    return h.union(trap)


# ======================================================= 1. electronics tube base
def cylinder_base():
    disc = cyl(150, 6)
    spig = cyl(SPIG_D, 14, z=6)
    groove = cyl(SPIG_D + 2, ORING_W, z=12).cut(cyl(SPIG_D - 2 * ORING_DEPTH, ORING_W, z=12))
    part = disc.union(spig).cut(groove)
    # 4 x M4 deck bolts on PCD 130
    for a in (45, 135, 225, 315):
        x, y = 65 * math.cos(math.radians(a)), 65 * math.sin(math.radians(a))
        part = part.cut(cyl(M4, 40, x, y, -1))
    # 4 x PG7 cable glands: 12.7 through a 4 mm floor, 24 mm nut pockets from the top
    for x in (-25, 25):
        for y in (-20, 20):
            part = part.cut(cyl(12.7, 30, x, y, -1)).cut(cyl(24, 30, x, y, 4))
    # 2 x self-tap holes for the sled foot
    for x in (-7.5, 7.5):
        for y in (-38, 38):
            part = part.cut(cyl(M3_TAP, 10, x, y, 12))
    return part


# ======================================================= 2. electronics tube cap
def cylinder_cap():
    disc = cyl(TUBE_OD + 6, 5)
    spig = cyl(SPIG_D, 12, z=5).cut(cyl(SPIG_D - 12, 13, z=5))
    groove = cyl(SPIG_D + 2, ORING_W, z=9.5).cut(cyl(SPIG_D - 2 * ORING_DEPTH, ORING_W, z=9.5))
    part = disc.union(spig).cut(groove)
    part = part.cut(cyl(16.2, 20, 25, -20, -1))     # 16 mm waterproof power switch
    part = part.cut(cyl(12.2, 20, 25, 20, -1))      # 12 mm waterproof DC charge jack
    part = part.cut(cyl(5.2, 20, -25, 0, -1))       # 5 mm status LED
    # two finger grips on the rim
    for a in (90, 270):
        x, y = 55 * math.cos(math.radians(a)), 55 * math.sin(math.radians(a))
        part = part.cut(box(x - 10, x + 10, y - 3, y + 3, 3, 6).translate((0, 0, 0)))
    return part


# ======================================================= 3. electronics sled
def electronics_sled():
    H = 150.0
    plate = box(-2.5, 2.5, -47, 47, 0, H)
    foot = box(-12, 12, -45, 45, 0, 4)
    part = plate.union(foot)
    # gussets
    for y in (-30, 0, 30):
        g = (cq.Workplane("XZ").polyline([(2.5, 4), (12, 4), (2.5, 14)]).close()
             .extrude(3).translate((0, y + 1.5, 0)))
        part = part.union(g).union(g.mirror("YZ"))
    for x in (-7.5, 7.5):
        for y in (-38, 38):
            part = part.cut(cyl(M3, 10, x, y, -1))
    # side A (+X): two L298N on 6 mm bosses
    for zc in (45.0, 100.0):
        for dy in (-L298N_HOLES / 2, L298N_HOLES / 2):
            for dz in (-L298N_HOLES / 2, L298N_HOLES / 2):
                boss = (cq.Workplane("YZ").circle(3.5).extrude(6).translate((2.5, dy, zc + dz)))
                hole = (cq.Workplane("YZ").circle(M3_TAP / 2).extrude(9).translate((0.5, dy, zc + dz)))
                part = part.union(boss).cut(hole)
    # side B (-X): battery strap slots, ESP32 + buck zip-tie slots
    for y in (-31, 31):
        part = part.cut(box(-5, 5, y - 1.6, y + 1.6, 26, 48))         # 20 mm velcro strap
    for zc in (95.0, 125.5):
        for y in (-30, 30):
            part = part.cut(box(-5, 5, y - 1.5, y + 1.5, zc - 2.5, zc + 2.5))  # zip ties
    # cable notches & pull handle
    for y in (-47, 47):
        for zc in (75, 140):
            part = part.cut(cq.Workplane("YZ").circle(6).extrude(10).translate((-5, y, zc)))
    part = part.cut(cq.Workplane("YZ").slot2D(30, 9).extrude(10).translate((-5, 0, 143)))
    return part


# ======================================================= 4. paddle wheel
def paddle_wheel(n=8):
    hub = cyl(18, WHEEL_W)
    disc = cyl(2 * 42, 2.5)
    part = hub.union(disc).union(disc.translate((0, 0, WHEEL_W - 2.5)))
    for i in range(n):
        a = 360.0 / n * i
        blade = (box(8, WHEEL_R, -1.2, 1.2, 0, WHEEL_W)
                 .rotate((0, 0, 0), (0, 0, 1), a))
        part = part.union(blade)
    # motor side = z0; boss for the grub screw
    part = part.union(cyl(18, 12, z=-10))
    part = part.cut(d_bore(8.5, -10.01))
    part = part.cut(grub_hole(-5.5, 12, -10))
    return part


# ======================================================= 5. paddle motor mount (under deck)
CRADLE_BORE = 25.6          # slip fit over the 24.4 mm motor / 25 mm gearbox
CRADLE_HOLES = 15.0         # 4 x M3 on a 30 x 30 square, centred on the MOTOR BODY
CRADLE_LEN = 48.0


def paddle_motor_mount():
    """Hanger under the deck. The motor is located by its round BODY (25.6 hole),
    not by the shaft, so it works whether the gearbox shaft is centred or offset."""
    drop = AXIS_DROP + 22.0
    # z = 0 is the deck underside; the flange screws up into the deck
    flange = box(-28, 28, -40, 0, -5, 0)
    plate = box(-28, 28, -5, 0, -drop, 0)       # vertical plate, wheel side = +Y
    part = flange.union(plate)
    for sx in (-1, 1):
        g = (cq.Workplane("YZ").polyline([(-5, -5), (-34, -5), (-5, -34)]).close()
             .extrude(4).translate((sx * 26 - 2, 0, 0)))
        part = part.union(g)
    for x in (-15, 15):                                         # M4 into deck
        part = part.cut(cyl(M4, 10, x, -22, -6))
    zc = -AXIS_DROP
    part = part.cut(cq.Workplane("XZ").circle(CRADLE_BORE / 2).extrude(-10).translate((0, -7, zc)))
    for dx in (-CRADLE_HOLES, CRADLE_HOLES):
        for dz in (-CRADLE_HOLES, CRADLE_HOLES):
            part = part.cut(cq.Workplane("XZ").circle(M3 / 2).extrude(-10).translate((dx, -7, zc + dz)))
    return part


def motor_cradle():
    """Clamp sleeve for a GA25/JGA25-370 (x4: 2 paddle + 2 ramp).
    Flange (z 0..4) bolts to the hanger / ramp plate with 4 x M3.
    Slide the motor in from the back until the gearbox face is FLUSH with the
    far side of the plate, then tighten the 2 clamp screws."""
    part = box(-20, 20, -20, 20, 0, 4).union(cyl(CRADLE_BORE + 6, CRADLE_LEN))
    r0 = CRADLE_BORE / 2 + 1
    ears = (cq.Workplane("YZ").polyline([(r0, 8), (r0 + 8, 16), (r0 + 8, 36), (r0, 36)]).close()
            .extrude(18).translate((-9, 0, 0)))           # 45 deg underside = prints without support
    part = part.union(ears)
    part = part.cut(cyl(CRADLE_BORE, CRADLE_LEN + 2, z=-1))
    part = part.cut(box(-1, 1, 0, 30, 6, CRADLE_LEN + 1))            # clamp slit
    for zc in (21.0, 31.0):
        part = part.cut(cq.Workplane("YZ").circle(M3 / 2).extrude(30).translate((-15, CRADLE_BORE / 2 + 5, zc)))
        part = part.cut(cq.Workplane("YZ").polygon(6, 6.4).extrude(3).translate((6.5, CRADLE_BORE / 2 + 5, zc)))
    for dx in (-CRADLE_HOLES, CRADLE_HOLES):
        for dy in (-CRADLE_HOLES, CRADLE_HOLES):
            part = part.cut(cyl(M3, 10, dx, dy, -1))
    return part


def motor_cradle_cap():
    """Push-on splash cap for the back of the cradle; wire exit sealed with hot glue."""
    od = CRADLE_BORE + 6
    part = cyl(od + 4.4, 14).cut(cyl(od + 0.4, 14, z=2))
    part = part.cut(cyl(7, 5, 0, -8, -1))
    return part


# ======================================================= 6. conveyor rollers
def top_roller_half(male=True):
    L = (RAMP_INNER_W - 4) / 2
    part = cyl(TOP_ROLLER_D, L)
    part = part.cut(d_bore(8.5, -0.01))
    part = part.cut(grub_hole(4.5, TOP_ROLLER_D / 2 + 1, 0))
    # anti-slip ribs
    for i in range(12):
        a = 30 * i
        r = box(TOP_ROLLER_D / 2 - 0.8, TOP_ROLLER_D / 2 + 0.8, -1, 1, 12, L - 3).rotate((0, 0, 0), (0, 0, 1), a)
        part = part.cut(r)
    hexd = 14.0
    if male:
        part = part.union(cq.Workplane("XY").polygon(6, hexd).extrude(10).translate((0, 0, L)))
    else:
        part = part.cut(cq.Workplane("XY").polygon(6, hexd + 0.4).extrude(10.5).translate((0, 0, L - 10.5)))
    return part


def bottom_roller_half(male=True):
    L = (RAMP_INNER_W - 4) / 2
    part = cyl(BOT_ROLLER_D, L).cut(cyl(9, L + 20, z=-5))
    part = part.cut(cyl(22.2, 7.2, z=-0.01))          # 608 bearing pocket (outer end)
    hexd = 18.0
    if male:
        part = part.union(cq.Workplane("XY").polygon(6, hexd).extrude(8).translate((0, 0, L)).cut(cyl(9, 20, z=L - 1)))
    else:
        part = part.cut(cq.Workplane("XY").polygon(6, hexd + 0.4).extrude(8.5).translate((0, 0, L - 8.5)))
    return part


# ======================================================= 7. ramp saddle + corner bracket
def pontoon_saddle():
    """Spacer between the flat ramp side plate and the round PVC pontoon.
    A hose clamp / big zip tie runs through the vertical slot and around the pipe."""
    y0 = RAMP_INNER_W / 2 + RAMP_PLATE_T         # plate outer face (125)
    part = box(-20, 20, y0, PONTOON_Y - 40, 35, 75)
    part = part.cut(cq.Workplane("YZ").circle(PONTOON_D / 2 + 0.5).extrude(60).translate((-30, PONTOON_Y, WATERLINE_Z)))
    part = part.cut(box(-7.5, 7.5, y0 + 5, y0 + 8.5, 0, 120))          # strap channel
    for x in (-14, 14):
        part = part.cut(cq.Workplane("XZ").circle(M4_TAP / 2).extrude(-16).translate((x, y0 - 1, WATERLINE_Z)))
    return part.translate((0, -y0, -WATERLINE_Z))


def corner_bracket():
    part = box(0, 40, 0, 30, 0, 4).union(box(0, 40, 0, 4, 0, 30))
    g = cq.Workplane("YZ").polyline([(4, 4), (22, 4), (4, 22)]).close().extrude(3)
    part = part.union(g.translate((0, 0, 0))).union(g.translate((37, 0, 0)))
    for x in (10, 30):
        part = part.cut(cyl(M4, 10, x, 18, -1))
        part = part.cut(cq.Workplane("XZ").circle(M4 / 2).extrude(-10).translate((x, -1, 18)))
    return part


# ======================================================= 8. ultrasonic bracket (clips on bin rim)
RIM_T = 4.0


def sensor_bracket():
    arm = box(-85, RIM_T + 4.5, -16, 16, 0, 4)
    inner = box(-4, 0, -16, 16, -22, 0)
    outer = box(RIM_T + 0.5, RIM_T + 4.5, -16, 16, -22, 0)
    part = arm.union(inner).union(outer)
    part = part.cut(cq.Workplane("YZ").circle(M3_TAP / 2).extrude(10).translate((RIM_T - 1, 0, -12)))
    # sensor window: two transducers 16 mm, 26 mm apart, facing DOWN
    for dx in (-13, 13):
        part = part.cut(cyl(16.8, 10, -57 + dx, 0, -1))
    # hood walls around the PCB (45 x 20) + cable notch toward the rim
    walls = box(-82, -32, -13, 13, 4, 22).cut(box(-80, -34, -11, 11, 3, 30))
    walls = walls.cut(box(-36, -30, -5, 5, 10, 30))
    part = part.union(walls)
    # stiffening rib
    part = part.union(box(-32, RIM_T + 4.5, -2, 2, 4, 10))
    return part


def sensor_lid():
    return box(-25.5, 25.5, -13.5, 13.5, 0, 2).union(
        box(-23.7, 23.7, -10.7, 10.7, 2, 5).cut(box(-22, 22, -9, 9, 1, 6)))


# ======================================================= 9. laser-cut DXF parts
def export_dxf(face_wp, name):
    path = os.path.join(DXF, name + ".dxf")
    face = face_wp.faces("<Z").val()          # 2-D outline only (bottom face of the plate)
    cq.exporters.dxf.exportDXF(face, path)
    print("  dxf/" + name + ".dxf")


def deck_profile():
    """Deck plate (5 mm acrylic / PVC foam board), drawn in boat X/Y."""
    w = (cq.Workplane("XY").rect(DECK_X1 - DECK_X0, 2 * DECK_HALF_W)
         .extrude(DECK_T).translate(((DECK_X0 + DECK_X1) / 2, 0, 0)))
    cut = []
    for s in (-1, 1):
        cut.append(box(WHEEL_X - WHEEL_R - 10, WHEEL_X + WHEEL_R + 10,
                       min(s * (WHEEL_Y - WHEEL_W / 2 - 5), s * (WHEEL_Y + WHEEL_W / 2 + 5)),
                       max(s * (WHEEL_Y - WHEEL_W / 2 - 5), s * (WHEEL_Y + WHEEL_W / 2 + 5)), -1, 10))
        for x in (WHEEL_X - 15, WHEEL_X + 15):                 # paddle-motor mount bolts
            cut.append(cyl(M4, 10, x, s * (WHEEL_Y - WHEEL_W / 2 - 10 - 22), -1))
        for x in STRAP_X:                                        # pontoon strap slots
            for yy in (PONTOON_Y - 60, PONTOON_Y + 60):
                cut.append(box(x - 9, x + 9, s * yy - 2.5, s * yy + 2.5, -1, 10))
        for x in (DECK_X0 + 10, DECK_X0 + 30):                   # ramp corner brackets
            cut.append(cyl(M4, 10, x, s * (RAMP_INNER_W / 2 + RAMP_PLATE_T + 18), -1))
        for x in (BIN_X0 + 10, BIN_X1 - 10):                     # bin tie points
            cut.append(cyl(5, 10, x, s * (BIN_W / 2 - 5), -1))
        cut.append(cyl(8, 10, DECK_X0 + 65, s * (RAMP_INNER_W / 2 + 30), -1))  # ramp motor cable pass
    for a in (45, 135, 225, 315):                                 # electronics tube base bolts
        cut.append(cyl(M4, 10, CYL_X + 65 * math.cos(math.radians(a)), 65 * math.sin(math.radians(a)), -1))
    cut.append(box(CYL_X - 40, CYL_X + 40, -35, 35, -1, 10))      # gland window
    cut.append(cyl(8, 10, BIN_X1 + 8, 55, -1))                    # sensor cable pass
    for c in cut:
        w = w.cut(c)
    return w


def ramp_side_plate():
    """Ramp side plate drawn in boat X (->x) and Z (->y). Cut 2 (mirror one)."""
    ux, uz = RT[0] - RB[0], RT[1] - RB[1]
    L = math.hypot(ux, uz)
    ux, uz = ux / L, uz / L
    nx, nz = -uz, ux
    b = (RB[0] - ux * 18, RB[1] - uz * 18)
    t = (RT[0] + ux * 30, RT[1] + uz * 30)
    strip = [(b[0] + nx * RAMP_HALF, b[1] + nz * RAMP_HALF),
             (t[0] + nx * RAMP_HALF, t[1] + nz * RAMP_HALF),
             (t[0] - nx * RAMP_HALF, t[1] - nz * RAMP_HALF),
             (b[0] - nx * RAMP_HALF, b[1] - nz * RAMP_HALF)]
    w = cq.Workplane("XY").polyline(strip).close().extrude(RAMP_PLATE_T)
    leg = box(DECK_X0, DECK_X0 + 50, DECK_Z + DECK_T, RT[1], 0, RAMP_PLATE_T)
    w = w.union(leg)
    # top roller: motor body hole + 4 x M3 for the motor cradle (square aligned with the ramp)
    w = w.cut(cyl(CRADLE_BORE, 20, RT[0], RT[1], -1))
    for a in (-1, 1):
        for b in (-1, 1):
            w = w.cut(cyl(M3, 20, RT[0] + (a * ux + b * nx) * CRADLE_HOLES, RT[1] + (a * uz + b * nz) * CRADLE_HOLES, -1))
    # bottom roller: M8 tension slot along the ramp
    ang = math.degrees(math.atan2(uz, ux))
    w = w.cut(cq.Workplane("XY").slot2D(28, 8.5, ang).extrude(20).translate((RB[0] + ux * 6, RB[1] + uz * 6, -1)))
    # tie rods (M6) under the return run of the belt
    for f in (0.35, 0.8):
        px, pz = RB[0] + (RT[0] - RB[0]) * f - nx * 27, RB[1] + (RT[1] - RB[1]) * f - nz * 27
        w = w.cut(cyl(6.5, 20, px, pz, -1))
    # saddle screws
    for xs in SADDLE_X:
        for dx in (-14, 14):
            w = w.cut(cyl(M4, 20, xs + dx, WATERLINE_Z, -1))
    # corner-bracket holes on the leg
    for x in (DECK_X0 + 10, DECK_X0 + 30):
        w = w.cut(cyl(M4, 20, x, DECK_Z + DECK_T + 18, -1))
    return w


# ======================================================= build everything
if __name__ == "__main__":
    print("Building STL parts ...")
    parts = {
        "01_tube_base": cylinder_base(),
        "02_tube_cap": cylinder_cap(),
        "03_electronics_sled": electronics_sled(),
        "04_paddle_wheel_x2": paddle_wheel(),
        "05_paddle_motor_mount_x2": paddle_motor_mount(),
        "06_motor_cradle_x4": motor_cradle(),
        "06b_motor_cradle_cap_x4": motor_cradle_cap(),
        "07_top_roller_half_A": top_roller_half(True),
        "08_top_roller_half_B": top_roller_half(False),
        "09_bottom_roller_half_A": bottom_roller_half(True),
        "10_bottom_roller_half_B": bottom_roller_half(False),
        "11_pontoon_saddle_x4": pontoon_saddle(),
        "12_corner_bracket_x2": corner_bracket(),
        "13_sensor_bracket": sensor_bracket(),
        "14_sensor_lid": sensor_lid(),
    }
    for k, v in parts.items():
        save(v, k)
    print("Building DXF parts ...")
    export_dxf(deck_profile(), "deck_plate_5mm")
    export_dxf(ramp_side_plate(), "ramp_side_plate_5mm_x2")
    print("done.")
