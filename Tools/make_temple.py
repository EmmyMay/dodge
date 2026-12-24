"""
Builds Level 1's mountain temple as OBJ files (plain python3, no engine needed):

  TempleSource/Temple_<Piece>.glb

Every piece is modelled in the game's world coordinates (centimetres, Z up, X toward the temple hall, the arena
floor's top at Z = 5), so the game spawns each one at the origin. A piece has one material slot per surface
(usemtl Granite, Lacquer, RoofTile, ...); the game gives each slot its material by name. Vertex colours carry the
fine variation (a tone per flagstone, darker bevels, snow on the peaks).

Pieces are binary glTF, which (unlike OBJ through Unreal's importer) keeps its normals and vertex colours.
Everything here is written in Unreal's own coordinates, faces wound so that cross(b - a, c - a) points
outward; Mesh.write converts to glTF's axes.

Run:  python3 Tools/make_temple.py   then import with Tools/import_temple.py.
"""

import json
import math
import os
import random
import struct

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "TempleSource")

FLOOR = 5.0          # top of the arena floor
HALF = 1400.0        # the play area's half size; weapons clang off this line


# ----------------------------------------------------------------------------------------------- vector helpers

def add(a, b):
    return (a[0] + b[0], a[1] + b[1], a[2] + b[2])


def sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def scale(a, s):
    return (a[0] * s, a[1] * s, a[2] * s)


def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def length(a):
    return math.sqrt(dot(a, a))


def norm(a):
    n = length(a) or 1.0
    return (a[0] / n, a[1] / n, a[2] / n)


def mix(a, b, t):
    return (a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t)


def centroid(points):
    n = float(len(points))
    return (sum(p[0] for p in points) / n, sum(p[1] for p in points) / n, sum(p[2] for p in points) / n)


def rot_z(p, yaw):
    c, s = math.cos(yaw), math.sin(yaw)
    return (p[0] * c - p[1] * s, p[0] * s + p[1] * c, p[2])


def rot_x(p, angle):
    c, s = math.cos(angle), math.sin(angle)
    return (p[0], p[1] * c - p[2] * s, p[1] * s + p[2] * c)


def rot_y(p, angle):
    c, s = math.cos(angle), math.sin(angle)
    return (p[0] * c + p[2] * s, p[1], -p[0] * s + p[2] * c)


def clamp(x, lo, hi):
    return max(lo, min(hi, x))


def smooth(t):
    t = clamp(t, 0.0, 1.0)
    return t * t * (3 - 2 * t)


def tint(color, k):
    return (clamp(color[0] * k, 0, 1), clamp(color[1] * k, 0, 1), clamp(color[2] * k, 0, 1))


# ---------------------------------------------------------------------------------------------------- noise

def _hash(i, j, seed):
    h = (i * 374761393 + j * 668265263 + seed * 982451653) & 0xFFFFFFFF
    h = ((h ^ (h >> 13)) * 1274126177) & 0xFFFFFFFF
    return ((h ^ (h >> 16)) & 0xFFFF) / 65535.0


def value_noise(x, y, seed=0):
    i, j = math.floor(x), math.floor(y)
    fx, fy = x - i, y - j
    fx, fy = fx * fx * (3 - 2 * fx), fy * fy * (3 - 2 * fy)
    a, b = _hash(i, j, seed), _hash(i + 1, j, seed)
    c, d = _hash(i, j + 1, seed), _hash(i + 1, j + 1, seed)
    return (a + (b - a) * fx) * (1 - fy) + (c + (d - c) * fx) * fy


def fbm(x, y, octaves=5, seed=0, lacunarity=2.0, gain=0.5):
    total, amp, freq, norm_ = 0.0, 1.0, 1.0, 0.0
    for o in range(octaves):
        total += amp * value_noise(x * freq, y * freq, seed + o * 17)
        norm_ += amp
        amp *= gain
        freq *= lacunarity
    return total / norm_


def ridged(x, y, octaves=5, seed=0):
    """Ridged noise: sharp crests, for mountain ranges."""
    total, amp, freq, norm_ = 0.0, 1.0, 1.0, 0.0
    for o in range(octaves):
        n = 1.0 - abs(2.0 * value_noise(x * freq, y * freq, seed + o * 31) - 1.0)
        total += amp * n * n
        norm_ += amp
        amp *= 0.5
        freq *= 2.0
    return total / norm_


# ------------------------------------------------------------------------------------------------------ mesh

class Mesh:
    """Triangles grouped by material slot. Each corner has a position, a normal and a colour."""

    def __init__(self, name):
        self.name = name
        self.groups = {}
        self.current = None
        self.mat("Default")

    def mat(self, name):
        self.current = self.groups.setdefault(name, [])
        return self

    def tri(self, a, b, c, normals=None, colors=None, color=(1.0, 1.0, 1.0)):
        if normals is None:
            n = cross(sub(b, a), sub(c, a))
            if length(n) < 1e-9:
                return
            n = norm(n)
            normals = (n, n, n)
        if colors is None:
            colors = (color, color, color)
        self.current.append(((a, b, c), normals, colors))

    def poly(self, points, outward=None, color=(1.0, 1.0, 1.0), normal=None, colors=None):
        """A convex polygon, fan-triangulated. With outward, the winding is turned to face that way."""
        if len(points) < 3:
            return
        n = (0.0, 0.0, 0.0)
        for i in range(1, len(points) - 1):
            n = add(n, cross(sub(points[i], points[0]), sub(points[i + 1], points[0])))
        if outward is not None and dot(n, outward) < 0:
            points = list(reversed(points))
            if colors is not None:
                colors = list(reversed(colors))
            n = scale(n, -1)
        flat = norm(n) if normal is None else normal
        for i in range(1, len(points) - 1):
            cols = None if colors is None else (colors[0], colors[i], colors[i + 1])
            self.tri(points[0], points[i], points[i + 1], normals=(flat, flat, flat), colors=cols, color=color)

    def quad(self, a, b, c, d, outward=None, color=(1.0, 1.0, 1.0)):
        self.poly([a, b, c, d], outward, color)

    def count(self):
        return sum(len(g) for g in self.groups.values())

    def write(self):
        """Writes a binary glTF (.glb): one primitive per material slot, with normals and vertex colours.

        glTF is right-handed, Y up, in metres; Unreal's importer maps glTF (x, y, z) to its own (x, z, y) and
        metres to centimetres, so positions go out as (X, Z, Y) / 100 and each face's winding is reversed."""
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
                face = []
                fn = cross(sub(b, a), sub(c, a))
                ax, ay, az = abs(fn[0]), abs(fn[1]), abs(fn[2])
                for p, n, col in ((a, na, ca), (c, nc, cc), (b, nb, cb)):
                    # Texture coordinates: a box projection in metres, picked by the face's own facing (so the
                    # photographed Fab surfaces tile at a real-world size; the material's UVScale sets it).
                    if az >= ax and az >= ay:
                        uv = (p[0] / 100.0, p[1] / 100.0)
                    elif ax >= ay:
                        uv = (p[1] / 100.0, -p[2] / 100.0)
                    else:
                        uv = (p[0] / 100.0, -p[2] / 100.0)
                    key = (round(p[0], 2), round(p[1], 2), round(p[2], 2), round(n[0], 3), round(n[1], 3), round(n[2], 3),
                           round(col[0], 3), round(col[1], 3), round(col[2], 3), round(uv[0], 4), round(uv[1], 4))
                    i = index.get(key)
                    if i is None:
                        i = len(positions)
                        index[key] = i
                        positions.append((p[0] / 100.0, p[2] / 100.0, p[1] / 100.0))
                        nn = norm((n[0], n[2], n[1]))
                        normals.append(nn)
                        colors.append((clamp(col[0], 0, 1), clamp(col[1], 0, 1), clamp(col[2], 0, 1)))
                        uvs.append(uv)
                    face.append(i)
                indices.extend(face)
            materials.append({"name": material, "pbrMetallicRoughness": {"baseColorFactor": [1, 1, 1, 1]}})
            pos_bytes = struct.pack("<%df" % (3 * len(positions)), *[v for p in positions for v in p])
            nrm_bytes = struct.pack("<%df" % (3 * len(normals)), *[v for p in normals for v in p])
            col_bytes = struct.pack("<%df" % (3 * len(colors)), *[v for p in colors for v in p])
            uv_bytes = struct.pack("<%df" % (2 * len(uvs)), *[v for p in uvs for v in p])
            idx_bytes = struct.pack("<%dI" % len(indices), *indices)
            lo = [min(p[k] for p in positions) for k in range(3)]
            hi = [max(p[k] for p in positions) for k in range(3)]
            attributes = {}
            for key, data, extra in (("POSITION", pos_bytes, {"min": lo, "max": hi}), ("NORMAL", nrm_bytes, {}), ("COLOR_0", col_bytes, {})):
                view = add_view(data, 34962)
                accessor = {"bufferView": view, "componentType": 5126, "count": len(positions), "type": "VEC3"}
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
            "asset": {"version": "2.0", "generator": "Dodge Tools/make_temple.py"},
            "scene": 0,
            "scenes": [{"nodes": [0]}],
            "nodes": [{"name": self.name, "mesh": 0}],
            "meshes": [{"name": self.name, "primitives": primitives}],
            "materials": materials,
            "accessors": accessors,
            "bufferViews": views,
            "buffers": [{"byteLength": len(binary)}],
        }
        text = json.dumps(doc, separators=(",", ":")).encode("utf-8")
        while len(text) % 4:
            text += b" "
        while len(binary) % 4:
            binary.append(0)
        total = 12 + 8 + len(text) + 8 + len(binary)
        with open(path, "wb") as out:
            out.write(struct.pack("<III", 0x46546C67, 2, total))
            out.write(struct.pack("<II", len(text), 0x4E4F534A))
            out.write(text)
            out.write(struct.pack("<II", len(binary), 0x004E4942))
            out.write(binary)
        print("wrote %s: %d triangles, slots %s" % (path, self.count(), ", ".join(k for k, v in self.groups.items() if v)))


# --------------------------------------------------------------------------------------------- shape helpers

