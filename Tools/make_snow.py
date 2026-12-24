"""
Builds Level 2, the frozen pass, as binary glTF (plain python3, no engine needed):

  SnowSource/Snow_<Piece>.glb, Ice_*.glb, FX_*.glb

Same conventions as Tools/make_temple.py (whose Mesh and shape helpers this reuses): world coordinates in cm, Z up,
X toward the shrine, the arena floor's top at Z = 5, one material slot per surface (the game gives each slot its
material by name). One difference: vertex colours have an alpha here, and the level 2 materials read it as how much
snow may lie on that spot (1: as much as the surface's slope allows, 0: bare). The RGB still tints the surface.

The terrace keeps Level 1's footprint (x -3300..4500, y -2000..2000), so the game also reuses Temple_Walls (the
dry-stone walls under its edge), Temple_Land, Temple_Forest and Temple_Mountains, dressed in snow.

Composition, seen from the game camera (which looks along +X): the small shrine straight ahead up a short flight of
stairs, a torii half-buried in the snow on the approach; behind and right of it a cliff with a frozen waterfall;
a lower cliff wall all down the right (+Y) side; to the left (-Y) the open valley, its cloud, the far peaks and
the moon.

Run:  python3 Tools/make_snow.py   then import with Tools/import_snow.py.
"""

import json
import math
import os
import random
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_temple as T  # noqa: E402
from make_temple import (add, sub, scale, dot, cross, length, norm, mix, clamp, smooth, tint, fbm, ridged,  # noqa: E402
                         chamfer_box, box, lathe, tube, stone_tone)

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "SnowSource")

FLOOR = 5.0
HALF = 1400.0
KERB_OUT = HALF + 44.0
TX0, TX1, TY = -3300.0, 4500.0, 2000.0     # the terrace (Level 1's footprint)
GATE_HALF = 175.0                            # the opening in the kerb on the +X side, toward the stairs
STAIRS_X0, STAIRS_X1, STAIRS_HALF = 2250.0, 2650.0, 300.0
PODIUM = (2650.0, 4150.0, 1000.0)           # x0, x1, half width
PODIUM_TOP = FLOOR + 150.0
HALL = (2950.0, 3850.0, 650.0)              # x0, x1, half width of the hall's walls
DECK_TOP = PODIUM_TOP + 40.0
EAVE_Z = DECK_TOP + 360.0                    # top of the walls: the roof (placed by the game) starts here
BRAZIERS = [(2130.0, -440.0), (2130.0, 440.0)]
RIGHT_WALL_Y = 2750.0                        # the right-hand cliff wall's foot (was 2150 before the Megascans rocks)


class SnowMesh(T.Mesh):
    """make_temple's Mesh, written with RGBA vertex colours (alpha: where snow may lie) to SnowSource."""

    def write(self):
        os.makedirs(OUT, exist_ok=True)
        path = os.path.join(OUT, self.name + ".glb")
        binary = bytearray()
        accessors, views, primitives, materials = [], [], [], []

        def add_view(data, target):
            while len(binary) % 4:
                binary.append(0)
            views.append({"buffer": 0, "byteOffset": len(binary), "byteLength": len(data), "target": target})
            binary.extend(data)
            return len(views) - 1

        for material, tris in self.groups.items():
            if not tris:
                continue
            index = {}
            positions, normals, colors, indices, uvs = [], [], [], [], []
            for (a, b, c), (na, nb, nc), (ca, cb, cc) in tris:
                fn = cross(sub(b, a), sub(c, a))
                ax, ay, az = abs(fn[0]), abs(fn[1]), abs(fn[2])
                for p, n, col in ((a, na, ca), (c, nc, cc), (b, nb, cb)):
                    if az >= ax and az >= ay:
                        uv = (p[0] / 100.0, p[1] / 100.0)
                    elif ax >= ay:
                        uv = (p[1] / 100.0, -p[2] / 100.0)
                    else:
                        uv = (p[0] / 100.0, -p[2] / 100.0)
                    alpha = col[3] if len(col) > 3 else 1.0
                    key = (round(p[0], 2), round(p[1], 2), round(p[2], 2), round(n[0], 3), round(n[1], 3), round(n[2], 3),
                           round(col[0], 3), round(col[1], 3), round(col[2], 3), round(alpha, 3), round(uv[0], 4), round(uv[1], 4))
                    i = index.get(key)
                    if i is None:
                        i = len(positions)
                        index[key] = i
                        positions.append((p[0] / 100.0, p[2] / 100.0, p[1] / 100.0))
                        normals.append(norm((n[0], n[2], n[1])))
                        colors.append((clamp(col[0], 0, 1), clamp(col[1], 0, 1), clamp(col[2], 0, 1), clamp(alpha, 0, 1)))
                        uvs.append(uv)
                    indices.append(i)
            materials.append({"name": material, "pbrMetallicRoughness": {"baseColorFactor": [1, 1, 1, 1]}})
            pos_bytes = struct.pack("<%df" % (3 * len(positions)), *[v for p in positions for v in p])
            nrm_bytes = struct.pack("<%df" % (3 * len(normals)), *[v for p in normals for v in p])
            col_bytes = struct.pack("<%df" % (4 * len(colors)), *[v for p in colors for v in p])
            uv_bytes = struct.pack("<%df" % (2 * len(uvs)), *[v for p in uvs for v in p])
            idx_bytes = struct.pack("<%dI" % len(indices), *indices)
            lo = [min(p[k] for p in positions) for k in range(3)]
            hi = [max(p[k] for p in positions) for k in range(3)]
            attributes = {}
            for key, data, kind, extra in (("POSITION", pos_bytes, "VEC3", {"min": lo, "max": hi}), ("NORMAL", nrm_bytes, "VEC3", {}),
                                           ("COLOR_0", col_bytes, "VEC4", {})):
                view = add_view(data, 34962)
                accessor = {"bufferView": view, "componentType": 5126, "count": len(positions), "type": kind}
                accessor.update(extra)
                accessors.append(accessor)
                attributes[key] = len(accessors) - 1
            view = add_view(uv_bytes, 34962)
            accessors.append({"bufferView": view, "componentType": 5126, "count": len(uvs), "type": "VEC2"})
            attributes["TEXCOORD_0"] = len(accessors) - 1
            view = add_view(idx_bytes, 34963)
            accessors.append({"bufferView": view, "componentType": 5125, "count": len(indices), "type": "SCALAR"})
            primitives.append({"attributes": attributes, "indices": len(accessors) - 1, "material": len(materials) - 1})
        doc = {
            "asset": {"version": "2.0", "generator": "Dodge Tools/make_snow.py"},
            "scene": 0, "scenes": [{"nodes": [0]}], "nodes": [{"name": self.name, "mesh": 0}],
            "meshes": [{"name": self.name, "primitives": primitives}], "materials": materials,
            "accessors": accessors, "bufferViews": views, "buffers": [{"byteLength": len(binary)}],
        }
        text = json.dumps(doc, separators=(",", ":")).encode("utf-8")
        while len(text) % 4:
            text += b" "
        while len(binary) % 4:
            binary.append(0)
        with open(path, "wb") as out:
            out.write(struct.pack("<III", 0x46546C67, 2, 12 + 8 + len(text) + 8 + len(binary)))
            out.write(struct.pack("<II", len(text), 0x4E4F534A))
            out.write(text)
            out.write(struct.pack("<II", len(binary), 0x004E4942))
            out.write(binary)
        print("wrote %s: %d triangles, slots %s" % (path, self.count(), ", ".join(k for k, v in self.groups.items() if v)))


