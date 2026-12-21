"""Builds docs/River_Cleaner_Boat_Assembly_Guide.pdf (needs cadquery, matplotlib, reportlab)."""
import os
import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from reportlab.lib.pagesizes import A4, landscape
from reportlab.pdfgen import canvas
from reportlab.lib.colors import HexColor
from reportlab.lib.utils import ImageReader
import river_boat_cad as B
import render_previews as R

DOCS = R.DOCS
TMP = os.path.join(DOCS, "_pdf")
os.makedirs(TMP, exist_ok=True)
W, H = landscape(A4)
BGc, CARD, LINE = HexColor("#0d1117"), HexColor("#161b22"), HexColor("#30363d")
TXT, MUT, ACC, OK, WARN = HexColor("#e6edf3"), HexColor("#8b949e"), HexColor("#58a6ff"), HexColor("#3fb950"), HexColor("#e3b341")

STEPS = ["hull", "drive", "ramp", "bin", "elec"]


def dim(color, k=0.35):
    c = np.array(matplotlib.colors.to_rgb(color))
    return matplotlib.colors.to_hex(c * k + np.array([0.05, 0.07, 0.09]) * (1 - k))


def autocrop(path, margin=20):
    from PIL import Image, ImageChops
    im = Image.open(path).convert("RGB")
    bg = Image.new("RGB", im.size, (13, 17, 23))
    diff = ImageChops.difference(im, bg).convert("L").point(lambda v: 255 if v > 12 else 0)
    bb = diff.getbbox()
    if bb:
        l, t, r, b = bb
        im.crop((max(0, l - margin), max(0, t - margin), min(im.width, r + margin), min(im.height, b + margin))).save(path)
    return path


def render(items, path, elev, azim, zoom=1.15, frame=None, size=(10, 6.4), water=True):
    fig = plt.figure(figsize=size, dpi=150, facecolor=R.BG)
    ax = fig.add_axes([0, 0, 1, 1], projection="3d", facecolor=R.BG)
    draw_items = [(t, c, a) for t, c, a in items]
    if water:
        draw_items.append((R.water_tris(), "#0b3d63", 0.3))
    R.draw(ax, draw_items)
    pts = frame if frame is not None else np.concatenate([t for t, _, _ in items])
    R.style(ax, pts, elev, azim, zoom)
    fig.savefig(path, facecolor=R.BG)
    plt.close(fig)
    return autocrop(path)


def part_render(wp, color, path, elev=28, azim=-50):
    fig = plt.figure(figsize=(4, 4), dpi=130, facecolor=R.BG)
    ax = fig.add_axes([0, 0, 1, 1], projection="3d", facecolor=R.BG)
    t = R.tris(wp, 0.3)
    R.draw(ax, [(t, color, 1)])
    R.style(ax, t, elev, azim, 1.0)
    fig.savefig(path, facecolor=R.BG)
    plt.close(fig)
    return autocrop(path)


# ---------------------------------------------------------------- drawing helpers
def page(c, title, sub=None, n=None):
    c.setFillColor(BGc); c.rect(0, 0, W, H, fill=1, stroke=0)
    c.setFillColor(ACC); c.rect(0, H - 6, W, 6, fill=1, stroke=0)
    c.setFillColor(TXT); c.setFont("Helvetica-Bold", 20); c.drawString(36, H - 44, title)
    if sub:
        c.setFillColor(MUT); c.setFont("Helvetica", 11); c.drawString(36, H - 62, sub)
    c.setFillColor(MUT); c.setFont("Helvetica", 8)
    c.drawString(36, 18, "River Cleaner Boat  -  70 cm build  -  assembly guide")
    if n:
        c.drawRightString(W - 36, 18, f"page {n}")


def card(c, x, y, w, h):
    c.setFillColor(CARD); c.setStrokeColor(LINE); c.setLineWidth(0.8)
    c.roundRect(x, y, w, h, 8, fill=1, stroke=1)