def chamfer_box(mesh, center, half, bevel, yaw=0.0, pitch=0.0, roll=0.0, color=(1, 1, 1), bevel_shade=0.7,
                bottom=False, top_only_bevel=False):
    """A box with chamfered edges. Bevel faces are darkened (bevel_shade), which reads like cavity shading."""
    hx, hy, hz = half
    b = min(bevel, hx * 0.45, hy * 0.45, hz * 0.45)

    def place(p):
        p = rot_x(p, roll)
        p = rot_y(p, pitch)
        p = rot_z(p, yaw)
        return add(p, center)

    corners = {}
    for sx in (-1, 1):
        for sy in (-1, 1):
            for sz in (-1, 1):
                bz = b if (sz > 0 or not top_only_bevel) else 0.0
                corners[(sx, sy, sz)] = {
                    "x": (sx * hx, sy * (hy - b), sz * (hz - bz)),
                    "y": (sx * (hx - b), sy * hy, sz * (hz - bz)),
                    "z": (sx * (hx - b), sy * (hy - b), sz * hz),
                }
    edge_color = tint(color, bevel_shade)

    def face(points, col):
        local_c = centroid(points)
        pts = [place(p) for p in points]
        out = sub(place(scale(local_c, 1.0)), center)
        mesh.poly(pts, outward=out if length(out) > 1e-6 else None, color=col)

    # Main faces.
    for sx in (-1, 1):
        face([corners[(sx, sy, sz)]["x"] for sy, sz in ((-1, -1), (1, -1), (1, 1), (-1, 1))], color)
    for sy in (-1, 1):
        face([corners[(sx, sy, sz)]["y"] for sx, sz in ((-1, -1), (1, -1), (1, 1), (-1, 1))], color)
    for sz in (-1, 1):
        if sz < 0 and not bottom:
            continue
        face([corners[(sx, sy, sz)]["z"] for sx, sy in ((-1, -1), (1, -1), (1, 1), (-1, 1))], color)
    if b <= 0:
        return
    # Edge chamfers.
    for sx in (-1, 1):
        for sy in (-1, 1):  # vertical edges
            face([corners[(sx, sy, -1)]["x"], corners[(sx, sy, -1)]["y"], corners[(sx, sy, 1)]["y"], corners[(sx, sy, 1)]["x"]], edge_color)
    for sz in (-1, 1):
        if sz < 0 and not bottom and top_only_bevel:
            continue
        for sx in (-1, 1):
            face([corners[(sx, -1, sz)]["x"], corners[(sx, 1, sz)]["x"], corners[(sx, 1, sz)]["z"], corners[(sx, -1, sz)]["z"]], edge_color)
        for sy in (-1, 1):
            face([corners[(-1, sy, sz)]["y"], corners[(1, sy, sz)]["y"], corners[(1, sy, sz)]["z"], corners[(-1, sy, sz)]["z"]], edge_color)
        for sx in (-1, 1):
            for sy in (-1, 1):
                c = corners[(sx, sy, sz)]
                face([c["x"], c["y"], c["z"]], edge_color)


def box(mesh, lo, hi, color=(1, 1, 1), bevel=0.0, bottom=True, **kw):
    center = ((lo[0] + hi[0]) * 0.5, (lo[1] + hi[1]) * 0.5, (lo[2] + hi[2]) * 0.5)
    half = ((hi[0] - lo[0]) * 0.5, (hi[1] - lo[1]) * 0.5, (hi[2] - lo[2]) * 0.5)
    chamfer_box(mesh, center, half, bevel, color=color, bottom=bottom, **kw)


def lathe(mesh, base, profile, segments=16, color=(1, 1, 1), smooth_normals=True, cap_top=True):
    """Surface of revolution round a vertical axis at base. profile: [(radius, height)] from the bottom up."""
    rings = []
    for r, h in profile:
        ring = []
        for k in range(segments):
            a = 2 * math.pi * k / segments
            ring.append((base[0] + r * math.cos(a), base[1] + r * math.sin(a), base[2] + h))
        rings.append(ring)
    for i in range(len(profile) - 1):
        r0, h0 = profile[i]
        r1, h1 = profile[i + 1]
        # Profile normal in the (r, h) plane.
        dr, dh = r1 - r0, h1 - h0
        pn_r, pn_h = dh, -dr
        ln = math.hypot(pn_r, pn_h) or 1.0
        pn_r, pn_h = pn_r / ln, pn_h / ln
        for k in range(segments):
            k1 = (k + 1) % segments
            a, b, c, d = rings[i][k], rings[i][k1], rings[i + 1][k1], rings[i + 1][k]
            if smooth_normals:
                def n_at(kk):
                    ang = 2 * math.pi * kk / segments
                    return norm((pn_r * math.cos(ang), pn_r * math.sin(ang), pn_h))
                na, nb = n_at(k), n_at(k1)
                if length(sub(a, d)) < 1e-6 and length(sub(b, c)) < 1e-6:
                    continue
                out = norm(sub(mix(a, c, 0.5), (base[0], base[1], mix(a, c, 0.5)[2])))
                tri_n = cross(sub(b, a), sub(c, a))
                if length(tri_n) < 1e-9:
                    tri_n = cross(sub(c, a), sub(d, a))
                if dot(tri_n, (na[0] + nb[0], na[1] + nb[1], na[2] + nb[2])) < 0:
                    a, b, c, d = b, a, d, c
                    na, nb = nb, na
                mesh.tri(a, b, c, normals=(na, nb, nb), color=color)
                mesh.tri(a, c, d, normals=(na, nb, na), color=color)
            else:
                mid = mix(a, c, 0.5)
                mesh.quad(a, b, c, d, outward=sub(mid, (base[0], base[1], mid[2])), color=color)
    if cap_top and profile[-1][0] > 0.01:
        top = rings[-1]
        mesh.poly(list(top), outward=(0, 0, 1), color=color)


def tube(mesh, path, radii, sides=7, color=(1, 1, 1), cap=True, colors=None):
    """A smooth tube along path (list of points) with a radius per point."""
    frames = []
    up_guess = (0.0, 0.0, 1.0)
    prev_side = None
    for i, p in enumerate(path):
        if i == 0:
            t = sub(path[1], path[0])
        elif i == len(path) - 1:
            t = sub(path[-1], path[-2])
        else:
            t = sub(path[i + 1], path[i - 1])
        t = norm(t)
        if prev_side is None:
            ref = up_guess if abs(dot(t, up_guess)) < 0.9 else (1.0, 0.0, 0.0)
            side = norm(cross(t, ref))
        else:
            side = norm(sub(prev_side, scale(t, dot(prev_side, t))))
        prev_side = side
        other = cross(t, side)
        frames.append((side, other))
    rings = []
    for i, p in enumerate(path):
        side, other = frames[i]
        ring = []
        for k in range(sides):
            a = 2 * math.pi * k / sides
            n = add(scale(side, math.cos(a)), scale(other, math.sin(a)))
            ring.append((add(p, scale(n, radii[i])), n))
        rings.append(ring)
    for i in range(len(path) - 1):
        col0 = colors[i] if colors else color
        col1 = colors[i + 1] if colors else color
        for k in range(sides):
            k1 = (k + 1) % sides
            (a, na), (b, nb) = rings[i][k], rings[i][k1]
            (c, nc), (d, nd) = rings[i + 1][k1], rings[i + 1][k]
            tri_n = cross(sub(b, a), sub(c, a))
            if dot(tri_n, add(na, nb)) < 0:
                mesh.tri(a, c, b, normals=(na, nc, nb), colors=(col0, col1, col0))
                mesh.tri(a, d, c, normals=(na, nd, nc), colors=(col0, col1, col1))
            else:
                mesh.tri(a, b, c, normals=(na, nb, nc), colors=(col0, col0, col1))
                mesh.tri(a, c, d, normals=(na, nc, nd), colors=(col0, col1, col1))
    if cap:
        end = [r[0] for r in rings[-1]]
        mesh.poly(end, outward=sub(path[-1], path[-2]), color=colors[-1] if colors else color)


def grid_surface(mesh, rows, colors=None, flip=False, slot_of=None):
    """rows[i][j]: points of a grid. Smooth normals from the grid, faces toward the side the normals point.
    slot_of(colours of a triangle) may pick each triangle's material slot."""
    n_i, n_j = len(rows), len(rows[0])
    normals = []
    for i in range(n_i):
        line = []
        for j in range(n_j):
            a = rows[min(i + 1, n_i - 1)][j]
            b = rows[max(i - 1, 0)][j]
            c = rows[i][min(j + 1, n_j - 1)]
            d = rows[i][max(j - 1, 0)]
            n = norm(cross(sub(c, d), sub(a, b)))
            if flip:
                n = scale(n, -1)
            line.append(n)
        normals.append(line)
    for i in range(n_i - 1):
        for j in range(n_j - 1):
            p = [rows[i][j], rows[i][j + 1], rows[i + 1][j + 1], rows[i + 1][j]]
            nn = [normals[i][j], normals[i][j + 1], normals[i + 1][j + 1], normals[i + 1][j]]
            cc = [colors[i][j], colors[i][j + 1], colors[i + 1][j + 1], colors[i + 1][j]] if colors else [(1, 1, 1)] * 4
            for (x, y, z) in ((0, 1, 2), (0, 2, 3)):
                tri_n = cross(sub(p[y], p[x]), sub(p[z], p[x]))
                if length(tri_n) < 1e-9:
                    continue
                if slot_of is not None:
                    mesh.mat(slot_of((cc[x], cc[y], cc[z])))
                if dot(tri_n, add(add(nn[x], nn[y]), nn[z])) < 0:
                    mesh.tri(p[x], p[z], p[y], normals=(nn[x], nn[z], nn[y]), colors=(cc[x], cc[z], cc[y]))
                else:
                    mesh.tri(p[x], p[y], p[z], normals=(nn[x], nn[y], nn[z]), colors=(cc[x], cc[y], cc[z]))


def extrude_xz(mesh, profile, y0, y1, color=(1, 1, 1)):
    """A prism: a convex polygon in the XZ plane, extruded from y0 to y1."""
    front = [(x, y0, z) for x, z in profile]
    back = [(x, y1, z) for x, z in profile]
    c = centroid(front + back)
    mesh.poly(front, outward=(0, -1, 0), color=color)
    mesh.poly(back, outward=(0, 1, 0), color=color)
    for i in range(len(profile)):
        j = (i + 1) % len(profile)
        q = [front[i], front[j], back[j], back[i]]
        mesh.poly(q, outward=sub(centroid(q), c), color=color)


# =============================================================================================== the pieces

GRANITE = (1.0, 1.0, 1.0)


def stone_tone(rng, cool=0.0):
    k = rng.gauss(1.0, 0.1)
    if rng.random() < 0.08:
        k *= 0.8
    if rng.random() < 0.06:
        k *= 1.15
    warm = rng.uniform(-0.05, 0.05) - cool
    return (clamp(k * (1 + warm), 0, 1.3), clamp(k, 0, 1.3), clamp(k * (1 - warm), 0, 1.3))