def tri_facing(m, a, b, c, na, nb, nc, ca, cb, cc):
    """A triangle wound to face the way its normals point."""
    if dot(cross(sub(b, a), sub(c, a)), add(add(na, nb), nc)) < 0:
        m.tri(a, c, b, normals=(na, nc, nb), colors=(ca, cc, cb))
    else:
        m.tri(a, b, c, normals=(na, nb, nc), colors=(ca, cb, cc))


def grid(m, rows, colors, keep=None):
    """rows[i][j] points, smooth normals by central differences, oriented by the cross product of the parameter
    directions (i then j). keep(i, j) may drop a cell."""
    n_i, n_j = len(rows), len(rows[0])
    normals = []
    for i in range(n_i):
        line = []
        for j in range(n_j):
            di = sub(rows[min(i + 1, n_i - 1)][j], rows[max(i - 1, 0)][j])
            dj = sub(rows[i][min(j + 1, n_j - 1)], rows[i][max(j - 1, 0)])
            line.append(norm(cross(di, dj)))
        normals.append(line)
    for i in range(n_i - 1):
        for j in range(n_j - 1):
            if keep is not None and not keep(i, j):
                continue
            p = [rows[i][j], rows[i + 1][j], rows[i + 1][j + 1], rows[i][j + 1]]
            nn = [normals[i][j], normals[i + 1][j], normals[i + 1][j + 1], normals[i][j + 1]]
            cc = [colors[i][j], colors[i + 1][j], colors[i + 1][j + 1], colors[i][j + 1]]
            for x, y, z in ((0, 1, 2), (0, 2, 3)):
                if length(cross(sub(p[y], p[x]), sub(p[z], p[x]))) < 1e-9:
                    continue
                tri_facing(m, p[x], p[y], p[z], nn[x], nn[y], nn[z], cc[x], cc[y], cc[z])


def heightfield(m, x0, x1, y0, y1, cell, height, color, keep):
    """A surface z = height(x, y) facing up, on a grid; keep(x, y) (the cell's centre) drops cells."""
    nx = int(math.ceil((x1 - x0) / cell))
    ny = int(math.ceil((y1 - y0) / cell))
    xs = [x0 + (x1 - x0) * i / nx for i in range(nx + 1)]
    ys = [y0 + (y1 - y0) * j / ny for j in range(ny + 1)]
    rows = [[(x, y, height(x, y)) for y in ys] for x in xs]
    cols = [[color(x, y) for y in ys] for x in xs]
    e = cell * 0.5
    for i in range(nx):
        for j in range(ny):
            cx, cy = (xs[i] + xs[i + 1]) * 0.5, (ys[j] + ys[j + 1]) * 0.5
            if not keep(cx, cy):
                continue
            pts = [rows[i][j], rows[i + 1][j], rows[i + 1][j + 1], rows[i][j + 1]]
            nrm = []
            for (x, y, _) in pts:
                gx = (height(x + e, y) - height(x - e, y)) / (2 * e)
                gy = (height(x, y + e) - height(x, y - e)) / (2 * e)
                nrm.append(norm((-gx, -gy, 1.0)))
            cc = [cols[i][j], cols[i + 1][j], cols[i + 1][j + 1], cols[i][j + 1]]
            tri_facing(m, pts[0], pts[1], pts[2], nrm[0], nrm[1], nrm[2], cc[0], cc[1], cc[2])
            tri_facing(m, pts[0], pts[2], pts[3], nrm[0], nrm[2], nrm[3], cc[0], cc[2], cc[3])


