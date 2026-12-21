"""Renders docs/assembly.png, docs/parts.png and docs/laser_cut.png (needs cadquery, matplotlib, numpy)."""
import os
import math
import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from mpl_toolkits.mplot3d.art3d import Poly3DCollection
import cadquery as cq
import river_boat_cad as B

DOCS = os.path.join(os.path.dirname(B.HERE), "docs")
os.makedirs(DOCS, exist_ok=True)
BG = "#0d1117"
LIGHT = np.array([0.4, -0.5, 0.75]); LIGHT /= np.linalg.norm(LIGHT)


def tris(wp, tol=0.6):
    shape = wp.val() if isinstance(wp, cq.Workplane) else wp
    if isinstance(wp, cq.Workplane) and len(wp.vals()) > 1:
        shape = cq.Compound.makeCompound(wp.vals())
    v, f = shape.tessellate(tol, 0.5)
    v = np.array([[p.x, p.y, p.z] for p in v])
    return v[np.array(f)]


def place(t, rot=None, move=(0, 0, 0)):
    t = t.copy()
    if rot:
        for axis, deg in rot:
            a = math.radians(deg); c, s = math.cos(a), math.sin(a)
            R = {"x": [[1, 0, 0], [0, c, -s], [0, s, c]],
                 "y": [[c, 0, s], [0, 1, 0], [-s, 0, c]],
                 "z": [[c, -s, 0], [s, c, 0], [0, 0, 1]]}[axis]
            t = t @ np.array(R).T
    return t + np.array(move)


def shade(t, color, alpha=1.0):
    n = np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0])
    n /= (np.linalg.norm(n, axis=1)[:, None] + 1e-9)
    k = 0.35 + 0.65 * np.abs(n @ LIGHT)
    rgb = np.array(matplotlib.colors.to_rgb(color))
    return [(*(rgb * kk).clip(0, 1), alpha) for kk in k]


def draw(ax, items):
    allt, cols = [], []
    for t, c, a in items:
        allt.append(t); cols += shade(t, c, a)
    allt = np.concatenate(allt)
    pc = Poly3DCollection(allt, facecolors=cols, edgecolors="none")
    ax.add_collection3d(pc)
    return allt


def style(ax, pts, elev=24, azim=-58, zoom=1.0):
    mn, mx = pts.reshape(-1, 3).min(0), pts.reshape(-1, 3).max(0)
    ext = np.maximum(mx - mn, 1e-3)
    ax.set_xlim(mn[0], mx[0]); ax.set_ylim(mn[1], mx[1]); ax.set_zlim(mn[2], mx[2])
    ax.set_box_aspect(tuple(ext), zoom=zoom); ax.set_proj_type("ortho")
    ax.view_init(elev, azim); ax.set_axis_off()
    ax.set_facecolor(BG)


def cylinder_along(p0, p1, r, n=28):
    p0, p1 = np.array(p0, float), np.array(p1, float)
    d = p1 - p0; L = np.linalg.norm(d); d /= L
    a = np.array([1, 0, 0]) if abs(d[0]) < 0.9 else np.array([0, 1, 0])
    u = np.cross(d, a); u /= np.linalg.norm(u); v = np.cross(d, u)
    ang = np.linspace(0, 2 * np.pi, n, endpoint=False)
    ring = np.array([u * math.cos(t) + v * math.sin(t) for t in ang]) * r
    out = []
    for i in range(n):
        j = (i + 1) % n
        q = [p0 + ring[i], p0 + ring[j], p1 + ring[j], p1 + ring[i]]
        out += [[q[0], q[1], q[2]], [q[0], q[2], q[3]]]
        out += [[p0, p0 + ring[j], p0 + ring[i]], [p1, p1 + ring[i], p1 + ring[j]]]
    return np.array(out)


def boxt(x0, x1, y0, y1, z0, z1):
    return tris(B.box(x0, x1, y0, y1, z0, z1), 1)