def paving():
    """The courtyard: granite setts in running bond, a central path of big slabs toward the hall, dark joints."""
    m = Mesh("Temple_Paving")
    rng = random.Random(11)
    x0, x1 = -3300.0, 2350.0
    y_edge = 1990.0
    path_half = 165.0
    joint = 1.8
    depth = 14.0

    def stone(xa, xb, ya, yb, col, bevel=1.4):
        cx, cy = (xa + xb) * 0.5, (ya + yb) * 0.5
        hx, hy = (xb - xa) * 0.5 - joint * 0.5, (yb - ya) * 0.5 - joint * 0.5
        if hx < 4 or hy < 4:
            return
        # A shade proud of the game's floor line, so nothing at Z = 5 can show through a tilted stone.
        top = FLOOR + 0.9 + rng.uniform(-0.3, 0.3)
        chamfer_box(m, (cx, cy, top - depth * 0.5), (hx, hy, depth * 0.5), bevel,
                    pitch=math.radians(rng.uniform(-0.2, 0.2)), roll=math.radians(rng.uniform(-0.2, 0.2)),
                    color=col, bevel_shade=0.8, top_only_bevel=True)

    def wear(x, y):
        """Darker, mossier near the railing and the terrace edge; paler down the middle where feet go."""
        d_edge = min(abs(abs(x) - HALF), abs(abs(y) - HALF))
        out = abs(x) > HALF or abs(y) > HALF
        k = 1.0
        g = 0.0
        if d_edge < 160:
            k *= 0.9 + 0.1 * d_edge / 160
            g += 0.05 * (1 - d_edge / 160)
        if out:
            k *= 0.95
            g += 0.03
        if abs(y) > y_edge - 200:
            g += 0.05 * (1 - (y_edge - abs(y)) / 200)
        return k, g

    # The courtyard and its path are flat: the photographed shrine paving (Fab) supplies the slabs and joints.
    # Vertex colour carries the wear: mossier near the railing and the terrace's edge.
    top = FLOOR + 0.9
    cell = 100.0

    def flat(slot, ya, yb):
        m.mat(slot)
        nx = int(math.ceil((x1 - x0) / cell))
        ny = max(1, int(math.ceil((yb - ya) / cell)))
        rows, cols = [], []
        for i in range(nx + 1):
            x = x0 + (x1 - x0) * i / nx
            row, crow = [], []
            for j in range(ny + 1):
                y = ya + (yb - ya) * j / ny
                row.append((x, y, top))
                k, g = wear(x, y)
                v = 0.92 + 0.16 * fbm(x / 900.0, y / 900.0, 3, seed=19)
                crow.append((k * v, k * v * (1 + g * 1.6), k * v * (1 - g)))
            rows.append(row)
            cols.append(crow)
        # Rows run along X and columns along Y, so the grid's own normals point down: flip them up.
        grid_surface(m, rows, cols, flip=True)

    flat("Path", -path_half, path_half)
    for side in (-1, 1):
        ya, yb = sorted((side * (path_half + 22), side * y_edge))
        flat("Field", ya, yb)
    m.mat("Kerb")
    for side in (-1, 1):
        x = x0
        while x < x1:
            d = rng.uniform(160, 260)
            xb = min(x + d, x1)
            ya, yb = sorted((side * path_half, side * (path_half + 22)))
            stone(x, xb, ya, yb, stone_tone(rng), bevel=1.2)
            x = xb
    # Fallen petals: drifts under the cherry trees and against the kerb, a light scatter everywhere else.
    m.mat("FallenPetal")
    trees = [(x, y) for x, y, _, _, _ in SAKURA_TERRACE]
    count = 0
    for attempt in range(60000):
        if count >= 14000:
            break
        x = rng.uniform(x0 + 50, x1 - 10)
        y = rng.uniform(-y_edge + 10, y_edge - 10)
        near_tree = min(math.hypot(x - tx, y - ty) for tx, ty in trees)
        edge = min(abs(abs(x) - HALF), abs(abs(y) - HALF))
        keep = 0.05 + 0.9 * math.exp(-(near_tree / 700.0) ** 2) + 0.5 * math.exp(-(edge / 90.0) ** 2)
        keep *= 0.6 + 0.8 * fbm(x / 600.0, y / 600.0, 3, seed=5)
        if rng.random() > keep:
            continue
        petal_on_floor(m, (x, y, FLOOR + 1.55), rng)
        count += 1
    print("fallen petals:", count)
    return m


def petal_on_floor(m, centre, rng):
    """A single fallen petal lying flat: a small notched oval, pale pink to white."""
    length_ = rng.uniform(2.4, 3.8)
    width = length_ * rng.uniform(0.55, 0.75)
    yaw = rng.uniform(0, 2 * math.pi)
    col = mix((1.0, 0.82, 0.86), (1.0, 0.95, 0.96), rng.random())
    col = tint(col, rng.uniform(0.85, 1.05))
    pts = []
    for k in range(6):
        a = 2 * math.pi * k / 6
        r = 1.0 if k != 0 else 0.7      # the notch at the tip
        pts.append(add(centre, rot_z((math.cos(a) * length_ * 0.5 * r, math.sin(a) * width * 0.5, rng.uniform(0, 0.15)), yaw)))
    m.poly(pts, outward=(0, 0, 1), color=col, normal=(0.0, 0.0, 1.0))


def giboshi(m, base, scale_=1.0):
    """The onion-shaped bronze finial on a main railing post."""
    s = scale_
    profile = [(7.5 * s, 0), (8.2 * s, 2 * s), (8.2 * s, 4 * s), (6.0 * s, 5 * s), (5.5 * s, 7 * s), (8.0 * s, 10 * s),
               (9.5 * s, 14 * s), (9.2 * s, 18 * s), (7.0 * s, 22 * s), (4.0 * s, 25.5 * s), (1.8 * s, 28 * s),
               (1.4 * s, 30 * s), (0.0, 33 * s)]
    lathe(m, base, profile, segments=14, cap_top=False)


def railing():
    """A low red-lacquered fence on a stone kerb along the edge of the play area, with a roped gate toward the hall."""
    m = Mesh("Temple_Railing")
    rng = random.Random(23)
    kerb_top = FLOOR + 24.0
    inner = HALF
    outer = HALF + 44.0
    mid = (inner + outer) * 0.5
    gate_half = 175.0

    # Kerb: long dressed blocks.
    m.mat("Kerb")
    for side in range(4):
        along = -outer
        while along < outer:
            ln = rng.uniform(170, 240)
            b = min(along + ln, outer)
            col = stone_tone(rng)
            if side < 2:
                sx = 1 if side == 0 else -1
                lo, hi = sorted((sx * inner, sx * outer))
                box(m, (lo, along + 0.8, FLOOR - 8), (hi, b - 0.8, kerb_top), color=col, bevel=2.5, bottom=False, bevel_shade=0.65)
            else:
                sy = 1 if side == 2 else -1
                lo, hi = sorted((sy * inner, sy * outer))
                box(m, (along + 0.8, lo, FLOOR - 8), (b - 0.8, hi, kerb_top), color=col, bevel=2.5, bottom=False, bevel_shade=0.65)
            along = b

    # Posts along each side, and the rails between them.
    post_h = 84.0
    top_rail_z = kerb_top + post_h - 8
    mid_rail_z = kerb_top + 44
    low_rail_z = kerb_top + 9
    spacing = 2 * mid / 14.0
    for side in range(4):
        horizontal = side >= 2
        sign = 1 if side in (0, 2) else -1
        gate = side == 0  # +X, toward the hall
        positions = [-mid + spacing * i for i in range(15)]
        if gate:
            positions = [p for p in positions if abs(p) > gate_half + 60] + [-gate_half, gate_half]
            positions.sort()

        def at(a, z):
            return (a, sign * mid, z) if horizontal else (sign * mid, a, z)

        m.mat("Lacquer")
        for p in positions:
            corner = abs(abs(p) - mid) < 1
            is_gate = gate and abs(abs(p) - gate_half) < 1
            w = 8.5 if corner or is_gate else 6.0
            h = post_h + (40 if is_gate else (6 if corner else 0))
            c = at(p, kerb_top + h * 0.5)
            chamfer_box(m, c, (w, w, h * 0.5), 1.2, color=(1, 1, 1), bevel_shade=0.8)
            if corner or is_gate or abs(p) < 1:
                m.mat("Bronze")
                lathe(m, at(p, kerb_top + h), [(w + 1.2, -6), (w + 1.2, 0)], segments=14, cap_top=False)
                giboshi(m, at(p, kerb_top + h), scale_=w / 7.0)
                m.mat("Lacquer")
            else:
                # A plain post ends in a small pyramid cap.
                top = kerb_top + h
                c0 = at(p, top)
                pts = [add(c0, d) for d in ((-w - 1, -w - 1, 0), (w + 1, -w - 1, 0), (w + 1, w + 1, 0), (-w - 1, w + 1, 0))]
                apex = add(c0, (0, 0, 5))
                for i in range(4):
                    m.poly([pts[i], pts[(i + 1) % 4], apex], outward=sub(centroid([pts[i], pts[(i + 1) % 4], apex]), add(c0, (0, 0, -3))))
        # Rails run between consecutive posts, except across the gate.
        spans = []
        for a, b in zip(positions, positions[1:]):
            if gate and a < 0 < b:
                continue
            spans.append((a, b))
        for a, b in spans:
            for z, hw, hh in ((top_rail_z, 5.0, 4.0), (mid_rail_z, 3.5, 2.5), (low_rail_z, 4.0, 3.0)):
                lo = at(a, z - hh)
                hi = at(b, z + hh)
                if horizontal:
                    box(m, (lo[0], lo[1] - hw, lo[2]), (hi[0], hi[1] + hw, hi[2]), bevel=1.0, bevel_shade=0.8)
                else:
                    box(m, (lo[0] - hw, lo[1], lo[2]), (hi[0] + hw, hi[1], hi[2]), bevel=1.0, bevel_shade=0.8)
            # Short struts between the top and middle rails.
            n = 3
            for k in range(1, n + 1):
                q = a + (b - a) * k / (n + 1)
                c = at(q, (top_rail_z + mid_rail_z) * 0.5)
                chamfer_box(m, c, (2.2, 2.2, (top_rail_z - mid_rail_z) * 0.5 - 3), 0.5)

        if gate:
            # A sacred straw rope (shimenawa) slung between the gate posts, with white paper streamers.
            m.mat("Rope")
            z0 = kerb_top + post_h + 22
            pts, radii = [], []
            for k in range(25):
                t = k / 24.0
                y = -gate_half + 2 * gate_half * t
                sag = 26 * (1 - (2 * t - 1) ** 2)
                pts.append((sign * mid, y, z0 - sag))
                radii.append(4.0 + 3.2 * (1 - (2 * t - 1) ** 2))
            for strand in range(2):
                twisted = []
                for k, p in enumerate(pts):
                    a = k * 1.2 + strand * math.pi
                    twisted.append((p[0] + math.cos(a) * radii[k] * 0.45, p[1], p[2] + math.sin(a) * radii[k] * 0.45))
                tube(m, twisted, [r * 0.75 for r in radii], sides=7, cap=True)
            m.mat("Paper")
            for t in (0.25, 0.5, 0.75):
                k = int(t * 24)
                top = pts[k]
                top = (top[0], top[1], top[2] - radii[k] * 0.6)
                # A zigzag strip, both faces.
                w, step = 6.0, 9.0
                zig = []
                for s in range(5):
                    off = (s % 2) * 6.0
                    zig.append((top[0] - 0.3, top[1] - w * 0.5 + off, top[2] - s * step))
                for s in range(4):
                    a0, a1 = zig[s], zig[s + 1]
                    quad = [a0, (a0[0], a0[1] + w, a0[2]), (a1[0], a1[1] + w, a1[2]), a1]
                    m.poly(quad, outward=(-1, 0, 0))
                    m.poly(list(reversed([(q[0] + 0.6, q[1], q[2]) for q in quad])), outward=(1, 0, 0))
    return m


STAIRS_X0 = 2250.0      # foot of the stairs (the Megascans Japanese Shrine Stairs, placed by the game)
STAIRS_HALF = 300.0     # half the flight's width: two copies of the scanned flight side by side