def inside_kerb(x, y, margin=0.0):
    return abs(x) < KERB_OUT + margin and abs(y) < KERB_OUT + margin


# =============================================================================================== the pieces

SWEPT_PATCHES = [(-700.0, -820.0, 130.0), (520.0, 760.0, 110.0), (-240.0, 980.0, 90.0), (900.0, -560.0, 100.0),
                 (-1050.0, 260.0, 80.0)]


def floor_():
    """The terrace's flagstones (the photographed shrine paving), the snow on them set by vertex alpha: thin and
    patchy in the play area, a swept path down the middle toward the shrine, deep against the kerb and outside."""
    m = SnowMesh("Snow_Floor")
    m.mat("SnowFloor")
    top = FLOOR + 0.9

    def colour(x, y):
        v = 0.9 + 0.18 * fbm(x / 900.0, y / 900.0, 3, seed=19)
        if inside_kerb(x, y, -44):
            # Fresh snow over nearly all of it: deep enough to hide the paving, with soft variation.
            cover = 0.97 + 0.22 * (fbm(x / 520.0, y / 520.0, 4, seed=41) - 0.5) + 0.16 * (fbm(x / 130.0, y / 130.0, 2, seed=43) - 0.5)
            # A narrow trodden path toward the shrine, broken up so only bits of stone show through.
            path = 1.0 - smooth((abs(y + 40.0 * (fbm(x / 700.0, 3.0, 2, seed=47) - 0.5)) - 45.0) / 70.0)
            cover -= 0.36 * path * smooth((x + 1300.0) / 500.0) * (0.55 + 0.9 * fbm(x / 90.0, y / 90.0, 2, seed=53))
            # A few small swept patches round the lanterns' bases and the launchers.
            for px, py, pr in SWEPT_PATCHES:
                d = math.hypot(x - px, y - py) / pr
                cover -= 0.7 * (1.0 - smooth(d)) * (0.6 + 0.8 * fbm(x / 70.0, y / 70.0, 2, seed=59))
            # Snow piles up against the kerb.
            edge = HALF - max(abs(x), abs(y))
            cover += 0.6 * (1.0 - smooth(edge / 220.0))
        else:
            cover = 1.0
        return (v * 0.97, v, v * 1.03, clamp(cover, 0.0, 1.0))

    heightfield(m, TX0, TX1, -TY, TY, 50.0, lambda x, y: top, colour, lambda x, y: True)
    return m


def drift_depth(x, y):
    """Snow depth (cm) outside the kerb: banked against it, rolling, thinning to the terrace's edge."""
    e = max(abs(x) - KERB_OUT, abs(y) - KERB_OUT)
    if e <= 0:
        return 0.0
    bank = 46.0 * (1.0 - smooth(e / 240.0)) * (0.7 + 0.6 * fbm(x / 300.0, y / 300.0, 2, seed=5))
    roll = 30.0 + 26.0 * (fbm(x / 520.0, y / 520.0, 3, seed=7) - 0.5) * 2 + 40.0 * (fbm(x / 1700.0, y / 1700.0, 2, seed=9) - 0.4)
    depth = max(bank + roll * smooth(e / 120.0), 4.0)
    # Thinner toward the terrace's edge (the coping of the walls below).
    to_edge = min(TY - abs(y), x - TX0, TX1 - x)
    depth *= 0.25 + 0.75 * smooth(to_edge / 260.0)
    # The trodden approach from the gate to the stairs, and round the braziers.
    if x > KERB_OUT - 10 and x < STAIRS_X0 + 40 and abs(y) < GATE_HALF + 120:
        depth = min(depth, 6.0 + 30.0 * smooth((abs(y) - GATE_HALF) / 120.0))
    # Deep against the right-hand cliff.
    depth += 120.0 * smooth((y - 1650.0) / 350.0)
    return depth


def drifts():
    m = SnowMesh("Snow_Drifts")
    m.mat("Drift")

    def keep(x, y):
        if inside_kerb(x, y, -8):
            return False
        # Under the podium and the stairs.
        if PODIUM[0] - 10 < x < PODIUM[1] + 10 and abs(y) < PODIUM[2] + 10:
            return False
        if STAIRS_X0 - 5 < x < STAIRS_X1 and abs(y) < STAIRS_HALF + 70:
            return False
        return True

    heightfield(m, TX0, TX1, -TY, TY, 50.0, lambda x, y: FLOOR + 0.5 + drift_depth(x, y),
                lambda x, y: (1.0, 1.0, 1.0, 1.0), keep)
    return m


