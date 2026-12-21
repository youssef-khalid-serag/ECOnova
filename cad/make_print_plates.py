"""Lays every printed part flat in print orientation, packs them onto build plates,
writes plates/plate_N.stl + a preview, and estimates filament weight & cost.

    python make_print_plates.py            (220 x 220 bed, 4 EGP / g)
    python make_print_plates.py 256 4      (bed size, price per gram)
"""
import os
import sys
import math
import numpy as np
import trimesh
import rectpack
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

HERE = os.path.dirname(os.path.abspath(__file__))
STL = os.path.join(HERE, "stl")
OUT = os.path.join(HERE, "plates")
os.makedirs(OUT, exist_ok=True)

BED = float(sys.argv[1]) if len(sys.argv) > 1 else 220.0
PRICE = float(sys.argv[2]) if len(sys.argv) > 2 else 4.0
MARGIN, GAP, MAX_Z = 5.0, 6.0, 250.0

# slicer-like weight estimate (PETG)
DENSITY = 1.27          # g/cm3
SHELL = 1.3             # mm: 3-4 walls / top-bottom layers
INFILL = float(sys.argv[3]) if len(sys.argv) > 3 else 0.25
WASTE = 1.07            # +7 % brim, purge, failed first layers

# file, qty, rotation to lay it flat: list of (axis, degrees)
PARTS = [
    ("01_tube_base", 1, []),
    ("02_tube_cap", 1, []),
    ("03_electronics_sled", 1, []),
    ("04_paddle_wheel_x2", 2, [("x", 180)]),
    ("05_paddle_motor_mount_x2", 2, [("x", -90)]),
    ("06_motor_cradle_x4", 4, []),
    ("06b_motor_cradle_cap_x4", 4, []),
    ("07_top_roller_half_A", 1, []),
    ("08_top_roller_half_B", 1, []),
    ("09_bottom_roller_half_A", 1, []),
    ("10_bottom_roller_half_B", 1, []),
    ("11_pontoon_saddle_x4", 4, [("x", 90)]),
    ("12_corner_bracket_x2", 2, []),
    ("13_sensor_bracket", 1, [("x", -90)]),
    ("14_sensor_lid", 1, []),
]
AX = {"x": [1, 0, 0], "y": [0, 1, 0], "z": [0, 0, 1]}


def load_flat(name, rots):
    m = trimesh.load(os.path.join(STL, name + ".stl"))
    for a, d in rots:
        m.apply_transform(trimesh.transformations.rotation_matrix(math.radians(d), AX[a]))
    # try 0/90 deg about Z and keep the smaller footprint orientation
    m.apply_translation(-m.bounds[0])
    return m


def grams(m):
    v = m.volume / 1000.0                       # cm3
    shell = min(v, m.area * SHELL / 1000.0)
    return (shell + (v - shell) * INFILL) * DENSITY * WASTE