def podium_and_stairs():
    """The stone platform the hall stands on, and the cheek walls either side of the scanned stairs up to it."""
    m = Mesh("Temple_Podium")
    rng = random.Random(31)
    sx0 = STAIRS_X0
    px0, px1 = 2650.0, 4300.0
    py = 1350.0
    top = FLOOR + 150.0
    stair_half = STAIRS_HALF

    # Cheek walls either side of the stairs, sloped.
    m.mat("Kerb")
    for s in (-1, 1):
        lo, hi = sorted((s * stair_half, s * (stair_half + 55)))
        extrude_xz(m, [(sx0 - 30, FLOOR - 2), (px0 + 5, FLOOR - 2), (px0 + 5, top + 14), (px0 - 40, top + 14), (sx0 - 30, FLOOR + 30)],
                   lo, hi, color=stone_tone(rng))
    # Platform walls: two courses of large blocks and a coping on top, on the front, sides and back.
    m.mat("Granite")

    def course(z0, z1, inset, depth_, length_range, coping=False):
        segments = [
            ("x", px0 - inset, -py - inset, py + inset, -1),
            ("x", px1 + inset, -py - inset, py + inset, 1),
            ("y", py + inset, px0 - inset, px1 + inset, 1),
            ("y", -py - inset, px0 - inset, px1 + inset, -1),
        ]
        for axis, fixed, a0, a1, sgn in segments:
            a = a0
            while a < a1 - 1:
                ln = rng.uniform(*length_range)
                b = min(a + ln, a1)
                if a1 - b < length_range[0] * 0.5:
                    b = a1
                col = stone_tone(rng)
                if coping:
                    col = tint(col, 1.04)
                if axis == "x":
                    if sgn < 0 and abs((a + b) * 0.5) < stair_half - 40 and not coping:
                        a = b
                        continue
                    lo, hi = sorted((fixed, fixed - sgn * depth_))
                    box(m, (lo, a + 0.9, z0), (hi, b - 0.9, z1), color=col, bevel=3.0, bottom=False, bevel_shade=0.6)
                else:
                    lo, hi = sorted((fixed, fixed - sgn * depth_))
                    box(m, (a + 0.9, lo, z0), (b - 0.9, hi, z1), color=col, bevel=3.0, bottom=False, bevel_shade=0.6)
                a = b

    course(FLOOR - 10, FLOOR + 70, 0, 50, (150, 260))
    course(FLOOR + 70, top - 18, 0, 50, (130, 230))
    m.mat("Kerb")
    course(top - 18, top + 4, 7, 70, (120, 200), coping=True)
    # Gravel bed on top, and a slab path from the stairs to the hall's own steps.
    m.mat("Gravel")
    m.quad((px0, -py, top - 1), (px1, -py, top - 1), (px1, py, top - 1), (px0, py, top - 1), outward=(0, 0, 1))
    m.mat("Granite")
    x = px0 + 15
    while x < 2860:
        d = rng.uniform(70, 100)
        xb = min(x + d, 2860)
        box(m, (x + 1, -175, top - 8), (xb - 1, 175, top + 1.5), color=tint(stone_tone(rng), 1.04), bevel=2.0, bottom=False)
        x = xb
    return m


# ------------------------------------------------------------------------------------------------- the hall

HALL_XC = 3475.0
HALL_HX = 500.0        # half depth of the hall core (X)
HALL_HY = 950.0        # half width (Y)
DECK = FLOOR + 190.0   # the hall's raised wooden floor
PILLAR_TOP = DECK + 400.0


def hall():
    m = Mesh("Temple_Hall")
    rng = random.Random(41)
    xc, hx, hy = HALL_XC, HALL_HX, HALL_HY
    podium_top = FLOOR + 150.0
    xs = [xc - hx, xc - hx / 3, xc + hx / 3, xc + hx]
    ys = [-hy + 2 * hy * k / 5 for k in range(6)]
    r_pillar = 21.0

    # Deck and veranda.
    vx0, vx1 = xc - hx - 130, xc + hx + 120
    vy = hy + 125
    m.mat("Deck")
    box(m, (vx0, -vy, DECK - 14), (vx1, vy, DECK), bevel=2.0, bottom=False)
    # Deck boards: thin seams as slightly darker strips.
    for k in range(int((vx1 - vx0) / 24)):
        x = vx0 + 12 + k * 24
        m.quad((x - 0.6, -vy + 2, DECK + 0.15), (x + 0.6, -vy + 2, DECK + 0.15), (x + 0.6, vy - 2, DECK + 0.15), (x - 0.6, vy - 2, DECK + 0.15),
               outward=(0, 0, 1), color=(0.45, 0.45, 0.45))
    # Skirt under the deck, between the podium and the deck.
    m.mat("WoodDark")
    box(m, (vx0 + 25, -vy + 25, podium_top - 2), (vx1 - 25, vy - 25, DECK - 14), bottom=False)
    # Short posts under the veranda's edge.
    m.mat("Lacquer")
    for y in ys:
        for x in (vx0 + 10,):
            chamfer_box(m, (x, y, (podium_top + DECK - 14) * 0.5), (9, 9, (DECK - 14 - podium_top) * 0.5), 1.0)
    # Wooden steps from the podium up to the deck, at the front middle.
    m.mat("Wood")
    for k in range(3):
        z = podium_top + (DECK - podium_top) * (k + 1) / 3.5
        box(m, (vx0 - 110 + k * 32, -200, podium_top), (vx0 + 4, 200, z), bevel=1.5, bottom=False)
    m.mat("Lacquer")
    for s in (-1, 1):
        lo, hi = sorted((s * 200, s * 214))
        extrude_xz(m, [(vx0 - 116, podium_top), (vx0, podium_top), (vx0, DECK + 60), (vx0 - 116, podium_top + 52)], lo, hi)

    # Veranda railing.
    rail_z = DECK + 62
    m.mat("Lacquer")
    posts = []
    for y in [-vy + k * (2 * vy) / 12 for k in range(13)]:
        posts.append((vx0 + 6, y))
    for x in [vx0 + 6 + k * (vx1 - vx0 - 12) / 6 for k in range(1, 7)]:
        posts.append((x, -vy + 6))
        posts.append((x, vy - 6))
    for (x, y) in posts:
        if x < vx0 + 10 and abs(y) < 220:
            continue
        chamfer_box(m, (x, y, DECK + 32), (4.5, 4.5, 32), 0.8)
    for s in (-1, 1):
        for z, hh in ((rail_z, 3.5), (DECK + 30, 2.2)):
            # Front, either side of the steps.
            lo, hi = sorted((s * 214, s * (vy - 6)))
            box(m, (vx0 + 2, lo, z - hh), (vx0 + 10, hi, z + hh), bevel=0.8)
            # Sides.
            lo2, hi2 = sorted((s * (vy - 10), s * (vy - 2)))
            box(m, (vx0 + 6, lo2, z - hh), (vx1 - 6, hi2, z + hh), bevel=0.8)
    m.mat("Bronze")
    for s in (-1, 1):
        giboshi(m, (vx0 + 6, s * 214, DECK + 64), 0.8)
        giboshi(m, (vx0 + 6, s * (vy - 6), DECK + 64), 0.8)

    # Pillars on the perimeter, on round stone bases.
    for x in xs:
        for y in ys:
            if x not in (xs[0], xs[-1]) and y not in (ys[0], ys[-1]):
                continue
            m.mat("Kerb")
            lathe(m, (x, y, podium_top), [(30, 0), (31, 6), (27, 12), (25, 14)], segments=14, smooth_normals=False)
            m.mat("Lacquer")
            lathe(m, (x, y, podium_top + 14), [(r_pillar, 0), (r_pillar, PILLAR_TOP - podium_top - 14)], segments=16, cap_top=False)
            m.mat("Bronze")
            lathe(m, (x, y, DECK), [(r_pillar + 1.6, 0), (r_pillar + 1.6, 9)], segments=16, cap_top=False)

    # Walls between the pillars.
    def wall_panel(axis, fixed, a0, a1, kind, face_sign):
        """axis 'x': wall in the plane X = fixed spanning Y a0..a1; face_sign: which way it faces."""
        def pt(a, z, depth=0.0):
            return (fixed + face_sign * depth, a, z) if axis == "x" else (a, fixed + face_sign * depth, z)

        out = (face_sign, 0, 0) if axis == "x" else (0, face_sign, 0)
        lo_z, door_top, plaster_top = DECK, DECK + 270, PILLAR_TOP - 40
        if kind == "doors":
            # Recessed dark panel, then a lattice of thin bars in front of it.
            m.mat("WoodDark")
            m.poly([pt(a0, lo_z, -6), pt(a1, lo_z, -6), pt(a1, door_top, -6), pt(a0, door_top, -6)], outward=out)
            m.mat("Wood")
            n_v = max(2, int((a1 - a0) / 19))
            for k in range(n_v + 1):
                a = a0 + (a1 - a0) * k / n_v
                lo = pt(a - 1.5, lo_z + 8, -4)
                hi = pt(a + 1.5, door_top - 8, -1)
                box(m, tuple(min(lo[i], hi[i]) for i in range(3)), tuple(max(lo[i], hi[i]) for i in range(3)))
            n_h = int((door_top - lo_z - 16) / 19)
            for k in range(n_h + 1):
                z = lo_z + 8 + (door_top - lo_z - 16) * k / n_h
                lo = pt(a0, z - 1.5, -4)
                hi = pt(a1, z + 1.5, -1)
                box(m, tuple(min(lo[i], hi[i]) for i in range(3)), tuple(max(lo[i], hi[i]) for i in range(3)))
            # Frame round the doors and a centre stile.
            for (za, zb) in ((lo_z, lo_z + 9), (door_top - 9, door_top)):
                lo = pt(a0, za, -3)
                hi = pt(a1, zb, 1)
                box(m, tuple(min(lo[i], hi[i]) for i in range(3)), tuple(max(lo[i], hi[i]) for i in range(3)))
            mid = (a0 + a1) * 0.5
            lo = pt(mid - 4, lo_z, -3)
            hi = pt(mid + 4, door_top, 1)
            box(m, tuple(min(lo[i], hi[i]) for i in range(3)), tuple(max(lo[i], hi[i]) for i in range(3)))
        else:
            # Wooden boards below, white plaster above.
            m.mat("WallBoard")
            m.poly([pt(a0, lo_z, -4), pt(a1, lo_z, -4), pt(a1, lo_z + 120, -4), pt(a0, lo_z + 120, -4)], outward=out)
            m.mat("Plaster")
            m.poly([pt(a0, lo_z + 120, -6), pt(a1, lo_z + 120, -6), pt(a1, door_top, -6), pt(a0, door_top, -6)], outward=out)
            m.mat("Lacquer")
            lo = pt(a0, lo_z + 116, -5)
            hi = pt(a1, lo_z + 126, 2)
            box(m, tuple(min(lo[i], hi[i]) for i in range(3)), tuple(max(lo[i], hi[i]) for i in range(3)))
        # Plaster frieze above the doors, between the tie beams.
        m.mat("Plaster")
        m.poly([pt(a0, door_top, -6), pt(a1, door_top, -6), pt(a1, plaster_top, -6), pt(a0, plaster_top, -6)], outward=out)

    for i in range(5):
        a0, a1 = ys[i] + r_pillar, ys[i + 1] - r_pillar
        wall_panel("x", xs[0], a0, a1, "doors" if 1 <= i <= 3 else "plain", -1)
        wall_panel("x", xs[-1], a0, a1, "plain", 1)
    for i in range(3):
        a0, a1 = xs[i] + r_pillar, xs[i + 1] - r_pillar
        wall_panel("y", ys[0], a0, a1, "plain", -1)
        wall_panel("y", ys[-1], a0, a1, "doors" if i == 1 else "plain", 1)
    # The inside, seen through the lattice: dark.
    m.mat("WoodDark")
    box(m, (xs[0] + 10, ys[0] + 10, DECK), (xs[-1] - 10, ys[-1] - 10, PILLAR_TOP - 30), bottom=False)

    # Tie beams and the head beam all round, red, with gold caps on the ends that poke out past the corners.
    m.mat("Lacquer")
    for z0, z1, w in ((DECK + 270, DECK + 292, 11), (PILLAR_TOP - 40, PILLAR_TOP - 12, 13), (PILLAR_TOP - 12, PILLAR_TOP + 8, 17)):
        ext = 34
        box(m, (xs[0] - w, ys[0] - ext, z0), (xs[0] + w, ys[-1] + ext, z1), bevel=1.2)
        box(m, (xs[-1] - w, ys[0] - ext, z0), (xs[-1] + w, ys[-1] + ext, z1), bevel=1.2)
        box(m, (xs[0] - ext, ys[0] - w, z0), (xs[-1] + ext, ys[0] + w, z1), bevel=1.2)
        box(m, (xs[0] - ext, ys[-1] - w, z0), (xs[-1] + ext, ys[-1] + w, z1), bevel=1.2)
    m.mat("Gold")
    for x in (xs[0], xs[-1]):
        for y in (ys[0], ys[-1]):
            for z0, z1, w in ((DECK + 270, DECK + 292, 11), (PILLAR_TOP - 40, PILLAR_TOP - 12, 13)):
                for dx, dy in ((0, 1), (1, 0)):
                    sx = 1 if x > xc else -1
                    sy = 1 if y > 0 else -1
                    if dx:
                        box(m, (x + sx * 34 - 2 if sx > 0 else x - 34 - 2, y - w - 1, z0 - 1), (x + 34 + 2 if sx > 0 else x - 34 + 2, y + w + 1, z1 + 1))
                    else:
                        box(m, (x - w - 1, y + 34 - 2 if sy > 0 else y - 34 - 2, z0 - 1), (x + w + 1, y + 34 + 2 if sy > 0 else y - 34 + 2, z1 + 1))

    # Bracket sets on the pillars: a big block, a crossing arm, small blocks on the arm.
    m.mat("Lacquer")
    z = PILLAR_TOP + 8
    for x in xs:
        for y in ys:
            if x not in (xs[0], xs[-1]) and y not in (ys[0], ys[-1]):
                continue
            chamfer_box(m, (x, y, z + 10), (19, 19, 10), 2.0)
            on_x_wall = x in (xs[0], xs[-1])
            arm = (12, 62, 8) if on_x_wall else (62, 12, 8)
            chamfer_box(m, (x, y, z + 28), arm, 1.5)
            out_arm = (60, 11, 8) if on_x_wall else (11, 60, 8)
            sx = (1 if x > xc else -1) if on_x_wall else 0
            sy = 0 if on_x_wall else (1 if y > 0 else -1)
            chamfer_box(m, (x + sx * 30, y + sy * 30, z + 44), out_arm, 1.5)
            for k in (-1, 0, 1):
                bx = x + (0 if on_x_wall else k * 46)
                by = y + (k * 46 if on_x_wall else 0)
                chamfer_box(m, (bx, by, z + 44), (10, 10, 8), 1.5)
    roof(m)
    return m