def kerb():
    """The edge of the play area: a stone kerb, squat stone posts, and a straw rope slung between them,
    with a roped gate toward the stairs."""
    m = SnowMesh("Snow_Kerb")
    rng = random.Random(23)
    top = FLOOR + 24.0
    m.mat("Kerb")
    for side in range(4):
        along = -KERB_OUT
        while along < KERB_OUT:
            b = min(along + rng.uniform(160, 240), KERB_OUT)
            col = stone_tone(rng)
            gate = side == 0
            if gate and along < GATE_HALF and b > -GATE_HALF:
                # Leave the gate open: split the block round it.
                if along < -GATE_HALF:
                    b = -GATE_HALF
                else:
                    along = GATE_HALF
                    continue
            if side < 2:
                sx = 1 if side == 0 else -1
                lo, hi = sorted((sx * HALF, sx * KERB_OUT))
                box(m, (lo, along + 0.8, FLOOR - 8), (hi, b - 0.8, top), color=col, bevel=2.5, bottom=False, bevel_shade=0.65)
            else:
                sy = 1 if side == 2 else -1
                lo, hi = sorted((sy * HALF, sy * KERB_OUT))
                box(m, (along + 0.8, lo, FLOOR - 8), (b - 0.8, hi, top), color=col, bevel=2.5, bottom=False, bevel_shade=0.65)
            along = b

    mid = (HALF + KERB_OUT) * 0.5
    post_h = 78.0
    spacing = 2 * mid / 10.0
    rope_z = top + post_h - 16.0
    for side in range(4):
        horizontal = side >= 2
        sign = 1 if side in (0, 2) else -1
        gate = side == 0
        positions = [-mid + spacing * i for i in range(11)]
        if gate:
            positions = [p for p in positions if abs(p) > GATE_HALF + 80] + [-GATE_HALF - 20, GATE_HALF + 20]
            positions.sort()

        def at(a, z):
            return (a, sign * mid, z) if horizontal else (sign * mid, a, z)

        for p in positions:
            is_gate = gate and abs(abs(p) - GATE_HALF - 20) < 1
            h = post_h + (55 if is_gate else 0)
            w = 14.0 if is_gate else 11.0
            m.mat("Kerb")
            chamfer_box(m, at(p, top + h * 0.5), (w, w, h * 0.5), 2.0, color=stone_tone(rng), bevel_shade=0.75)
            # A little pyramid cap, which the snow sits on.
            c0 = at(p, top + h)
            pts = [add(c0, d) for d in ((-w - 2, -w - 2, 0), (w + 2, -w - 2, 0), (w + 2, w + 2, 0), (-w - 2, w + 2, 0))]
            apex = add(c0, (0, 0, 9))
            for i in range(4):
                m.poly([pts[i], pts[(i + 1) % 4], apex], outward=sub(T.centroid([pts[i], pts[(i + 1) % 4], apex]), add(c0, (0, 0, -3))))
        # Rope between consecutive posts (not across the gate), sagging.
        m.mat("Rope")
        for a, b in zip(positions, positions[1:]):
            if gate and a < 0 < b:
                continue
            path, radii = [], []
            for k in range(13):
                t = k / 12.0
                path.append(at(a + (b - a) * t, rope_z - 18.0 * (1 - (2 * t - 1) ** 2)))
                radii.append(3.2)
            tube(m, path, radii, sides=6, cap=False)
        if gate:
            # The shimenawa across the gate: thick, twisted, with paper streamers.
            z0 = top + post_h + 40
            pts, radii = [], []
            g = GATE_HALF + 20
            for k in range(25):
                t = k / 24.0
                pts.append(at(-g + 2 * g * t, z0 - 30 * (1 - (2 * t - 1) ** 2)))
                radii.append(4.0 + 3.5 * (1 - (2 * t - 1) ** 2))
            for strand in range(2):
                twisted = []
                for k, p in enumerate(pts):
                    ang = k * 1.2 + strand * math.pi
                    twisted.append((p[0], p[1] + math.cos(ang) * radii[k] * 0.45, p[2] + math.sin(ang) * radii[k] * 0.45))
                tube(m, twisted, [r * 0.75 for r in radii], sides=7, cap=True)
            m.mat("Paper")
            for t in (0.25, 0.5, 0.75):
                k = int(t * 24)
                p = pts[k]
                for s in range(4):
                    off = (s % 2) * 6.0
                    a0 = (p[0] - 0.3, p[1] - 3 + off, p[2] - radii[k] * 0.6 - s * 9)
                    a1 = (p[0] - 0.3, p[1] - 3 + 6 - off, p[2] - radii[k] * 0.6 - (s + 1) * 9)
                    quad = [a0, (a0[0], a0[1] + 6, a0[2]), (a1[0], a1[1] + 6, a1[2]), a1]
                    m.poly(quad, outward=(-1, 0, 0))
                    m.poly(list(reversed([(q[0] + 0.6, q[1], q[2]) for q in quad])), outward=(1, 0, 0))
    return m