def build_items():
    items = []
    G = ["hull"]

    def add(x):
        items.append((G[0],) + x)

    DZ = B.DECK_Z
    DT = DZ + B.DECK_T
    G[0] = "hull"
    for s in (-1, 1):
        add((cylinder_along((0, s * B.PONTOON_Y, B.PONTOON_D / 2), (B.PONTOON_L, s * B.PONTOON_Y, B.PONTOON_D / 2), B.PONTOON_D / 2, 40), "#e8e8e8", 1))
    add((place(tris(B.deck_profile(), 1), move=(0, 0, DZ)), "#3a4250", 1))
    G[0] = "ramp"
    cradle = tris(B.motor_cradle(), 1)
    rp = tris(B.ramp_side_plate(), 1)
    for s in (-1, 1):
        t = place(rp, [("x", 90)])
        yoff = B.RAMP_INNER_W / 2 + B.RAMP_PLATE_T if s > 0 else -B.RAMP_INNER_W / 2
        add((place(t, move=(0, yoff, 0)), "#58a6ff", 0.85))
    w2 = B.RAMP_INNER_W / 2 - 2
    add((cylinder_along((B.RT[0], -w2, B.RT[1]), (B.RT[0], w2, B.RT[1]), B.TOP_ROLLER_D / 2), "#f0883e", 1))
    add((cylinder_along((B.RB[0], -w2, B.RB[1]), (B.RB[0], w2, B.RB[1]), B.BOT_ROLLER_D / 2), "#f0883e", 1))
    # belt (top run + return run) with cleats
    ux, uz = B.RT[0] - B.RB[0], B.RT[1] - B.RB[1]; L = math.hypot(ux, uz); ux, uz = ux / L, uz / L
    nx, nz = -uz, ux
    for off in (B.TOP_ROLLER_D / 2 * 0.9, -B.TOP_ROLLER_D / 2 * 0.9):
        a = (B.RB[0] + nx * off, B.RB[1] + nz * off); b = (B.RT[0] + nx * off, B.RT[1] + nz * off)
        q = np.array([[a[0], -w2, a[1]], [b[0], -w2, b[1]], [b[0], w2, b[1]], [a[0], w2, a[1]]])
        add((np.array([[q[0], q[1], q[2]], [q[0], q[2], q[3]]]), "#2d333b", 1))
    for f in np.linspace(0.08, 0.92, 7):
        px, pz = B.RB[0] + (B.RT[0] - B.RB[0]) * f + nx * 18, B.RB[1] + (B.RT[1] - B.RB[1]) * f + nz * 18
        add((cylinder_along((px, -w2, pz), (px + nx * 14, w2, pz + nz * 14), 1.5, 6), "#7ee787", 1))
    # ramp motors
    for s in (-1, 1):
        y0 = s * (B.RAMP_INNER_W / 2 + B.RAMP_PLATE_T)
        yi = s * B.RAMP_INNER_W / 2
        add((cylinder_along((B.RT[0], yi, B.RT[1]), (B.RT[0], yi + s * 52, B.RT[1]), 12.4), "#c9d1d9", 1))
        add((place(cradle, [("z", 180 if s > 0 else 0), ("x", -90 * s)], (B.RT[0], y0, B.RT[1])), "#8b949e", 1))
    G[0] = "bin"
    x0, x1, h = B.BIN_X0, B.BIN_X1, B.BIN_W / 2
    for t in [boxt(x0, x1, -h, h, DT, DT + 3), boxt(x0, x0 + 3, -h, h, DT, DT + B.BIN_H),
              boxt(x1 - 3, x1, -h, h, DT, DT + B.BIN_H), boxt(x0, x1, -h, -h + 3, DT, DT + B.BIN_H),
              boxt(x0, x1, h - 3, h, DT, DT + B.BIN_H)]:
        add((t, "#238636", 0.9))
    # trash bits
    rng = np.random.default_rng(3)
    for _ in range(10):
        cx, cy = rng.uniform(x0 + 30, x1 - 30), rng.uniform(-h + 30, h - 30)
        add((boxt(cx - 12, cx + 12, cy - 8, cy + 8, DT + 3, DT + 3 + rng.uniform(10, 40)), rng.choice(["#d29922", "#a371f7", "#ff7b72"]), 1))
    # sensor bracket on rear rim
    add((place(tris(B.sensor_bracket(), 1), move=(x1 - B.RIM_T, 0, DT + B.BIN_H)), "#a371f7", 1))
    G[0] = "elec"
    zb = DT
    add((place(tris(B.cylinder_base(), 1), move=(B.CYL_X, 0, zb)), "#30363d", 1))
    add((place(tris(B.electronics_sled(), 1), move=(B.CYL_X, 0, zb + 20)), "#f0883e", 1))
    add((boxt(B.CYL_X - 40.5, B.CYL_X - 2.5, -27.5, 27.5, zb + 25, zb + 90), "#1f6feb", 1))       # battery
    for zc in (45, 100):
        add((boxt(B.CYL_X + 8.5, B.CYL_X + 35, -21.5, 21.5, zb + 20 + zc - 21.5, zb + 20 + zc + 21.5), "#da3633", 1))
    add((boxt(B.CYL_X - 15, B.CYL_X - 2.5, -24, 24, zb + 102, zb + 128), "#3fb950", 1))     # ESP32
    tube = cylinder_along((B.CYL_X, 0, zb + 6), (B.CYL_X, 0, zb + 6 + B.TUBE_LEN), B.TUBE_OD / 2, 48)
    add((tube, "#9ecbff", 0.18))
    add((place(tris(B.cylinder_cap(), 1), [("x", 180)], (B.CYL_X, 0, zb + 6 + B.TUBE_LEN + 5)), "#30363d", 1))
    G[0] = "drive"
    cr2 = tris(B.motor_cradle(), 1)
    pw = tris(B.paddle_wheel(), 1)
    mm = tris(B.paddle_motor_mount(), 1)
    inner = B.WHEEL_Y - B.WHEEL_W / 2
    for s in (-1, 1):
        add((place(pw, [("x", -90 * s)], (B.WHEEL_X, s * inner, B.AXIS_Z)), "#ffa657", 1))
        add((place(mm, [("z", 0 if s > 0 else 180)], (B.WHEEL_X, s * (inner - 10), DZ)), "#8b949e", 1))
        add((cylinder_along((B.WHEEL_X, s * (inner - 10), B.AXIS_Z), (B.WHEEL_X, s * (inner - 62), B.AXIS_Z), 12.4), "#c9d1d9", 1))
        add((place(cr2, [("z", 180 if s > 0 else 0), ("x", 90 * s)], (B.WHEEL_X, s * (inner - 15), B.AXIS_Z)), "#8b949e", 1))
    return items