def roof(m):
    """A hip-and-gable roof (irimoya): a hipped skirt with curving, upturned eaves, a steep gable roof on top,
    clay tiles as ribs, ridges with gold finials."""
    xc = HALL_XC
    ex, ey = HALL_HX + 285.0, HALL_HY + 285.0   # eave half sizes at the middle of each edge
    flare, lift = 55.0, 82.0                     # how much the corners swing out and up
    ze = PILLAR_TOP + 72.0                       # eave height at the middle of each edge
    tx, ty = 300.0, HALL_HY - 160.0              # where the hipped skirt meets the gable roof
    zm = ze + 330.0
    zr = zm + 300.0                              # the ridge
    thick = 26.0
    tile_spacing = 27.0
    rib = 4.2

    def g(t):
        # Concave: nearly flat at the eave, steeper toward the top.
        return t ** 1.55

    def rib_offset(a, fade):
        s = (a / tile_spacing) % 1.0
        bump = max(0.0, math.cos(2 * math.pi * (s - 0.5))) ** 1.5
        return rib * bump * fade

    def eave_point(edge, u):
        """edge: 0 front (-X), 1 back (+X), 2 left (-Y), 3 right (+Y); u in -1..1 along it."""
        k = abs(u) ** 3
        if edge == 0:
            return (xc - ex - flare * k, u * (ey + flare), ze + lift * k)
        if edge == 1:
            return (xc + ex + flare * k, u * (ey + flare), ze + lift * k)
        if edge == 2:
            return (xc + u * (ex + flare), -ey - flare * k, ze + lift * k)
        return (xc + u * (ex + flare), ey + flare * k, ze + lift * k)

    def top_point(edge, u):
        if edge == 0:
            return (xc - tx, u * ty, zm)
        if edge == 1:
            return (xc + tx, u * ty, zm)
        if edge == 2:
            return (xc + u * tx, -ty, zm)
        return (xc + u * tx, ty, zm)

    def surface(edge, u, t, with_ribs=True):
        e = eave_point(edge, u)
        p = top_point(edge, u)
        x = e[0] + (p[0] - e[0]) * t
        y = e[1] + (p[1] - e[1]) * t
        z = e[2] + (p[2] - e[2]) * g(t)
        if with_ribs:
            along = y if edge < 2 else x
            fade = smooth((1 - abs(u)) / 0.05)
            z += rib_offset(along, fade)
        return (x, y, z)

    m.mat("RoofTile")
    n_t = 26
    for edge in range(4):
        half_len = (ey + flare) if edge < 2 else (ex + flare)
        n_u = int(2 * half_len / 5.0)
        rows, cols = [], []
        for i in range(n_t + 1):
            t = i / n_t
            row, crow = [], []
            for j in range(n_u + 1):
                u = -1 + 2 * j / n_u
                row.append(surface(edge, u, t))
                # Lighter tile crowns, darker valleys; weathering toward the eave.
                along = row[-1][1] if edge < 2 else row[-1][0]
                s = (along / tile_spacing) % 1.0
                crown = max(0.0, math.cos(2 * math.pi * (s - 0.5)))
                k = 0.82 + 0.3 * crown - 0.08 * (1 - t)
                crow.append((k, k, k * 1.02))
            rows.append(row)
            cols.append(crow)
        grid_surface(m, rows, cols)
        # Fascia (the eave's edge) and the underside back to the wall.
        m.mat("Fascia")
        fascia_top, fascia_bot = [], []
        for j in range(n_u + 1):
            u = -1 + 2 * j / n_u
            p = surface(edge, u, 0.0, with_ribs=False)
            fascia_top.append(p)
            fascia_bot.append((p[0], p[1], p[2] - thick))
        outward = {0: (-1, 0, 0), 1: (1, 0, 0), 2: (0, -1, 0), 3: (0, 1, 0)}[edge]
        for j in range(n_u):
            m.quad(fascia_top[j], fascia_top[j + 1], fascia_bot[j + 1], fascia_bot[j], outward=outward)
        m.mat("Soffit")
        wall = []
        for j in range(n_u + 1):
            u = -1 + 2 * j / n_u
            if edge == 0:
                w = (xc - HALL_HX - 10, u * (HALL_HY + 10), PILLAR_TOP + 40)
            elif edge == 1:
                w = (xc + HALL_HX + 10, u * (HALL_HY + 10), PILLAR_TOP + 40)
            elif edge == 2:
                w = (xc + u * (HALL_HX + 10), -HALL_HY - 10, PILLAR_TOP + 40)
            else:
                w = (xc + u * (HALL_HX + 10), HALL_HY + 10, PILLAR_TOP + 40)
            wall.append(w)
        for j in range(n_u):
            m.quad(fascia_bot[j], fascia_bot[j + 1], wall[j + 1], wall[j], outward=(0, 0, -1))
        # Rafters under the eave, every 30 cm.
        m.mat("Lacquer")
        n_r = int(2 * (HALL_HY if edge < 2 else HALL_HX) / 30)
        for r in range(n_r + 1):
            u = (-1 + 2 * r / n_r) * 0.96
            j = int((u + 1) * 0.5 * n_u)
            a, b = fascia_bot[j], wall[j]
            pts = [a, b]
            tube(m, [add(a, (0, 0, -3.5)), add(b, (0, 0, -3.5))], [3.6, 3.6], sides=4, cap=True)
        m.mat("RoofTile")

    # Gable roof above the skirt: two steep concave slopes to the ridge, running along Y.
    gy = ty + 75.0
    n_s = 18
    n_y = int(2 * gy / 5.0)
    for side in (-1, 1):
        rows, cols = [], []
        for i in range(n_s + 1):
            s = i / n_s
            row, crow = [], []
            x = xc + side * (tx + 22) * (1 - s)
            z = zm - 14 + (zr - zm + 14) * (s ** 1.25)
            for j in range(n_y + 1):
                y = -gy + 2 * gy * j / n_y
                fade = smooth((gy - abs(y)) / 20.0)
                row.append((x, y, z + rib_offset(y, fade)))
                ss = (y / tile_spacing) % 1.0
                crown = max(0.0, math.cos(2 * math.pi * (ss - 0.5)))
                k = 0.82 + 0.3 * crown
                crow.append((k, k, k * 1.02))
            rows.append(row)
            cols.append(crow)
        # The grid's own normals point out on the +X slope and in on the -X one, so flip that one.
        grid_surface(m, rows, cols, flip=side < 0)
        # The gable roof's underside, so it is not see-through from below.
        m.mat("Soffit")
        m.quad((xc + side * (tx + 22), -gy, zm - 20), (xc + side * (tx + 22), gy, zm - 20), (xc, gy, zr - 8), (xc, -gy, zr - 8), outward=(0, 0, -1))
        m.mat("RoofTile")

    # Gable ends: white plaster triangles with red struts, dark barge boards, a gold pendant at the apex.
    for sy in (-1, 1):
        y = sy * (ty + 10)
        tri_pts = [(xc - tx - 10, y, zm - 10), (xc + tx + 10, y, zm - 10), (xc, y, zr - 18)]
        m.mat("Plaster")
        m.poly(tri_pts, outward=(0, sy, 0))
        m.mat("Lacquer")
        for k in (-1, 0, 1):
            x = xc + k * tx * 0.45
            ztop = zm - 10 + (zr - 18 - zm + 10) * (1 - abs(x - xc) / (tx + 10))
            box(m, (x - 5, y - (2 if sy > 0 else 6), zm - 10), (x + 5, y + (6 if sy > 0 else 2), ztop - 4))
        box(m, (xc - tx - 10, y - 4, zm - 14), (xc + tx + 10, y + 4, zm + 2))
        box(m, (xc - tx * 0.55, y - 4, zm + 95), (xc + tx * 0.55, y + 4, zm + 108))
        # Barge boards along the gable roof's edge.
        m.mat("Fascia")
        yb = sy * (gy - 2)
        for side in (-1, 1):
            path, radii = [], []
            for i in range(13):
                s = i / 12
                x = xc + side * (tx + 22) * (1 - s)
                z = zm - 14 + (zr - zm + 14) * (s ** 1.25)
                path.append((x, yb, z - 12))
            for a, b in zip(path, path[1:]):
                m.quad(add(a, (0, -sy * 5, 10)), add(b, (0, -sy * 5, 10)), add(b, (0, -sy * 5, -16)), add(a, (0, -sy * 5, -16)), outward=(0, sy, 0))
                m.quad(add(a, (0, sy * 5, 10)), add(b, (0, sy * 5, 10)), add(b, (0, sy * 5, -16)), add(a, (0, sy * 5, -16)), outward=(0, sy, 0))
                m.quad(add(a, (0, -sy * 5, -16)), add(b, (0, -sy * 5, -16)), add(b, (0, sy * 5, -16)), add(a, (0, sy * 5, -16)), outward=(0, 0, -1))
        m.mat("Gold")
        lathe(m, (xc, yb + sy * 6, zr - 60), [(0.0, -22), (10, -14), (14, 0), (10, 10), (0.0, 16)], segments=12)

    # Ridges: the main ridge along Y, descending ridges down the gable edges, hip ridges down the corners.
    m.mat("Ridge")
    ry = gy + 12
    box(m, (xc - 24, -ry, zr - 30), (xc + 24, ry, zr + 26), bevel=4.0)
    box(m, (xc - 30, -ry - 4, zr - 34), (xc + 30, ry + 4, zr - 20), bevel=2.0)
    tube(m, [(xc, -ry, zr + 26), (xc, ry, zr + 26)], [12, 12], sides=10)
    for sy in (-1, 1):
        for side in (-1, 1):
            path = []
            for i in range(10):
                s = i / 9
                x = xc + side * (tx + 22) * (1 - s)
                z = zm - 14 + (zr - zm + 14) * (s ** 1.25)
                path.append((x, sy * (gy - 14), z + 8))
            tube(m, path, [11] * len(path), sides=8)
    for edge_corner in ((-1, -1), (-1, 1), (1, -1), (1, 1)):
        sx, sy = edge_corner
        edge = 0 if sx < 0 else 1
        path = []
        for i in range(16):
            t = i / 15
            p = surface(edge, sy * 1.0, t, with_ribs=False)
            path.append(add(p, (0, 0, 9)))
        # The end of the hip ridge sweeps up past the eave corner.
        tip = add(path[0], (sx * 30, sy * 30, 26))
        tube(m, [tip] + path, [8] + [12] * len(path), sides=8)
    # Gold finials on the ends of the main ridge (shibi), and caps on the hip ridge ends.
    m.mat("Gold")
    for sy in (-1, 1):
        y = sy * (ry - 8)
        prof = [(xc - 26, zr + 20), (xc + 26, zr + 20), (xc + 22, zr + 70), (xc + 4, zr + 112), (xc - 10, zr + 96), (xc - 24, zr + 52)]
        lo, hi = sorted((y - 9, y + 9))
        extrude_xz(m, prof, lo, hi)
    for sx, sy in ((-1, -1), (-1, 1), (1, -1), (1, 1)):
        p = surface(0 if sx < 0 else 1, sy * 1.0, 0.0, with_ribs=False)
        tip = add(p, (sx * 30, sy * 30, 35))
        chamfer_box(m, tip, (9, 9, 9), 3.0, yaw=math.radians(45), bottom=True)