def shrine():
    """The small shrine: a podium of granite courses, cheek walls by the stairs, a wooden veranda, the hall's posts
    and walls (its hipped roof is the Megascans roof kit, placed by the game), and two bronze braziers."""
    m = SnowMesh("Snow_Shrine")
    rng = random.Random(31)
    x0, x1, hy = PODIUM
    # Podium: three courses of big blocks, the top course stepped in a little.
    m.mat("ShrineStone")
    z = FLOOR - 30.0
    courses = [(0.0, 55.0), (6.0, 60.0), (12.0, 65.0)]
    for inset, h in courses:
        za, zb = z, min(z + h, PODIUM_TOP)
        # Front (-X) and back faces, then the sides.
        for (ax, ay, bx, by, along_y) in ((x0 + inset, -hy + inset, x0 + inset + 60, hy - inset, True),
                                          (x1 - inset - 60, -hy + inset, x1 - inset, hy - inset, True),
                                          (x0 + inset, -hy + inset, x1 - inset, -hy + inset + 60, False),
                                          (x0 + inset, hy - inset - 60, x1 - inset, hy - inset, False)):
            a = ay if along_y else ax
            end = by if along_y else bx
            while a < end - 1:
                b = min(a + rng.uniform(110, 190), end)
                if along_y and ax < x0 + 100 and -STAIRS_HALF < (a + b) * 0.5 < STAIRS_HALF and za > FLOOR:
                    a = b
                    continue
                col = tint(stone_tone(rng), 0.95)
                if along_y:
                    box(m, (ax, a + 1, za), (bx, b - 1, zb - 1), color=col, bevel=4, bottom=False, bevel_shade=0.6)
                else:
                    box(m, (a + 1, ay, za), (b - 1, by, zb - 1), color=col, bevel=4, bottom=False, bevel_shade=0.6)
                a = b
        z = zb
    # The podium's top, under the veranda.
    m.quad((x0 + 12, -hy + 12, PODIUM_TOP - 1), (x1 - 12, -hy + 12, PODIUM_TOP - 1), (x1 - 12, hy - 12, PODIUM_TOP - 1),
           (x0 + 12, hy - 12, PODIUM_TOP - 1), outward=(0, 0, 1), color=(0.85, 0.85, 0.85))
    # Cheek walls either side of the stairs, sloping up to the podium.
    for s in (-1, 1):
        for k in range(4):
            xa = STAIRS_X0 + k * 100.0
            hz = 30.0 + (PODIUM_TOP - FLOOR) * (k + 1) / 4.0
            box(m, (xa + 1, s * STAIRS_HALF + (0 if s > 0 else -60), FLOOR - 10), (xa + 99, s * STAIRS_HALF + (60 if s > 0 else 0), FLOOR + hz),
                color=stone_tone(rng), bevel=3.5, bottom=False, bevel_shade=0.6)

    # The veranda (engawa), a step down from the hall all round.
    m.mat("Deck")
    hx0, hx1, hhy = HALL
    box(m, (hx0 - 110, -hhy - 110, PODIUM_TOP), (hx1 + 60, hhy + 110, DECK_TOP), bevel=2.0, bottom=False, bevel_shade=0.6)
    m.mat("Lacquer")
    # Posts: corners and along the walls.
    xs = [hx0 + (hx1 - hx0) * k / 3.0 for k in range(4)]
    ys = [-hhy + 2 * hhy * k / 4.0 for k in range(5)]
    posts = [(x, y) for x in xs for y in (-hhy, hhy)] + [(x, y) for x in (hx0, hx1) for y in ys[1:-1]]
    for x, y in posts:
        chamfer_box(m, (x, y, (DECK_TOP + EAVE_Z) * 0.5), (14, 14, (EAVE_Z - DECK_TOP) * 0.5), 2.0, bevel_shade=0.8)
    # Veranda posts at the front corners, and its railing.
    for y in (-hhy - 95, hhy + 95):
        for x in (hx0 - 95,):
            chamfer_box(m, (x, y, (DECK_TOP + EAVE_Z) * 0.5 - 10), (10, 10, (EAVE_Z - DECK_TOP) * 0.5 - 10), 1.5, bevel_shade=0.8)
    for z in (DECK_TOP + 60, DECK_TOP + 20):
        box(m, (hx0 - 100, -hhy - 100, z - 4), (hx0 - 90, -STAIRS_HALF + 40, z + 4), bevel=1.0)
        box(m, (hx0 - 100, STAIRS_HALF - 40, z - 4), (hx0 - 90, hhy + 100, z + 4), bevel=1.0)
        for s in (-1, 1):
            lo, hi = sorted((s * (hhy + 90), s * (hhy + 100)))
            box(m, (hx0 - 100, lo, z - 4), (hx1 + 50, hi, z + 4), bevel=1.0)
    # Tie beams round the top of the walls.
    for zb in (EAVE_Z - 34, EAVE_Z - 110):
        h = 26 if zb == EAVE_Z - 34 else 14
        box(m, (hx0 - 16, -hhy - 16, zb), (hx1 + 16, -hhy + 16, zb + h), bevel=1.5)
        box(m, (hx0 - 16, hhy - 16, zb), (hx1 + 16, hhy + 16, zb + h), bevel=1.5)
        box(m, (hx0 - 16, -hhy, zb), (hx0 + 16, hhy, zb + h), bevel=1.5)
        box(m, (hx1 - 16, -hhy, zb), (hx1 + 16, hhy, zb + h), bevel=1.5)
    # Walls: the photographed wooden facade (latticed doors and boards), set between the posts.
    m.mat("WoodWall")
    inset = 5.0
    z0, z1 = DECK_TOP, EAVE_Z - 34
    m.quad((hx0 + inset, -hhy, z0), (hx0 + inset, hhy, z0), (hx0 + inset, hhy, z1), (hx0 + inset, -hhy, z1), outward=(-1, 0, 0))
    m.quad((hx1 - inset, -hhy, z0), (hx1 - inset, hhy, z0), (hx1 - inset, hhy, z1), (hx1 - inset, -hhy, z1), outward=(1, 0, 0))
    for s in (-1, 1):
        y = s * (hhy - inset)
        m.quad((hx0, y, z0), (hx1, y, z0), (hx1, y, z1), (hx0, y, z1), outward=(0, s, 0))
    # A dark ceiling under the eaves (the roof kit is open underneath).
    m.mat("Soffit")
    m.quad((hx0 - 260, -hhy - 260, EAVE_Z + 2), (hx1 + 260, -hhy - 260, EAVE_Z + 2), (hx1 + 260, hhy + 260, EAVE_Z + 2),
           (hx0 - 260, hhy + 260, EAVE_Z + 2), outward=(0, 0, -1))
    # Steps from the podium up onto the veranda.
    m.mat("Deck")
    for k in range(2):
        box(m, (hx0 - 150 - (1 - k) * 0 - 40 * (1 - k), -220, PODIUM_TOP), (hx0 - 110, 220, PODIUM_TOP + 20 * (k + 1)), bevel=1.5,
            bottom=False)

    # Braziers either side of the foot of the stairs: a stone stand and a bronze bowl (the fire is the game's).
    for bx, by in BRAZIERS:
        m.mat("ShrineStone")
        lathe(m, (bx, by, FLOOR - 5), [(40, 0), (40, 14), (30, 20), (18, 26), (14, 70), (20, 82), (26, 90)], segments=16, smooth_normals=True)
        m.mat("Bronze")
        lathe(m, (bx, by, FLOOR + 85), [(14, 0), (34, 10), (46, 24), (50, 34), (52, 36), (47, 36), (44, 30), (30, 20), (0, 18)],
              segments=20, smooth_normals=True, cap_top=False)
        m.mat("Ember")
        m.poly([(bx + 42 * math.cos(2 * math.pi * k / 16), by + 42 * math.sin(2 * math.pi * k / 16), FLOOR + 85 + 28) for k in range(16)],
               outward=(0, 0, 1), color=(1, 1, 1, 0))
    return m