def text_block(c, x, y, lines, size=10.5, lead=15, width=None, color=TXT):
    """lines: list of str. '#'=heading, '-'=bullet, 'N.'=numbered, '!'=warning."""
    from reportlab.lib.utils import simpleSplit
    width = width or 300
    for ln in lines:
        font, col, indent, prefix = "Helvetica", color, 0, ""
        if ln.startswith("# "):
            ln = ln[2:]; font = "Helvetica-Bold"; col = ACC; y -= 4
        elif ln.startswith("! "):
            ln = ln[2:]; col = WARN; font = "Helvetica-Bold"
        elif ln.startswith("- "):
            ln = ln[2:]; indent = 12; prefix = "•"
        elif ln[:3].rstrip(".").isdigit() and ln[1:3].startswith((".", " ")) or ln[:3].endswith("."):
            pass
        parts = simpleSplit(ln, font, size, width - indent)
        for i, p in enumerate(parts):
            c.setFont(font, size); c.setFillColor(col)
            if i == 0 and prefix:
                c.drawString(x, y, prefix)
            c.drawString(x + indent, y, p)
            y -= lead
        if not ln:
            y -= 4
    return y


def image(c, path, x, y, w, h):
    img = ImageReader(path)
    iw, ih = img.getSize()
    s = min(w / iw, h / ih)
    c.drawImage(img, x + (w - iw * s) / 2, y + (h - ih * s) / 2, iw * s, ih * s)


def table(c, x, y, cols, rows, widths, size=9, lead=15):
    c.setFont("Helvetica-Bold", size); c.setFillColor(ACC)
    xx = x
    for col, w in zip(cols, widths):
        c.drawString(xx, y, col); xx += w
    y -= 6; c.setStrokeColor(LINE); c.line(x, y, x + sum(widths), y); y -= lead - 4
    c.setFont("Helvetica", size)
    for r in rows:
        xx = x
        for i, (v, w) in enumerate(zip(r, widths)):
            c.setFillColor(TXT if i else HexColor("#c9d1d9"))
            c.drawString(xx, y, str(v)); xx += w
        y -= lead
    return y