# ------------------------------------------------------------------------------------------- retaining walls

TERRACE_X0, TERRACE_X1, TERRACE_Y = -3300.0, 4500.0, 2000.0
WALL_DEPTH = 1900.0


def terrace_walls():
    """Battered dry-stone walls (ishigaki) dropping from the terrace's edge down into the forest."""
    m = Mesh("Temple_Walls")
    rng = random.Random(53)
    batter = 0.32           # outward per unit of drop, growing toward the bottom (a curved, fan-like slope)

    def offset(drop):
        return batter * drop + 0.00009 * drop * drop

    sides = [
        ("y", TERRACE_Y, TERRACE_X0, TERRACE_X1, 1),
        ("y", -TERRACE_Y, TERRACE_X0, TERRACE_X1, -1),
        ("x", TERRACE_X1, -TERRACE_Y, TERRACE_Y, 1),
        ("x", TERRACE_X0, -TERRACE_Y, TERRACE_Y, -1),
    ]
    m.mat("WallStone")
    for axis, fixed, a0, a1, sgn in sides:
        drop = 0.0
        row = 0
        while drop < WALL_DEPTH:
            h = rng.uniform(55, 80) + drop * 0.04
            mid_drop = drop + h * 0.5
            off = offset(mid_drop)
            tilt = math.atan(batter + 2 * 0.00009 * mid_drop)
            # The row runs a bit past the corners so the corners interlock.
            ext = offset(drop + h) + 40
            a = a0 - ext - rng.uniform(0, 60)
            while a < a1 + ext:
                ln = rng.uniform(80, 150) + drop * 0.05
                b = a + ln
                bulge = rng.uniform(0, 7)
                col = stone_tone(rng, cool=0.01)
                moss = rng.random() < 0.25
                if moss:
                    col = (col[0] * 0.8, col[1] * 0.92, col[2] * 0.7)
                depth_ = 60.0
                z = FLOOR - 12 - mid_drop
                cn = (a + b) * 0.5
                if axis == "y":
                    center = (cn, fixed + sgn * (off + bulge - depth_ * 0.5), z)
                    chamfer_box(m, center, ((b - a) * 0.5 - 1.5, depth_ * 0.5, h * 0.5 - 1.5), rng.uniform(5, 10),
                                roll=-sgn * tilt, color=col, bevel_shade=0.55, yaw=math.radians(rng.uniform(-1.5, 1.5)))
                else:
                    center = (fixed + sgn * (off + bulge - depth_ * 0.5), cn, z)
                    chamfer_box(m, center, (depth_ * 0.5, (b - a) * 0.5 - 1.5, h * 0.5 - 1.5), rng.uniform(5, 10),
                                pitch=sgn * tilt, color=col, bevel_shade=0.55, yaw=math.radians(rng.uniform(-1.5, 1.5)))
                a = b
            drop += h
            row += 1
    # Coping: dressed stones along the top edge.
    m.mat("Kerb")
    for axis, fixed, a0, a1, sgn in sides:
        a = a0 - 10
        while a < a1 + 10:
            b = min(a + rng.uniform(120, 200), a1 + 10)
            col = stone_tone(rng)
            if axis == "y":
                lo, hi = sorted((fixed - sgn * 15, fixed + sgn * 18))
                box(m, (a + 1, lo, FLOOR - 16), (b - 1, hi, FLOOR + 3), color=col, bevel=3, bottom=False, bevel_shade=0.6)
            else:
                lo, hi = sorted((fixed - sgn * 15, fixed + sgn * 18))
                box(m, (lo, a + 1, FLOOR - 16), (hi, b - 1, FLOOR + 3), color=col, bevel=3, bottom=False, bevel_shade=0.6)
            a = b
    # Paving between the courtyard's edge and the coping, outside the courtyard proper (the hall's flanks and back).
    m.mat("Joint")
    m.quad((2350, -TERRACE_Y + 10, FLOOR - 2), (TERRACE_X1 - 10, -TERRACE_Y + 10, FLOOR - 2), (TERRACE_X1 - 10, TERRACE_Y - 10, FLOOR - 2),
           (2350, TERRACE_Y - 10, FLOOR - 2), outward=(0, 0, 1))
    m.mat("Gravel")
    m.quad((2350, -TERRACE_Y + 10, FLOOR - 1), (TERRACE_X1 - 10, -TERRACE_Y + 10, FLOOR - 1), (TERRACE_X1 - 10, TERRACE_Y - 10, FLOOR - 1),
           (2350, TERRACE_Y - 10, FLOOR - 1), outward=(0, 0, 1))
    return m


# ---------------------------------------------------------------------------------------------------- land

def land_height(x, y):
    """The land's height under (x, y), matching land()."""
    cx = (TERRACE_X1 + TERRACE_X0) * 0.5
    ang = math.atan2(y, x - cx)
    c, s = math.cos(ang), math.sin(ang)
    ax = (TERRACE_X1 - TERRACE_X0) * 0.5 + 900
    ay = TERRACE_Y + 900
    r0 = 1.0 / max(abs(c) / ax, abs(s) / ay)
    r = math.hypot(x - cx, y)
    f = (max(r - r0, 0.0) / 420000.0) ** (1 / 1.6)
    drop = 2100 + 6000 * smooth(f * 12) + (f ** 1.2) * 60000
    hills = (fbm(x / 90000.0, y / 90000.0, 4, seed=3) - 0.5) * 30000 * smooth(f * 4)
    return FLOOR - drop + hills


def land():
    """The mountainside below the terrace: falling away from the wall foot into the valley, under the sea of cloud."""
    m = Mesh("Temple_Land")
    m.mat("Ground")
    n_a, n_r = 160, 40
    rows, cols = [], []
    for i in range(n_r + 1):
        f = i / n_r
        row, crow = [], []
        for j in range(n_a + 1):
            ang = 2 * math.pi * j / n_a
            # Start on a rounded rectangle just outside the wall foot.
            c, s = math.cos(ang), math.sin(ang)
            ax = (TERRACE_X1 - TERRACE_X0) * 0.5 + 900
            ay = TERRACE_Y + 900
            k = 1.0 / max(abs(c) / ax, abs(s) / ay)
            r0 = k
            r = r0 + (f ** 1.6) * 420000
            x = (TERRACE_X1 + TERRACE_X0) * 0.5 + c * r
            y = s * r
            drop = 2100 + 6000 * smooth(f * 12) + (f ** 1.2) * 60000
            hills = (fbm(x / 90000.0, y / 90000.0, 4, seed=3) - 0.5) * 30000 * smooth(f * 4)
            z = FLOOR - drop + hills
            row.append((x, y, z))
            g = 0.75 + 0.5 * fbm(x / 4000.0, y / 4000.0, 3, seed=9)
            crow.append((g * 0.95, g, g * 0.9))
        rows.append(row)
        cols.append(crow)
    grid_surface(m, rows, cols)
    return m