def cliff_profile_back(y, v):
    """The back cliff's face: x for a point at (y, height fraction v). Strata step back as it climbs."""
    top = 1500.0 + 6000.0 * smooth((y + 900.0) / 3400.0)
    z = FLOOR - 2600.0 + (top + 2600.0) * v
    base = 4620.0 + 0.00002 * y * y
    stratum = 520.0 + 140.0 * fbm(y / 2500.0, 3.0, 2, seed=71)
    level = (z + 3000.0) / stratum
    k = math.floor(level)
    frac = level - k
    ledge = 70.0 + 90.0 * fbm(y / 700.0, k * 1.7, 2, seed=73)
    # Within a stratum the face leans back a little; at its top the next one starts further back (a ledge).
    x = base + k * ledge * 0.55 + smooth(clamp((frac - 0.82) / 0.18, 0, 1)) * ledge * 0.45 + frac * 30.0
    x += 260.0 * (fbm(y / 900.0, z / 900.0, 4, seed=75) - 0.5) + 700.0 * (fbm(y / 3500.0, z / 3500.0, 3, seed=77) - 0.5)
    # The alcove the waterfall has cut, right of centre.
    alcove = math.exp(-((y - 1050.0) / 520.0) ** 2)
    x += 420.0 * alcove * smooth((z - FLOOR + 300.0) / 800.0)
    # The top rounds over.
    x += 900.0 * smooth((v - 0.86) / 0.14) ** 2
    return x, z