def water_tris():
    wx = np.array([[-40, -270, B.WATERLINE_Z], [B.DECK_X1 + 30, -270, B.WATERLINE_Z], [B.DECK_X1 + 30, 270, B.WATERLINE_Z], [-40, 270, B.WATERLINE_Z]])
    return np.array([[wx[0], wx[1], wx[2]], [wx[0], wx[2], wx[3]]])


def assembly():
    items = [(t, c, a) for g, t, c, a in build_items()]
    water = water_tris()

    boat = np.concatenate([t for t, _, _ in items])
    fig = plt.figure(figsize=(16, 13), dpi=120, facecolor=BG)
    views = [(26, -130, "3/4 bow view", [0.0, 0.42, 0.55, 0.52]), (28, -40, "3/4 stern view", [0.45, 0.42, 0.55, 0.52]),
             (0, -90, "side view (starboard)  -  blue plane = waterline", [0.0, 0.0, 0.55, 0.42]), (90, -90, "top view", [0.5, 0.0, 0.5, 0.42])]
    for el, az, title, rect in views:
        ax = fig.add_axes(rect, projection="3d", facecolor=BG)
        draw(ax, items + ([(water, "#0b3d63", 0.35)] if el > 0 and el < 90 else []))
        if el == 0:
            ax.plot([-40, B.DECK_X1 + 30], [0, 0], [B.WATERLINE_Z] * 2, color="#1f6feb", lw=2)
        style(ax, boat, el, az, zoom=1.1)
        ax.set_title(title, color="#c9d1d9", fontsize=12, y=0.92)
    fig.suptitle("River Cleaner Boat (70 cm)  |  twin-PVC catamaran  -  conveyor ramp  -  paddle-wheel drive  -  acrylic electronics tube",
                 color="#e6edf3", fontsize=15, y=0.985)
    fig.savefig(os.path.join(DOCS, "assembly.png"), facecolor=BG)
    plt.close(fig)
    dimensions(items, boat)