def cedar(m, base, height, rng):
    """A tall Japanese cedar: a straight trunk and a narrow, layered cone of dark foliage."""
    m.mat("CedarTrunk")
    tube(m, [base, add(base, (0, 0, height * 0.35))], [height * 0.018, height * 0.012], sides=5, cap=False)
    m.mat("Cedar")
    tiers = 4
    shade = rng.uniform(0.8, 1.15)
    for t in range(tiers):
        z0 = base[2] + height * (0.22 + 0.19 * t)
        z1 = base[2] + height * (0.22 + 0.19 * t + 0.36)
        r = height * 0.15 * (1 - t / (tiers + 0.5))
        sides = 7
        ring = []
        for k in range(sides):
            a = 2 * math.pi * k / sides + rng.uniform(-0.2, 0.2)
            rr = r * rng.uniform(0.8, 1.15)
            ring.append((base[0] + rr * math.cos(a), base[1] + rr * math.sin(a), z0 + rng.uniform(-0.03, 0.03) * height))
        apex = (base[0] + rng.uniform(-0.02, 0.02) * height, base[1] + rng.uniform(-0.02, 0.02) * height, z1)
        col = tint((1, 1, 1), shade * (0.85 + 0.1 * t))
        for k in range(sides):
            a, b = ring[k], ring[(k + 1) % sides]
            n_side = norm(add(sub(centroid([a, b]), (base[0], base[1], centroid([a, b])[2])), (0, 0, r * 0.6)))
            n_top = norm((0, 0, 1))
            out = sub(centroid([a, b, apex]), (apex[0], apex[1], z0))
            nrm = cross(sub(b, a), sub(apex, a))
            if dot(nrm, out) < 0:
                a, b = b, a
            m.tri(a, b, apex, normals=(n_side, n_side, n_top), color=col)
        m.poly(list(reversed(ring)), outward=(0, 0, -1), color=tint(col, 0.6))


def forest():
    """Cedar forest on the slopes below the terrace, thinning into the mist."""
    m = Mesh("Temple_Forest")
    rng = random.Random(61)
    land_mesh_seed = 3
    placed = 0
    for attempt in range(20000):
        if placed >= 1800:
            break
        ang = rng.uniform(0, 2 * math.pi)
        c, s = math.cos(ang), math.sin(ang)
        ax = (TERRACE_X1 - TERRACE_X0) * 0.5 + 900
        ay = TERRACE_Y + 900
        r0 = 1.0 / max(abs(c) / ax, abs(s) / ay)
        f = rng.random() ** 1.7 * 0.16
        r = r0 + (f ** 1.6) * 420000
        x = (TERRACE_X1 + TERRACE_X0) * 0.5 + c * r
        y = s * r
        # Never behind the camera, near the terrace.
        if x < TERRACE_X0 - 200 and abs(y) < TERRACE_Y + 2500 and r < r0 + 6000:
            continue
        drop = 2100 + 6000 * smooth(f * 12) + (f ** 1.2) * 60000
        hills = (fbm(x / 90000.0, y / 90000.0, 4, seed=land_mesh_seed) - 0.5) * 30000 * smooth(f * 4)
        z = FLOOR - drop + hills - 80
        h = rng.uniform(1800, 3200)
        # Close to the terrace they stay below the courtyard so they never wall it in.
        near = r - r0
        if near < 3000:
            h = min(h, (FLOOR - z) - rng.uniform(350, 1400))
            if h < 900:
                continue
        cedar(m, (x, y, z), h, rng)
        placed += 1
    print("cedars:", placed)
    return m


# ------------------------------------------------------------------------------------------------ the sakura