def cliffs():
    m = SnowMesh("Snow_Cliffs")
    m.mat("Cliff")
    # The back cliff, right of the shrine, behind it and away to the right.
    ys = [-1200.0 + 150.0 * j for j in range(int((9000 + 1200) / 150) + 1)]
    vs = [k / 140.0 for k in range(141)]
    rows, cols = [], []
    for v in vs:
        row, crow = [], []
        for y in ys:
            x, z = cliff_profile_back(y, v)
            row.append((x, y, z))
            g = 0.85 + 0.3 * fbm(y / 600.0, z / 600.0, 3, seed=79)
            crow.append((g, g, g * 1.02, 1.0))
        rows.append(row)
        cols.append(crow)
    grid(m, rows, cols)
    # The right-hand (+Y) wall, all down that side, lower toward the back of the camera.
    xs = [4800.0 - 150.0 * i for i in range(int((4800 + 4200) / 150) + 1)]  # decreasing x, so the face points -Y
    rows, cols = [], []
    for v in [k / 80.0 for k in range(81)]:
        row, crow = [], []
        for x in xs:
            top = 1800.0 + 2600.0 * smooth((x + 3000.0) / 7500.0)
            z = FLOOR - 2600.0 + (top + 2600.0) * v
            stratum = 430.0
            level = (z + 3000.0) / stratum
            k = math.floor(level)
            frac = level - k
            ledge = 60.0 + 80.0 * fbm(x / 600.0, k * 1.3, 2, seed=81)
            # Set back from the terrace's edge (2000): the Megascans cliff rocks the game stacks in front fill the gap.
            y = RIGHT_WALL_Y + k * ledge * 0.5 + smooth(clamp((frac - 0.8) / 0.2, 0, 1)) * ledge * 0.5 + frac * 20.0
            y += 220.0 * (fbm(x / 800.0, z / 800.0, 4, seed=83) - 0.5) + 500.0 * (fbm(x / 3000.0, z / 3000.0, 3, seed=85) - 0.5)
            y += 700.0 * smooth((v - 0.85) / 0.15) ** 2
            row.append((x, y, z))
            g = 0.85 + 0.3 * fbm(x / 600.0, z / 600.0, 3, seed=87)
            crow.append((g, g, g * 1.02, 1.0))
        rows.append(row)
        cols.append(crow)
    grid(m, rows, cols)
    # Rocks at the left-hand end of the back cliff, framing the shrine against the sky.
    rng = random.Random(89)
    for _ in range(9):
        cx, cy = rng.uniform(4300, 5200), rng.uniform(-1500, -800)
        r = rng.uniform(250, 600)
        rock(m, (cx, cy, FLOOR + rng.uniform(-300, 100)), r, rng)
    return m


def rock(m, centre, r, rng):
    """A rough boulder: a squashed sphere grid pushed about by noise."""
    rows, cols = [], []
    seed = rng.randint(0, 1000)
    for i in range(9):
        lat = -math.pi / 2 + 0.02 + (math.pi - 0.04) * i / 8
        row, crow = [], []
        for j in range(13):
            lon = -2 * math.pi * j / 12  # this way round the faces point out
            d = (math.cos(lat) * math.cos(lon), math.cos(lat) * math.sin(lon), math.sin(lat))
            k = 0.75 + 0.5 * fbm(d[0] * 2 + 5, d[1] * 2 + d[2] * 2, 3, seed=seed)
            row.append(add(centre, (d[0] * r * k, d[1] * r * k, d[2] * r * k * 0.7)))
            crow.append((1, 1, 1, 1))
        rows.append(row)
        cols.append(crow)
    grid(m, rows, cols)


def icefall():
    """The frozen waterfall in the back cliff's alcove: bulging columns of ice down the face, a fringe of big icicles
    at the lip, and the frozen pool at its foot."""
    m = SnowMesh("Snow_Icefall")
    m.mat("Ice")
    rng = random.Random(91)
    for c in range(38):
        y = 1050.0 + rng.gauss(0.0, 260.0)
        r0 = rng.uniform(35, 120)
        v_top = rng.uniform(0.55, 0.74)
        path, radii = [], []
        steps = 46
        for k in range(steps + 1):
            v = v_top * (1 - k / steps) + 0.34 * (k / steps)
            x, z = cliff_profile_back(y, v)
            path.append((x - r0 * 0.6 - 30.0, y + 40.0 * math.sin(k * 0.4 + c), z))
            bulge = 0.55 + 0.7 * fbm(c * 3.1, k * 0.35, 3, seed=93)
            radii.append(r0 * bulge * (0.5 + 0.5 * smooth(k / 6.0)))
        # Down to the pool: the cliff's foot is below the terrace; the ice runs on down past the floor line.
        tube(m, path, radii, sides=9, cap=True)
    # The fringe of icicles hanging from the lip above.
    for c in range(30):
        y = 1050.0 + rng.uniform(-700, 700)
        x, z = cliff_profile_back(y, 0.78)
        ln = rng.uniform(300, 1100)
        r = rng.uniform(25, 70)
        path = [(x - 40, y, z - ln * t) for t in (0.0, 0.3, 0.6, 0.85, 1.0)]
        tube(m, path, [r, r * 0.75, r * 0.45, r * 0.2, 1.0], sides=7, cap=True)
    # The pool's ice, behind the shrine.
    pts = []
    for k in range(24):
        a = 2 * math.pi * k / 24
        pts.append((4500.0 + 380 * math.cos(a), 1050.0 + 750 * math.sin(a), FLOOR + 25))
    m.poly(pts, outward=(0, 0, 1))
    return m


def mist():
    """Long, soft sheets of mist in the valley to the left and behind, under the moon (M_DodgeTempleMist)."""
    m = SnowMesh("Snow_Mist")
    rng = random.Random(97)
    m.mat("Mist")
    for k in range(46):
        ang = rng.uniform(-math.pi * 0.95, -math.pi * 0.05) if k % 3 else rng.uniform(math.pi * 0.6, math.pi * 1.2)
        r = rng.uniform(4500, 26000)
        cx, cy = 600 + r * math.cos(ang), r * math.sin(ang)
        z = FLOOR - rng.uniform(1200, 5000)
        w, d = rng.uniform(4000, 12000), rng.uniform(2000, 5000)
        yaw = ang + math.pi * 0.5 + rng.uniform(-0.3, 0.3)
        pts = [add(T.rot_z(p, yaw), (cx, cy, z)) for p in ((-w, -d, 0), (w, -d, 0), (w, d, 0), (-w, d, 0))]
        centre = (cx, cy, z)
        for i in range(4):
            a, b = pts[i], pts[(i + 1) % 4]
            m.tri(a, b, centre, normals=((0, 0, 1),) * 3, colors=((0, 0, 0, 0), (0, 0, 0, 0), (1, 1, 1, 1)))
    return m