def dimensions(items, boat):
    from matplotlib.collections import PolyCollection
    mn, mx = boat.reshape(-1, 3).min(0), boat.reshape(-1, 3).max(0)
    fig, axs = plt.subplots(1, 2, figsize=(18, 8), dpi=120, facecolor=BG, gridspec_kw={"width_ratios": [1, 1]})
    for ax, (a, b, depth, title) in zip(axs, [(0, 2, 1, "SIDE"), (0, 1, 2, "TOP")]):
        polys, cols, keys = [], [], []
        for t, c, al in items:
            if al < 0.3: continue
            cs = shade(t, c, 1)
            for tri, col in zip(t, cs):
                polys.append(tri[:, [a, b]]); cols.append(col)
                keys.append(tri[:, depth].mean() if depth == 2 else -tri[:, depth].mean())
        order = np.argsort(keys)
        ax.add_collection(PolyCollection([polys[i] for i in order], facecolors=[cols[i] for i in order], edgecolors="none"))
        ax.set_facecolor(BG); ax.set_aspect("equal"); ax.set_axis_off()
        lo, hi = mn[[a, b]], mx[[a, b]]
        ax.set_xlim(lo[0] - 90, hi[0] + 120); ax.set_ylim(lo[1] - 110, hi[1] + 60)
        def dim(p0, p1, off, vertical=False):
            if vertical:
                x = off; ax.annotate("", (x, p0), (x, p1), arrowprops=dict(arrowstyle="<->", color="#e3b341", lw=1.6))
                ax.text(x + 12, (p0 + p1) / 2, f"{p1 - p0:.0f} mm", color="#e3b341", fontsize=13, va="center", rotation=90)
            else:
                y = off; ax.annotate("", (p0, y), (p1, y), arrowprops=dict(arrowstyle="<->", color="#e3b341", lw=1.6))
                ax.text((p0 + p1) / 2, y - 30, f"{p1 - p0:.0f} mm", color="#e3b341", fontsize=13, ha="center", va="top")
        dim(lo[0], hi[0], lo[1] - 40)
        dim(lo[1], hi[1], hi[0] + 45, True)
        if title == "SIDE":
            ax.plot([lo[0] - 60, hi[0] + 60], [B.WATERLINE_Z] * 2, color="#1f6feb", lw=2, ls="--")
            ax.text(lo[0] - 60, B.WATERLINE_Z + 22, f"waterline (draft {B.WATERLINE_Z:.0f} mm)", color="#58a6ff", fontsize=11)
        ax.set_title(f"{title} VIEW", color="#e6edf3", fontsize=15)
    fig.suptitle(f"River Cleaner Boat - overall {mx[0]-mn[0]:.0f} x {mx[1]-mn[1]:.0f} x {mx[2]-mn[2]:.0f} mm (L x W x H)", color="#e6edf3", fontsize=17)
    plt.tight_layout()
    fig.savefig(os.path.join(DOCS, "dimensions.png"), facecolor=BG)
    plt.close(fig)
    print("overall", (mx - mn).round(), "min", mn.round(), "max", mx.round())