def sakura_tree(bark, bloom, base, rng, size=1.0, lean=(0.0, 0.0)):
    """A gnarled cherry tree: a short trunk splitting into spreading limbs, with blossom in irregular clusters
    at the ends (a lumpy core plus loose flower sprays, so the edges are broken and soft)."""
    clusters = []

    def grow(start, direction, length_, radius, depth):
        pts, radii = [start], [radius]
        p = start
        d = norm(direction)
        n_seg = 5 if depth < 2 else 4
        for k in range(n_seg):
            jitter = (rng.uniform(-0.35, 0.35), rng.uniform(-0.35, 0.35), rng.uniform(-0.15, 0.25))
            d = norm(add(d, jitter))
            # Limbs droop a little and then turn up at the end.
            d = norm(add(d, (0, 0, -0.08 if k < n_seg - 2 else 0.12)))
            p = add(p, scale(d, length_ / n_seg))
            pts.append(p)
            radii.append(radius * (1 - 0.45 * (k + 1) / n_seg))
        bark.mat("Bark")
        tube(bark, pts, radii, sides=7 if depth < 2 else 5, cap=True)
        if depth >= 2:
            # Blossom along the outer limbs too, not only at the tips.
            clusters.append((pts[-2], d, depth))
        if depth >= 4 or radius < 1.8 * size:
            clusters.append((p, d, depth))
            # A second cluster part-way along the last twigs.
            if rng.random() < 0.7:
                clusters.append((pts[len(pts) // 2], d, depth))
            return
        n_child = rng.choice([2, 2, 3]) if depth > 0 else rng.choice([3, 4, 4, 5])
        for c in range(n_child):
            if depth == 0:
                ang = 2 * math.pi * (c + rng.uniform(-0.2, 0.2)) / n_child
                spread = rng.uniform(0.75, 1.15)
                nd = norm((math.cos(ang) * spread + lean[0], math.sin(ang) * spread + lean[1], rng.uniform(0.55, 0.95)))
            else:
                side = norm(cross(d, (0, 0, 1)))
                if length(side) < 0.1:
                    side = (1, 0, 0)
                twist = rng.uniform(-1, 1)
                nd = norm(add(add(d, scale(side, twist * 0.9)), (rng.uniform(-0.3, 0.3), rng.uniform(-0.3, 0.3), rng.uniform(0.0, 0.35))))
            grow(p, nd, length_ * rng.uniform(0.6, 0.8), radius * rng.uniform(0.55, 0.7), depth + 1)

    trunk_h = rng.uniform(110, 170) * size
    trunk_dir = norm((lean[0] * 0.4 + rng.uniform(-0.15, 0.15), lean[1] * 0.4 + rng.uniform(-0.15, 0.15), 1.0))
    # Root flare.
    bark.mat("Bark")
    for k in range(5):
        a = 2 * math.pi * k / 5 + rng.uniform(-0.3, 0.3)
        root_end = add(base, (math.cos(a) * 55 * size, math.sin(a) * 55 * size, -6))
        tube(bark, [add(base, (0, 0, 30 * size)), add(base, (math.cos(a) * 22 * size, math.sin(a) * 22 * size, 6)), root_end],
             [12 * size, 9 * size, 3 * size], sides=5, cap=True)
    pts, radii = [base], [36 * size]
    p = base
    for k in range(4):
        p = add(p, scale(norm(add(trunk_dir, (rng.uniform(-0.2, 0.2), rng.uniform(-0.2, 0.2), 0))), trunk_h / 4))
        pts.append(p)
        radii.append(36 * size * (1 - 0.12 * (k + 1)))
    tube(bark, pts, radii, sides=9, cap=False)
    for c in range(rng.choice([3, 4, 4])):
        ang = 2 * math.pi * (c + rng.uniform(-0.25, 0.25)) / 4.0
        nd = norm((math.cos(ang) + lean[0], math.sin(ang) + lean[1], rng.uniform(0.6, 1.0)))
        grow(p, nd, rng.uniform(280, 380) * size, radii[-1] * rng.uniform(0.7, 0.85), 1)

    # Blossom: each branch tip carries a few overlapping soft puffs, with small ones round the edge to break the
    # outline. Normals lean toward the whole canopy's, so the crown lights as one soft mass; vertex colour
    # darkens the inside and underside (occlusion) and varies the pink from one clump to the next.
    bloom.mat("Blossom")
    tips = [c[0] for c in clusters]
    canopy = centroid(tips)
    canopy = (canopy[0], canopy[1], canopy[2] - 50 * size)
    reach = max(length(sub(p, canopy)) for p in tips) + 60 * size
    for (pos, d, depth) in clusters:
        base_col = mix((1.0, 0.86, 0.9), (0.95, 0.62, 0.74), rng.uniform(0.0, 1.0))
        for k in range(rng.randint(3, 5)):
            off = (rng.uniform(-45, 45) * size, rng.uniform(-45, 45) * size, rng.uniform(-5, 32) * size)
            r = rng.uniform(32, 56) * size
            puff(bloom, add(pos, off), r, r * rng.uniform(0.7, 0.88), canopy, reach, base_col, rng, rings=6, segments=10)
        for k in range(rng.randint(2, 4)):
            u = rng.uniform(-0.4, 1.0)
            th = rng.uniform(0, 2 * math.pi)
            sr = math.sqrt(1 - u * u)
            dirv = (sr * math.cos(th), sr * math.sin(th), u)
            r = rng.uniform(10, 20) * size
            puff(bloom, add(pos, scale(dirv, rng.uniform(55, 80) * size)), r, r * 0.85, canopy, reach,
                 tint(base_col, 1.04), rng, rings=4, segments=7)
    # Fill the gaps between neighbouring clumps so the crown reads as one cloud of blossom.
    for k in range(len(tips) // 2):
        a_, b_ = rng.sample(tips, 2)
        if length(sub(a_, b_)) > 260 * size:
            continue
        mid = add(mix(a_, b_, rng.uniform(0.35, 0.65)), (0, 0, rng.uniform(0, 25) * size))
        r = rng.uniform(38, 60) * size
        col = mix((1.0, 0.86, 0.9), (0.95, 0.62, 0.74), rng.uniform(0.0, 1.0))
        puff(bloom, mid, r, r * 0.78, canopy, reach, col, rng, rings=6, segments=10)


def puff(mesh, centre, r, rz, canopy, reach, col, rng, rings=6, segments=10):
    """One soft, lumpy blossom puff: a displaced sphere with canopy-blended normals and occlusion in its colour."""
    seed = rng.randint(0, 9999)
    grid = []
    for i in range(rings + 1):
        phi = math.pi * i / rings
        row = []
        for j in range(segments + 1):
            th = 2 * math.pi * j / segments
            dirv = (math.sin(phi) * math.cos(th), math.sin(phi) * math.sin(th), math.cos(phi))
            bump = 0.82 + 0.26 * value_noise(dirv[0] * 2.2 + dirv[2] * 1.3 + seed * 0.37, dirv[1] * 2.2 - dirv[2] * 0.7, seed=seed) \
                + 0.12 * value_noise(dirv[0] * 6.5 + seed * 0.11, dirv[1] * 6.5 + dirv[2] * 4.1, seed=seed + 7)
            p = add(centre, (dirv[0] * r * bump, dirv[1] * r * bump, dirv[2] * rz * bump))
            outward = norm(sub(p, canopy))
            n = norm(add(scale(dirv, 0.45), scale(outward, 0.55)))
            radial = clamp(length(sub(p, canopy)) / reach, 0.0, 1.0)
            ao = (0.5 + 0.5 * radial ** 1.3) * (0.82 + 0.18 * (dirv[2] * 0.5 + 0.5)) * (0.85 + 0.15 * (outward[2] * 0.5 + 0.5))
            row.append((p, n, tint(col, ao)))
        grid.append(row)
    for i in range(rings):
        for j in range(segments):
            a, b, c, d = grid[i][j], grid[i][j + 1], grid[i + 1][j + 1], grid[i + 1][j]
            for (x, y, z) in ((a, b, c), (a, c, d)):
                tri_n = cross(sub(y[0], x[0]), sub(z[0], x[0]))
                if length(tri_n) < 1e-6:
                    continue
                if dot(tri_n, add(x[1], add(y[1], z[1]))) < 0:
                    x, y, z = x, z, y
                mesh.tri(x[0], y[0], z[0], normals=(x[1], y[1], z[1]), colors=(x[2], y[2], z[2]))
    # Loose flowers standing proud of the puff, so its edge reads as many small blossoms, not as a cotton ball.
    flakes = int(10 + r * 0.35)
    for _ in range(flakes):
        dirv = norm((rng.uniform(-1, 1), rng.uniform(-1, 1), rng.uniform(-0.5, 1)))
        p = add(centre, (dirv[0] * r * 1.02, dirv[1] * r * 1.02, dirv[2] * rz * 1.02))
        outward = norm(sub(p, canopy))
        if dot(dirv, outward) < -0.1:
            continue
        n = norm(add(scale(dirv, 0.45), scale(outward, 0.55)))
        t1 = norm(cross(n, norm((rng.uniform(-1, 1), rng.uniform(-1, 1), rng.uniform(-1, 1)))))
        t2 = cross(n, t1)
        tilt = rng.uniform(0.3, 0.9)
        size = rng.uniform(3.5, 6)
        u = scale(norm(add(t1, scale(n, tilt))), size)
        v = scale(t2, size)
        radial = clamp(length(sub(p, canopy)) / reach, 0.0, 1.0)
        ao = (0.5 + 0.5 * radial ** 1.3) * rng.uniform(0.9, 1.03)
        c = tint((col[0], min(1.0, col[1] + rng.uniform(0, 0.05)), min(1.0, col[2] + rng.uniform(0, 0.04))), ao)
        # A single small triangle: at this size it reads as a flower, where a square read as confetti.
        mesh.tri(add(p, u), add(sub(p, scale(u, 0.5)), scale(v, 0.87)), sub(sub(p, scale(u, 0.5)), scale(v, 0.87)),
                 normals=(n, n, n), colors=(c, c, c))


SAKURA_TERRACE = [
    # (x, y, size, lean x, lean y): on the terrace, round the hall and along the courtyard's sides.
    (1800, -1720, 1.05, -0.1, 0.25), (1850, 1700, 1.0, -0.1, -0.25),
    (2900, -1690, 0.95, 0.0, 0.1), (3000, 1720, 1.1, 0.0, -0.1),
    (4100, -1650, 1.0, 0.1, 0.0), (4150, 1680, 0.9, 0.1, 0.0),
]


def sakura():
    bark = Mesh("Temple_SakuraBark")
    bloom = Mesh("Temple_SakuraBlossom")
    rng = random.Random(71)
    for x, y, size, lx, ly in SAKURA_TERRACE:
        sakura_tree(bark, bloom, (x, y, FLOOR - 2), rng, size, (lx, ly))
    # Trees on the slope below the walls (none for now: the sea of cloud hides them).
    for k in range(0):
        side = rng.choice([-1, 1])
        x = rng.uniform(-400, 6000)
        if k % 5 == 4:
            # Some beyond the back of the terrace, behind the hall.
            x = TERRACE_X1 + rng.uniform(1000, 1800)
            y = rng.uniform(-2500, 2500)
        else:
            y = side * (TERRACE_Y + rng.uniform(1000, 1700))
        z = land_height(x, y) - 30
        size = rng.uniform(1.2, 1.6)
        sakura_tree(bark, bloom, (x, y, z), rng, size, (0.0, -side * 0.1))
    return [bark, bloom]


# ---------------------------------------------------------------------------------------------- mountains

def mountains():
    """Ranges of mountains in a horseshoe round the temple, in layers that fade into the haze."""
    m = Mesh("Temple_Mountains")
    layers = [
        # (distance, depth, crest height range, base, angular span (deg), seed, snow line, forest)
        (240000.0, 120000.0, (-6000.0, 22000.0), -60000.0, 150, 1, None, True),
        (520000.0, 220000.0, (8000.0, 70000.0), -70000.0, 160, 2, None, True),
        (1050000.0, 400000.0, (60000.0, 190000.0), -80000.0, 170, 3, 150000.0, False),
        (2000000.0, 600000.0, (140000.0, 330000.0), -90000.0, 175, 4, 230000.0, False),
    ]
    for dist, depth, (h0, h1), base_z, span, seed, snow, forest_ in layers:
        n_a = 360
        n_r = 14
        rows, cols = [], []
        slots = []
        for i in range(n_r + 1):
            f = i / n_r     # 0 near edge, 1 far edge
            row, crow = [], []
            for j in range(n_a + 1):
                a = math.radians(-span + 2 * span * j / n_a)
                crest = h0 + (h1 - h0) * ridged(j / n_a * 7.0, seed * 3.1, 5, seed)
                # Big peaks here and there.
                crest += (h1 - h0) * 0.35 * smooth((fbm(j / n_a * 3.0, seed * 1.7, 3, seed + 5) - 0.55) * 4)
                across = 1 - abs(2 * f - 1)
                shape = across ** 0.8
                rough_ = (ridged(j / n_a * 28.0, f * 3 + seed, 4, seed + 9) - 0.5) * (h1 - h0) * 0.18 * across
                z = base_z + (crest - base_z) * shape + rough_
                r = dist + depth * (f - 0.5)
                # Shift the near layers sideways so they never sit right behind the temple.
                x, y = r * math.cos(a), r * math.sin(a)
                row.append((x, y, z))
                if snow is not None:
                    line = snow + (fbm(j / n_a * 40, f * 5, 3, seed + 2) - 0.5) * 50000
                    w = smooth((z - line) / 15000.0)
                    crow.append(mix((0.75, 0.77, 0.82), (1.0, 1.0, 1.0), w) if w < 0.5 else (1.0, 1.0, 1.0 - 0.001 * w))
                elif forest_:
                    k = 0.8 + 0.4 * fbm(j / n_a * 60, f * 9, 3, seed + 4)
                    crow.append((k * 0.9, k, k * 0.95))
                else:
                    crow.append((1, 1, 1))
            rows.append(row)
            cols.append(crow)
        m.mat("Forest" if forest_ else "Rock")
        if snow is not None:
            # Snow where every corner is above the snow line (marked by a pure white vertex colour).
            grid_surface(m, rows, cols, slot_of=lambda cc: "Snow" if all(c[0] >= 0.999 for c in cc) else "Rock")
        else:
            grid_surface(m, rows, cols)
    return m


def mist():
    """Long, soft sheets of mist lying in the valleys round the terrace (crossed quads at a few heights)."""
    m = Mesh("Temple_Mist")
    rng = random.Random(83)
    m.mat("Mist")
    for k in range(40):
        ang = rng.uniform(-math.pi * 0.75, math.pi * 0.75)
        r = rng.uniform(5500, 30000)
        cx, cy = 600 + r * math.cos(ang), r * math.sin(ang)
        z = FLOOR - rng.uniform(1500, 6000)
        w = rng.uniform(5000, 14000)
        d = rng.uniform(2500, 6000)
        yaw = ang + math.pi * 0.5 + rng.uniform(-0.3, 0.3)
        pts = [rot_z(p, yaw) for p in ((-w, -d, 0), (w, -d, 0), (w, d, 0), (-w, d, 0))]
        pts = [add(p, (cx, cy, z)) for p in pts]
        # Alpha (vertex colour) fades the edges: a centre vertex at full strength.
        centre = (cx, cy, z)
        for i in range(4):
            a, b = pts[i], pts[(i + 1) % 4]
            m.tri(a, b, centre, normals=((0, 0, 1),) * 3, colors=((0, 0, 0), (0, 0, 0), (1, 1, 1)))
    return m


# Two small open pavilions either side of the approach to the stairs. Their roofs are the Megascans Modular Shrine
# Roof kit (four "Bottom" corner pieces turned about the apex, placed by the game); this is everything under them.
PAVILIONS = [(2050.0, -1000.0), (2050.0, 1000.0)]
PAVILION_ROOF_Z = FLOOR + 375.0   # where the kit pieces' origin sits; their apex is 84 cm above it


def pavilions():
    m = Mesh("Temple_Pavilions")
    for cx, cy in PAVILIONS:
        m.mat("Kerb")
        chamfer_box(m, (cx, cy, FLOOR + 9), (205, 205, 10), 2.5, color=(0.95, 0.95, 0.95))
        chamfer_box(m, (cx, cy, FLOOR + 22), (190, 190, 4), 1.5, color=(0.9, 0.9, 0.9))
        post_top = PAVILION_ROOF_Z - 30.0
        for sx in (-1, 1):
            for sy in (-1, 1):
                x, y = cx + sx * 150, cy + sy * 150
                m.mat("Kerb")
                lathe(m, (x, y, FLOOR + 26), [(19, 0), (20, 5), (16, 10), (15, 12)], segments=12, smooth_normals=False)
                m.mat("Lacquer")
                lathe(m, (x, y, FLOOR + 38), [(12.5, 0), (12.5, post_top - FLOOR - 38)], segments=14, cap_top=False)
                m.mat("Bronze")
                lathe(m, (x, y, FLOOR + 38), [(14, 0), (14, 7)], segments=14, cap_top=False)
        # Tie beams round the post heads, with a lower rail, and a bracket block on each post.
        m.mat("Lacquer")
        for z0, z1 in ((post_top - 26, post_top), (post_top - 70, post_top - 60)):
            for s in (-1, 1):
                box(m, (cx - 172, cy + s * 150 - 7, z0), (cx + 172, cy + s * 150 + 7, z1), bevel=1.0)
                box(m, (cx + s * 150 - 7, cy - 172, z0), (cx + s * 150 + 7, cy + 172, z1), bevel=1.0)
        for sx in (-1, 1):
            for sy in (-1, 1):
                chamfer_box(m, (cx + sx * 150, cy + sy * 150, post_top + 8), (16, 16, 9), 1.5)
        # A dark ceiling under the roof (the kit's pieces are open underneath) and the finial on top.
        m.mat("Soffit")
        m.quad((cx - 175, cy - 175, PAVILION_ROOF_Z + 2), (cx + 175, cy - 175, PAVILION_ROOF_Z + 2),
               (cx + 175, cy + 175, PAVILION_ROOF_Z + 2), (cx - 175, cy + 175, PAVILION_ROOF_Z + 2), outward=(0, 0, -1))
        m.mat("Bronze")
        apex = PAVILION_ROOF_Z + 80.0
        lathe(m, (cx, cy, apex), [(0.0, 0), (24, 0), (24, 8), (14, 14), (10, 30), (16, 38), (16, 44), (8, 50), (11, 58),
                                  (14, 70), (10, 82), (3, 92), (0.0, 96)], segments=16)
    return m


def main():
    pieces = [paving(), railing(), podium_and_stairs(), hall(), terrace_walls(), land(), forest(), mountains(), pavilions()]
    # The cherry trees are the Fab model now (placed by the game at SAKURA_TERRACE); sakura() is kept for reference.
    for p in pieces:
        p.write()


if __name__ == "__main__":
    main()