# ---------------------------------------------------------------------------------------------- small meshes

def icicle():
    """The falling icicle: its tip at the origin, 100 cm long up +Z, 12 cm in radius at the top (the game scales it).
    Ridged and a little bent, like ice that grew drip by drip."""
    m = SnowMesh("Ice_Icicle")
    m.mat("Ice")
    rng = random.Random(101)
    sides = 8
    rings = []
    for k in range(13):
        t = k / 12.0
        z = 100.0 * t
        rings.append([])
        for s in range(sides):
            a = 2 * math.pi * s / sides
            r = 12.0 * (t ** 0.85) * (1.0 + 0.22 * math.sin(a * 3 + t * 9) + rng.uniform(-0.06, 0.06))
            if k == 0:
                r = 0.0
            bend = 4.0 * t * t
            rings[-1].append((r * math.cos(a) + bend, r * math.sin(a), z))
    for k in range(12):
        for s in range(sides):
            s1 = (s + 1) % sides
            a, b, c, d = rings[k][s], rings[k][s1], rings[k + 1][s1], rings[k + 1][s]
            centre = (0, 0, (a[2] + c[2]) * 0.5)
            m.poly([a, b, c], outward=sub(T.centroid([a, b, c]), centre))
            m.poly([a, c, d], outward=sub(T.centroid([a, c, d]), centre))
    m.poly(list(rings[-1]), outward=(0, 0, 1))
    return m


def shard():
    m = SnowMesh("Ice_Shard")
    m.mat("Ice")
    pts = [(0, 0, 10), (0, 0, -6), (4, 0, 0), (-3, 3, 1), (-2, -4, -1), (3, 3, 2)]
    c = (0.3, 0.3, 1.0)
    for a, b in ((2, 5), (5, 3), (3, 4), (4, 2)):
        for apex in (0, 1):
            tri = [pts[a], pts[b], pts[apex]]
            m.poly(tri, outward=sub(T.centroid(tri), c))
    return m


def flake():
    m = SnowMesh("Snow_Flake")
    m.mat("Flake")
    v = [(1, 0, 0), (-1, 0, 0), (0, 1, 0), (0, -1, 0), (0, 0, 1), (0, 0, -1)]
    for a in (0, 1):
        for b in (2, 3):
            for c in (4, 5):
                m.poly([v[a], v[b], v[c]], outward=add(add(v[a], v[b]), v[c]))
    return m


def soft_disc():
    """A flat disc of radius 100 whose vertex alpha fades to 0 at its rim (soft shadows on the floor)."""
    m = SnowMesh("FX_SoftDisc")
    m.mat("FX")
    n = 40
    radii = [(0.0, 1.0), (0.55, 0.95), (0.85, 0.6), (1.0, 0.0)]
    rings = [[(r * 100 * math.cos(2 * math.pi * k / n), r * 100 * math.sin(2 * math.pi * k / n), 0.0) for k in range(n)] for r, _ in radii]
    up = (0.0, 0.0, 1.0)
    for i in range(len(radii) - 1):
        ca, cb = (1, 1, 1, radii[i][1]), (1, 1, 1, radii[i + 1][1])
        for k in range(n):
            k1 = (k + 1) % n
            a, b, c, d = rings[i][k], rings[i][k1], rings[i + 1][k1], rings[i + 1][k]
            if i == 0:
                tri_facing(m, a, c, d, up, up, up, ca, cb, cb)
            else:
                tri_facing(m, a, b, c, up, up, up, ca, ca, cb)
                tri_facing(m, a, c, d, up, up, up, ca, cb, cb)
    return m


def annulus():
    """A thin ring of radius 100 (its brightest line at 100), its alpha fading to 0 either side: a crisp, soft-edged
    line on the floor at any size."""
    m = SnowMesh("FX_Annulus")
    m.mat("FX")
    n = 64
    radii = [(88.0, 0.0), (94.0, 1.0), (100.0, 1.0), (104.0, 0.0)]
    rings = [[(r * math.cos(2 * math.pi * k / n), r * math.sin(2 * math.pi * k / n), 0.0) for k in range(n)] for r, _ in radii]
    up = (0.0, 0.0, 1.0)
    for i in range(len(radii) - 1):
        ca, cb = (1, 1, 1, radii[i][1]), (1, 1, 1, radii[i + 1][1])
        for k in range(n):
            k1 = (k + 1) % n
            a, b, c, d = rings[i][k], rings[i][k1], rings[i + 1][k1], rings[i + 1][k]
            tri_facing(m, a, b, c, up, up, up, ca, ca, cb)
            tri_facing(m, a, c, d, up, up, up, ca, cb, cb)
    return m


def main():
    only = sys.argv[1:]
    makers = [floor_, drifts, kerb, shrine, cliffs, icefall, mist, icicle, shard, flake, soft_disc, annulus]
    for make in makers:
        mesh = make()
        if only and mesh.name not in only:
            continue
        mesh.write()


if __name__ == "__main__":
    main()