def main():
    items, rects = [], []
    for name, qty, rots in PARTS:
        m = load_flat(name, rots)
        ext = m.extents
        assert ext[2] <= MAX_Z, f"{name} too tall"
        if max(ext[0], ext[1]) > BED - 2 * MARGIN:
            raise SystemExit(f"{name} ({ext[0]:.0f}x{ext[1]:.0f}) does not fit a {BED:.0f} bed")
        for i in range(qty):
            items.append((name, m))
            rects.append((ext[0] + GAP, ext[1] + GAP, len(items) - 1))

    best = None
    for algo in (rectpack.MaxRectsBssf, rectpack.MaxRectsBaf, rectpack.MaxRectsBlsf, rectpack.GuillotineBssfSas, rectpack.SkylineMwf):
        for srt in (rectpack.SORT_AREA, rectpack.SORT_PERI, rectpack.SORT_LSIDE, rectpack.SORT_SSIDE, rectpack.SORT_DIFF):
            pk = rectpack.newPacker(mode=rectpack.PackingMode.Offline, bin_algo=rectpack.PackingBin.BFF,
                                    rotation=True, pack_algo=algo, sort_algo=srt)
            for w, h, rid in rects:
                pk.add_rect(w, h, rid)
            pk.add_bin(BED - 2 * MARGIN + GAP, BED - 2 * MARGIN + GAP, count=float("inf"))
            pk.pack()
            if len(pk.rect_list()) == len(rects) and (best is None or len(pk) < len(best)):
                best = pk
    packer = best

    plates = {}
    for b, x, y, w, h, rid in packer.rect_list():
        name, m = items[rid]
        mm = m.copy()
        ext = mm.extents
        rotated = abs((w - GAP) - ext[0]) > 0.5
        if rotated:
            mm.apply_transform(trimesh.transformations.rotation_matrix(math.pi / 2, [0, 0, 1]))
            mm.apply_translation(-mm.bounds[0])
        mm.apply_translation([MARGIN + x, MARGIN + y, 0])
        plates.setdefault(b, []).append((name, mm))

    report = []
    total_g = 0.0
    fig_n = len(plates)
    cols = min(3, fig_n)
    rows = math.ceil(fig_n / cols)
    fig, axs = plt.subplots(rows, cols, figsize=(6 * cols, 6.4 * rows), facecolor="#0d1117", squeeze=False)
    colors = ["#58a6ff", "#f0883e", "#3fb950", "#a371f7", "#ffa657", "#ff7b72", "#79c0ff", "#7ee787", "#d2a8ff"]
    for pi, (b, parts) in enumerate(sorted(plates.items())):
        mesh = trimesh.util.concatenate([m for _, m in parts])
        path = os.path.join(OUT, f"plate_{pi + 1}.stl")
        mesh.export(path)
        g = sum(grams(m) for _, m in parts)
        total_g += g
        hmax = max(m.bounds[1][2] for _, m in parts)
        names = {}
        for n, _ in parts:
            names[n] = names.get(n, 0) + 1
        report.append((pi + 1, g, hmax, names))
        ax = axs[pi // cols][pi % cols]
        ax.set_facecolor("#0d1117")
        ax.add_patch(plt.Rectangle((0, 0), BED, BED, fill=False, ec="#30363d", lw=2))
        for k, (n, m) in enumerate(parts):
            sec = m.section(plane_origin=[0, 0, 0.3], plane_normal=[0, 0, 1])
            col = colors[k % len(colors)]
            if sec is not None:
                for ent in sec.discrete:
                    ax.fill(ent[:, 0], ent[:, 1], color=col, alpha=0.55)
                    ax.plot(ent[:, 0], ent[:, 1], color=col, lw=0.8)
            cx, cy = m.bounds[:, :2].mean(0)
            ax.text(cx, cy, n.split("_", 1)[0], color="white", fontsize=9, ha="center", va="center", weight="bold")
        ax.set_xlim(-5, BED + 5); ax.set_ylim(-5, BED + 5); ax.set_aspect("equal"); ax.axis("off")
        ax.set_title(f"Plate {pi + 1}  -  {g:.0f} g  -  {g * PRICE:.0f} EGP  -  max height {hmax:.0f} mm",
                     color="#e6edf3", fontsize=12)
    for k in range(fig_n, rows * cols):
        axs[k // cols][k % cols].axis("off")
    fig.suptitle(f"Print plates ({BED:.0f} x {BED:.0f} bed)  -  total {total_g:.0f} g  =  {total_g * PRICE:.0f} EGP @ {PRICE:g} EGP/g",
                 color="#e6edf3", fontsize=15)
    plt.tight_layout()
    fig.savefig(os.path.join(OUT, "plates_preview.png"), facecolor="#0d1117", dpi=110)

    # per-part table
    lines = ["# Print plates & cost", "",
             f"Bed {BED:.0f} x {BED:.0f} mm, PETG, 0.2 mm layers, 4 walls, {int(INFILL * 100)} % infill, +7 % waste.",
             f"Price: {PRICE:g} EGP / gram.", "", "## Plates", "",
             "| Plate | Parts | Weight | Cost | Tallest part |", "|---|---|---|---|---|"]
    for p, g, h, names in report:
        lines.append(f"| plate_{p}.stl | " + ", ".join(f"{n} x{c}" for n, c in names.items()) + f" | {g:.0f} g | {g * PRICE:.0f} EGP | {h:.0f} mm |")
    lines += [f"| **Total** | | **{total_g:.0f} g** | **{total_g * PRICE:.0f} EGP** | |", "", "## Per part", "",
              "| Part | Qty | g each | g total | EGP |", "|---|---|---|---|---|"]
    for name, qty, rots in PARTS:
        g = grams(load_flat(name, rots))
        lines.append(f"| {name} | {qty} | {g:.0f} | {g * qty:.0f} | {g * qty * PRICE:.0f} |")
    open(os.path.join(OUT, "PRINT_COST.md"), "w").write("\n".join(lines) + "\n")
    print("\n".join(lines))


if __name__ == "__main__":
    main()