# ---------------------------------------------------------------- build
def main():
    print("building geometry ...")
    items = R.build_items()
    frame = np.concatenate([t for g, t, c, a in items])
    imgs = {}

    print("rendering hero + steps ...")
    allc = [(t, c, a) for g, t, c, a in items]
    imgs["hero"] = render(allc, os.path.join(TMP, "hero.png"), 24, -128, 0.95, frame, (12, 8))
    imgs["stern"] = render(allc, os.path.join(TMP, "stern.png"), 28, -42, 0.95, frame, (12, 8))
    views = {"hull": (30, -125), "drive": (-18, -30), "ramp": (22, -135), "bin": (40, -60), "elec": (30, -40)}
    for k, grp in enumerate(STEPS):
        sel = []
        for g, t, c, a in items:
            i = STEPS.index(g)
            if i < k:
                sel.append((t, dim(c), a))
            elif i == k:
                sel.append((t, c, a))
        el, az = views[grp]
        imgs[grp] = render(sel, os.path.join(TMP, f"step_{grp}.png"), el, az, 0.95, frame, (11, 8), water=(grp != "drive"))

    # close-ups
    drive = [(t, c, a) for g, t, c, a in items if g == "drive"]
    imgs["drive_close"] = render(drive, os.path.join(TMP, "drive_close.png"), 15, -20, 1.0, None, (6, 5), water=False)
    elec = [(t, c, a) for g, t, c, a in items if g == "elec" and a > 0.3]
    imgs["elec_close"] = render(elec, os.path.join(TMP, "elec_close.png"), 18, -60, 1.0, None, (6, 6), water=False)

    print("rendering parts ...")
    pr = {
        "cradle": part_render(B.motor_cradle(), "#8b949e", os.path.join(TMP, "p_cradle.png"), 25, -60),
        "cap": part_render(B.motor_cradle_cap(), "#8b949e", os.path.join(TMP, "p_cap.png")),
        "mount": part_render(B.paddle_motor_mount(), "#8b949e", os.path.join(TMP, "p_mount.png"), 20, -120),
        "wheel": part_render(B.paddle_wheel(), "#ffa657", os.path.join(TMP, "p_wheel.png")),
        "saddle": part_render(B.pontoon_saddle(), "#7ee787", os.path.join(TMP, "p_saddle.png"), 20, 30),
        "bracket": part_render(B.corner_bracket(), "#7ee787", os.path.join(TMP, "p_bracket.png")),
        "roller": part_render(B.top_roller_half(True), "#f0883e", os.path.join(TMP, "p_roller.png")),
        "sensor": part_render(B.sensor_bracket(), "#a371f7", os.path.join(TMP, "p_sensor.png")),
        "base": part_render(B.cylinder_base(), "#58a6ff", os.path.join(TMP, "p_base.png")),
        "sled": part_render(B.electronics_sled(), "#f0883e", os.path.join(TMP, "p_sled.png"), 20, -35),
        "cap2": part_render(B.cylinder_cap(), "#58a6ff", os.path.join(TMP, "p_tubecap.png")),
    }

    out = os.path.join(DOCS, "River_Cleaner_Boat_Assembly_Guide.pdf")
    c = canvas.Canvas(out, pagesize=(W, H))
    c.setTitle("River Cleaner Boat - Assembly Guide"); c.setAuthor("Paradox")
    n = 1

    # ---------- 1 cover
    page(c, "River Cleaner Boat", "Trash-collecting catamaran  -  conveyor ramp  -  paddle-wheel drive  -  ESP32 Wi-Fi control", None)
    image(c, imgs["hero"], 20, 70, W * 0.66, H - 150)
    x0 = W * 0.68
    specs = [("Size (L x W x H)", "701 x 480 x 306 mm"), ("Draft", "~55 mm"), ("Weight", "~4.5 kg empty / 5.5 kg full"),
             ("Buoyancy", "10.6 kg (2x reserve)"), ("Drive", "2 x GA25-370 paddle wheels"), ("Collector", "200 mm belt, 2 x GA25-370"),
             ("Bin", "~20 x 19 x 9 cm, ultrasonic level"), ("Brain", "ESP32, phone browser control"), ("Battery", "3S 3000 mAh, ~60 min")]
    y = H - 110
    for k_, v in specs:
        card(c, x0, y - 30, W - x0 - 30, 38)
        c.setFillColor(MUT); c.setFont("Helvetica", 8.5); c.drawString(x0 + 12, y - 4, k_.upper())
        c.setFillColor(TXT); c.setFont("Helvetica-Bold", 12); c.drawString(x0 + 12, y - 21, v)
        y -= 46
    c.showPage(); n += 1

    # ---------- 2 dimensions
    page(c, "Overall dimensions", "All sizes in mm. Edit the parameters at the top of cad/river_boat_cad.py to change them.", n)
    image(c, os.path.join(DOCS, "dimensions.png"), 20, 40, W - 40, H - 120)
    c.showPage(); n += 1

    # ---------- 3 BOM
    page(c, "What you need", "Bought parts, printed parts and laser-cut parts", n)
    card(c, 30, 40, W / 2 - 40, H - 120)
    table(c, 44, H - 104, ["Bought part", "Qty", "Note"], [
        ("ESP32 DevKit (30 or 38 pin)", "1", "Makers - 295 EGP"),
        ("GA25-370 12V 300 RPM", "4", "2 paddle + 2 ramp - 250 EGP each"),
        ("L298N driver", "2", "#1 paddles, #2 ramp"),
        ("12V Li-ion 3S2P 3000 mAh + BMS", "1", "max 3.6 A"),
        ("HC-SR04", "1", "bin level"),
        ("LM2596 buck 12V -> 5V", "1", "ESP32 + sensor"),
        ("16 mm waterproof switch, DC jack, LED", "1 ea", "on the tube cap"),
        ("5 A fuse + holder", "1", "right after battery +"),
        ("PG7 cable glands", "4", "tube base"),
        ("PVC drain pipe 110 mm x 560", "2", "+ 4 end caps, PVC cement"),
        ("Acrylic tube 110/104 x 180", "1", "measure yours"),
        ("Deck sheet 480 x 480 x 5", "1", "PVC foam board / ply"),
        ("Belt loop 200 wide, ~620 around", "1", "plastic mesh + cleats"),
        ("M8 rod 220 + nuts, 2 x 608 bearings", "1", "bottom roller"),
        ("M6 rod 220 + nuts", "2", "ramp tie rods"),
        ("Basket ~20 x 19 x 9 cm", "1", "with drain holes"),
        ("Hose clamps ~120 mm", "10", "deck + saddles"),
        ("M3 x 10/16 screws + nuts", "~40", "cradles, sled"),
        ("M4 x 16 screws + nuts", "~16", "deck, base, brackets"),
        ("M3 grub screws", "4", "wheels + rollers"),
        ("3 mm O-ring cord / silicone", "-", "tube seals"),
    ], [190, 40, 150], size=8.6, lead=13.6)
    card(c, W / 2 + 10, H / 2 - 10, W / 2 - 40, H / 2 - 70)
    table(c, W / 2 + 24, H - 104, ["3D printed (PETG)", "Qty"], [
        ("01 tube base / 02 tube cap", "1 / 1"), ("03 electronics sled", "1"), ("04 paddle wheel", "2"),
        ("05 paddle motor mount", "2"), ("06 motor cradle  + 06b cradle cap", "4 + 4"),
        ("07/08 top roller half A/B", "1 + 1"), ("09/10 bottom roller half A/B", "1 + 1"),
        ("11 pontoon saddle", "4"), ("12 corner bracket", "2"), ("13 sensor bracket / 14 lid", "1 / 1"),
    ], [260, 60], size=8.6, lead=13.6)
    card(c, W / 2 + 10, 40, W / 2 - 40, H / 2 - 64)
    table(c, W / 2 + 24, H / 2 - 48, ["Laser cut (5 mm)", "Qty"], [
        ("deck_plate_5mm.dxf", "1"), ("ramp_side_plate_5mm_x2.dxf", "2 (one flipped)")], [260, 80], size=8.6, lead=14)
    text_block(c, W / 2 + 24, H / 2 - 100, ["- Print settings: PETG, 0.2 mm, 4 walls, 25-30 % infill.",
                                            "- Parts that touch water (wheels, saddles, cradles) -> PETG, not PLA.",
                                            "- Rollers print standing up; glue the hex joint with CA."], size=9.2, lead=13, width=W / 2 - 70, color=MUT)
    c.showPage(); n += 1

    # ---------- steps
    steps = [
        ("hull", "Step 1 - Hull: pontoons + deck", [
            "# Pontoons",
            "1. Cut 2 x 560 mm of 110 mm PVC drain pipe (avoid the bell end).",
            "2. Sand the ends, cement an end cap on each end, then run a silicone bead around every joint.",
            "3. Wait 24 h. Hold them under water for 1 h - no bubbles = OK.",
            "# Deck",
            "4. Laser cut deck_plate_5mm.dxf. The wide open end faces the BOW (ramp side).",
            "5. Lay the deck on the pontoons: pontoon centres 175 mm from the centreline, pontoon fronts 220 mm ahead of the deck.",
            "6. Strap each pontoon with 3 hose clamps through the slot pairs. Tighten evenly.",
            "! Pontoon ends must stop 5 mm before the wheel slots.",
        ], [("saddle", "-"), ]),
        ("drive", "Step 2 - Paddle-wheel drive (seen from below)", [
            "# Motor cradles (the fix for the offset shaft)",
            "1. The cradle grips the motor BODY, not the shaft, so it fits whether the gearbox shaft is centred or offset.",
            "2. Bolt a cradle to the INBOARD face of each paddle motor mount (4 x M3).",
            "3. Slide the motor in from the back until the gearbox face is FLUSH with the outer face of the mount. Tighten the 2 clamp screws.",
            "4. Push the cradle cap on the back; seal the wire exit with hot glue.",
            "# Mount + wheels",
            "5. Screw each mount under the deck next to its wheel slot (2 x M4, flange up against the deck).",
            "6. Push a paddle wheel onto each shaft (hub boss toward the motor), M3 nut in the trap, grub screw on the shaft FLAT.",
            "7. Spin by hand: paddles must not touch the deck slot edges.",
        ], [("cradle", "Motor cradle x4"), ("mount", "Paddle motor mount x2"), ("wheel", "Paddle wheel x2")]),
        ("ramp", "Step 3 - Conveyor ramp", [
            "1. Laser cut 2 ramp side plates (flip one = left + right).",
            "2. Press the 608 bearings into the bottom roller halves, join the halves (hex), slide onto the M8 rod.",
            "3. Rod through the slots in both plates. Nuts + washers outside. Do not tighten yet.",
            "4. Bolt a motor cradle to the OUTSIDE of each plate at the top hole (4 x M3). Motors in, gearbox face flush with the INSIDE of the plate.",
            "5. Fit the top roller halves onto both motor shafts (grub screws on the flats), joined by the hex in the middle.",
            "6. Loop the belt over both rollers. Fit the 2 M6 tie rods under the belt return run.",
            "7. Slide the M8 rod down its slot until the belt is snug, then tighten.",
            "8. Fix to the pontoons with 4 saddles + hose clamps, and to the deck with 2 corner brackets.",
            "! Bottom roller must sit ~25 mm under the waterline.",
        ], [("roller", "Top roller A/B"), ("saddle", "Pontoon saddle x4"), ("bracket", "Corner bracket x2")]),
        ("bin", "Step 4 - Bin + bin-level sensor", [
            "1. Place the basket on the deck right behind the top roller (front edge ~10 mm behind the ramp legs).",
            "2. Zip-tie it down through the 4 tie holes in the deck.",
            "3. Push the HC-SR04 into the sensor bracket (transducers facing DOWN through the holes), snap the lid on.",
            "4. Clip the bracket onto the REAR rim of the basket; tighten the M3 screw against the rim.",
            "5. Route the 4-core cable down through the sensor hole behind the bin and under the deck to the tube.",
            "! Measure the empty-bin distance later and enter it as BIN_EMPTY_CM in config.h.",
        ], [("sensor", "Sensor bracket")]),
        ("elec", "Step 5 - Electronics tube", [
            "1. Build the sled on the bench: side A = 2 x L298N on the bosses (self-tap M3).",
            "2. Side B = battery (velcro strap), ESP32 (pins facing out), LM2596 (zip tie).",
            "3. Wire everything (see the wiring page). Remove ENA/ENB jumpers on both L298N.",
            "4. Fit 4 PG7 glands in the base. Pass the motor + sensor cables through, then crimp/solder.",
            "5. Screw the sled to the base (4 x M3). O-ring or silicone on the base spigot, push the tube on.",
            "6. Fit switch, DC jack and LED in the cap. O-ring on the cap spigot, push into the tube.",
            "7. Silicone under the base flange, bolt to the deck (4 x M4).",
            "! Leak test: tissue paper inside, splash the tube for 5 min, check it's dry.",
        ], [("base", "Tube base"), ("sled", "Electronics sled"), ("cap2", "Tube cap")]),
    ]
    for grp, title, lines, parts_ in steps:
        page(c, title, "Bright = this step   |   dark = already assembled", n)
        image(c, imgs[grp], 20, 70, W * 0.58, H - 140)
        card(c, W * 0.6, 40, W * 0.4 - 30, H - 110)
        y = text_block(c, W * 0.6 + 14, H - 96, lines, size=9.6, lead=13.4, width=W * 0.4 - 58)
        thumbs = [p for p in parts_ if p[1] != "-"]
        if thumbs:
            tw = (W * 0.4 - 58) / len(thumbs)
            for i, (k_, lbl) in enumerate(thumbs):
                tx = W * 0.6 + 14 + i * tw
                image(c, pr[k_], tx, 58, tw - 6, min(tw - 6, y - 80))
                c.setFillColor(MUT); c.setFont("Helvetica", 8); c.drawCentredString(tx + (tw - 6) / 2, 48, lbl)
        c.showPage(); n += 1

    # ---------- detail pages
    page(c, "Detail - paddle drive & motor cradle", "Why the cradle: the GA25/JGA25 output shaft can be off-centre from the motor body", n)
    image(c, imgs["drive_close"], 20, 60, W * 0.48, H - 130)
    image(c, pr["cradle"], W * 0.5, H * 0.42, W * 0.24, H * 0.45)
    image(c, pr["cap"], W * 0.75, H * 0.42, W * 0.22, H * 0.45)
    c.setFillColor(MUT); c.setFont("Helvetica", 9)
    c.drawCentredString(W * 0.62, H * 0.42, "06 motor cradle (x4)"); c.drawCentredString(W * 0.86, H * 0.42, "06b cradle cap (x4)")
    text_block(c, W * 0.5 + 10, H * 0.36, [
        "- The mount / ramp plate has a 25.6 mm hole for the motor BODY + 4 x M3 on a 30 mm square.",
        "- The motor slides into the cradle sleeve and is clamped by 2 x M3 (nut traps on one ear).",
        "- Shaft position doesn't matter: the wheel / roller just follows the shaft.",
        "- Gearbox face flush with the far side of the plate = full 12 mm of shaft for the hub.",
        "! Old 'motor hood' + 2-hole face mount are replaced by this - reprint parts 05 and 06.",
    ], size=10, lead=15, width=W * 0.46)
    c.showPage(); n += 1

    page(c, "Detail - electronics tube layout", "Side A: motor drivers   |   Side B: battery, ESP32, buck converter", n)
    image(c, imgs["elec_close"], 20, 50, W * 0.45, H - 120)
    card(c, W * 0.48, 40, W * 0.52 - 30, H - 110)
    text_block(c, W * 0.48 + 14, H - 96, [
        "# Inside the tube (bottom -> top)",
        "- Base: 4 PG7 glands = left motor, right motor, ramp (4-core), sensor (4-core).",
        "- Side B bottom: battery 65 x 55 x 38, velcro strap through the 2 slots.",
        "- Side B middle: ESP32 (components toward the plate, pins out), foam tape + zip tie.",
        "- Side B top: LM2596 buck, set to 5.0 V BEFORE connecting the ESP32.",
        "- Side A: L298N #1 (low) = paddles, L298N #2 (high) = ramp.",
        "- Cap: power switch, DC charge jack, status LED.",
        "# Cable notches",
        "- Run wires around the plate edges through the 4 half-round notches.",
        "- Pull the whole sled out by the slot at the top.",
        "! Charge with a 12.6 V 3S charger through the DC jack - switch OFF while charging.",
    ], size=10, lead=15, width=W * 0.52 - 58)
    c.showPage(); n += 1

    # ---------- wiring
    page(c, "Wiring", "Common ground everywhere. 5 V for the ESP32 comes from the LM2596, not from the L298N.", n)
    card(c, 30, 40, W * 0.5 - 40, H - 110)
    table(c, 44, H - 100, ["ESP32", "Goes to", "Function"], [
        ("GPIO25", "L298N#1 ENA (jumper off)", "left paddle PWM"), ("GPIO26 / 27", "L298N#1 IN1 / IN2", "left direction"),
        ("GPIO33", "L298N#1 ENB (jumper off)", "right paddle PWM"), ("GPIO32 / 13", "L298N#1 IN3 / IN4", "right direction"),
        ("GPIO19", "L298N#2 ENA", "ramp A PWM"), ("GPIO18 / 23", "L298N#2 IN1 / IN2", "ramp A direction"),
        ("GPIO21", "L298N#2 ENB", "ramp B PWM"), ("GPIO22 / 4", "L298N#2 IN3 / IN4", "ramp B direction"),
        ("GPIO16", "HC-SR04 TRIG", ""), ("GPIO17", "HC-SR04 ECHO via 1k/2k", "5V -> 3.3V"),
        ("GPIO34", "battery 100k/22k divider", "voltage"), ("GPIO2", "330R -> LED -> GND", "status"),
        ("VIN / GND", "LM2596 5.0 V out", "power"),
    ], [70, 150, 110], size=9, lead=15.5)
    card(c, W * 0.5, 40, W * 0.5 - 30, H - 110)
    c.setFont("Courier", 7.6); c.setFillColor(TXT)
    tree = ["BATTERY 3S + --[5A FUSE]--[SWITCH]--+--> L298N #1 +12V",
            "                                    +--> L298N #2 +12V",
            "                                    +--> LM2596 IN -> 5.0V -> ESP32 VIN",
            "                                    |                      -> HC-SR04 VCC",
            "                                    +--> 100k --+-- 22k --> GND",
            "                                                +--> GPIO34",
            "BATTERY -  ---> COMMON GND (both L298N, LM2596, ESP32)",
            "DC jack ----> battery +/- (before the switch)", "",
            "L298N #1  OUT1/2 -> LEFT paddle motor",
            "          OUT3/4 -> RIGHT paddle motor",
            "L298N #2  OUT1/2 -> ramp motor A (port)",
            "          OUT3/4 -> ramp motor B (starboard)"]
    yy = H - 100
    for t in tree:
        c.drawString(W * 0.5 + 14, yy, t); yy -= 12.5
    text_block(c, W * 0.5 + 14, yy - 10, [
        "! Keep the L298N 5V-EN jumper ON, but never join its 5V pin to the buck output.",
        "- Wrong motor direction? Flip INVERT_* in config.h instead of re-wiring.",
        "- LED: solid = phone connected, slow blink = waiting, fast blink = bin full / low battery.",
    ], size=9.4, lead=13.5, width=W * 0.5 - 58)
    c.showPage(); n += 1

    # ---------- final page
    page(c, "First power-up & water test", "Do this in a bathtub or pool before the river", n)
    image(c, imgs["stern"], W * 0.45, 60, W * 0.55 - 20, H - 130)
    text_block(c, 40, H - 100, [
        "# Bench",
        "1. Buck converter set to 5.0 V with a multimeter, THEN connect the ESP32.",
        "2. Upload firmware/RiverCleanerBoat (board: ESP32 Dev Module).",
        "3. Phone -> Wi-Fi 'RiverCleaner' (pass cleanriver) -> http://192.168.4.1",
        "4. Wheels off the ground: check forward = both paddles push water BACK.",
        "5. Collect = belt top run moves UP the ramp. Fix with INVERT_* if not.",
        "6. Empty basket: note the 'sensor xx cm' value -> BIN_EMPTY_CM.",
        "# Water",
        "7. Cap OFF first float: check it sits level, waterline ~ pipe centre.",
        "8. Paddles should dip ~30 mm. Too deep -> spacers above the mounts.",
        "9. Cap ON, 5 min run, open and check for water inside.",
        "10. Throw in bottle caps / leaves and drive slowly at them with the ramp running.",
        "# Safety built into the firmware",
        "- Phone link lost for 0.7 s -> everything stops.",
        "- Bin >= 90 % -> ramp stops (override switch on the page).",
        "- < 10.8 V -> half speed,  < 9.9 V -> motors off.",
    ], size=10.2, lead=15, width=W * 0.42)
    c.showPage()
    c.save()
    print("saved", out)


if __name__ == "__main__":
    main()