def parts_sheet():
    names = [("Tube base", B.cylinder_base(), "#58a6ff"), ("Tube cap", B.cylinder_cap(), "#58a6ff"),
             ("Electronics sled", B.electronics_sled(), "#f0883e"), ("Paddle wheel x2", B.paddle_wheel(), "#ffa657"),
             ("Paddle motor mount x2", B.paddle_motor_mount(), "#8b949e"), ("Motor cradle x4 (+cap)", B.motor_cradle(), "#8b949e"),
             ("Top roller A/B", B.top_roller_half(True), "#f0883e"), ("Bottom roller A/B", B.bottom_roller_half(True), "#f0883e"),
             ("Pontoon saddle x4", B.pontoon_saddle(), "#7ee787"), ("Corner bracket x2", B.corner_bracket(), "#7ee787"),
             ("Sensor bracket", B.sensor_bracket(), "#a371f7"), ("Sensor lid", B.sensor_lid(), "#a371f7")]
    fig = plt.figure(figsize=(16, 12), dpi=110, facecolor=BG)
    for i, (n, wp, c) in enumerate(names):
        ax = fig.add_subplot(3, 4, i + 1, projection="3d", facecolor=BG)
        pts = draw(ax, [(tris(wp, 0.3), c, 1)])
        style(ax, pts, 28, -50)
        ax.set_title(n, color="#e6edf3", fontsize=12)
    plt.subplots_adjust(0, 0, 1, 0.97, 0, 0.05)
    fig.savefig(os.path.join(DOCS, "parts.png"), facecolor=BG)
    plt.close(fig)


def laser_sheet():
    import ezdxf
    from ezdxf.addons.drawing import matplotlib as dm
    fig, axs = plt.subplots(1, 2, figsize=(16, 7), dpi=110, facecolor=BG, gridspec_kw={"width_ratios": [1.25, 1]})
    for ax, f, t in zip(axs, ["deck_plate_5mm", "ramp_side_plate_5mm_x2"], ["Deck plate (5 mm) - boat X/Y, mm", "Ramp side plate x2 (5 mm) - boat X/Z, mm"]):
        doc = ezdxf.readfile(os.path.join(B.DXF, f + ".dxf"))
        ax.set_facecolor(BG)
        for e in doc.modelspace():
            if e.dxftype() == "LINE":
                ax.plot([e.dxf.start.x, e.dxf.end.x], [e.dxf.start.y, e.dxf.end.y], color="#58a6ff", lw=1.2)
            elif e.dxftype() == "CIRCLE":
                ax.add_patch(plt.Circle((e.dxf.center.x, e.dxf.center.y), e.dxf.radius, fill=False, color="#f0883e", lw=1.2))
            elif e.dxftype() == "ARC":
                a = np.radians(np.linspace(e.dxf.start_angle, e.dxf.end_angle if e.dxf.end_angle > e.dxf.start_angle else e.dxf.end_angle + 360, 30))
                ax.plot(e.dxf.center.x + e.dxf.radius * np.cos(a), e.dxf.center.y + e.dxf.radius * np.sin(a), color="#58a6ff", lw=1.2)
        ax.set_aspect("equal"); ax.autoscale()
        ax.tick_params(colors="#8b949e"); [s.set_color("#30363d") for s in ax.spines.values()]
        ax.grid(color="#21262d"); ax.set_title(t, color="#e6edf3")
    plt.tight_layout()
    fig.savefig(os.path.join(DOCS, "laser_cut.png"), facecolor=BG)
    plt.close(fig)


if __name__ == "__main__":
    assembly(); print("assembly.png")
    parts_sheet(); print("parts.png")
    laser_sheet(); print("laser_cut.png")
