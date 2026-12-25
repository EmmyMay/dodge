#!/usr/bin/env python3
"""
Kaede's katana and its saya (scabbard), as OBJ files with one material group per part (plain python3, no engine).

  HeroPropSource/SM_Katana.obj   pivot at the centre of the grip, the blade along +X, edge down (-Z), spine up;
                                 ~100 cm long: grip 26, tsuba, habaki, a 70 cm blade with a gentle curve (sori).
                                 Groups: Steel (the flat of the blade and the spine), Edge (the polished hamon
                                 strip along the edge), Wrap (the tsuka's cord), Fitting (tsuba, kashira, fuchi),
                                 Gold (the habaki collar).
  HeroPropSource/SM_Saya.obj     the body along +X following the blade's curve, its mouth (koiguchi) 13.8 cm out
                                 from the pivot: the pivot is where the sheathed katana's pivot goes, so the katana
                                 attached to the saya with no offset sits with its tsuba against the mouth (the game
                                 does exactly that). Groups: Lacquer, Fitting, Wrap (the cord band).

Units are centimetres, Z up. Every face has its own normal (flat shading), which suits polished steel and lacquer.
Our own geometry: these files are committed (unlike the Mixamo characters).

Run:  python3 -I Tools/make_hero_props.py   then import with Tools/import_hero.py (it imports these too).
"""

import math
import os

OUT = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "HeroPropSource")

GRIP_HALF = 13.0
TSUBA = (13.0, 13.8)
HABAKI = (13.8, 16.5)
BLADE = (16.5, 86.0)
SORI = 1.8           # cm the spine rises at the tip
KISSAKI = 0.09       # the last 9% of the blade curves up into the point


class Obj:
    def __init__(self, name):
        self.name = name
        self.verts = []
        self.groups = {}  # material -> list of faces (vertex index lists, counter-clockwise from outside)

    def face(self, material, points, centre=None):
        """Adds a polygon; with centre, it is turned to face away from it."""
        if centre is not None:
            n = normal(points)
            mid = tuple(sum(p[k] for p in points) / len(points) for k in range(3))
            if dot(n, sub(mid, centre)) < 0:
                points = list(reversed(points))
        base = len(self.verts)
        self.verts += points
        self.groups.setdefault(material, []).append(list(range(base, base + len(points))))

    def write(self, shift_x=0.0):
        """Writes the OBJ, every vertex moved shift_x along X (to put the pivot elsewhere)."""
        self.verts = [(v[0] + shift_x, v[1], v[2]) for v in self.verts]
        os.makedirs(OUT, exist_ok=True)
        path = os.path.join(OUT, self.name + ".obj")
        lines = ["# Dodge hero prop, made by Tools/make_hero_props.py", "o " + self.name]
        for v in self.verts:
            lines.append("v %.4f %.4f %.4f" % v)
        faces = [(m, f) for m in self.groups for f in self.groups[m]]
        for _, f in faces:
            lines.append("vn %.4f %.4f %.4f" % normal([self.verts[i] for i in f]))
        for v in self.verts:
            lines.append("vt %.4f %.4f" % (v[0] * 0.01, v[2] * 0.01))
        n = 0
        for material in self.groups:
            lines.append("usemtl " + material)
            for f in self.groups[material]:
                n += 1
                lines.append("f " + " ".join("%d/%d/%d" % (i + 1, i + 1, n) for i in f))
        with open(path, "w") as out:
            out.write("\n".join(lines) + "\n")
        print("wrote %s (%d faces, %s)" % (path, n, ", ".join(sorted(self.groups))))


def sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def normal(points):
    nx = ny = nz = 0.0
    for i in range(len(points)):
        x0, y0, z0 = points[i]
        x1, y1, z1 = points[(i + 1) % len(points)]
        nx += (y0 - y1) * (z0 + z1)
        ny += (z0 - z1) * (x0 + x1)
        nz += (x0 - x1) * (y0 + y1)
    length = math.sqrt(nx * nx + ny * ny + nz * nz) or 1.0
    return (nx / length, ny / length, nz / length)


def curve(x):
    """Height of the spine above the grip's axis at x (the blade's curve; 0 at the habaki)."""
    s = max(0.0, (x - BLADE[0]) / (BLADE[1] - BLADE[0]))
    return SORI * s ** 1.6


def loft(obj, rings, material_of, close_start=True, close_end=True, cap_material=None):
    """rings: list of (centre, [points round it]); joins ring i to i+1, face by face."""
    for (c0, r0), (c1, r1) in zip(rings, rings[1:]):
        mid = tuple((c0[k] + c1[k]) / 2 for k in range(3))
        n = len(r0)
        for j in range(n):
            quad = [r0[j], r0[(j + 1) % n], r1[(j + 1) % n], r1[j]]
            if quad[2] == quad[3]:
                quad = quad[:3]
            obj.face(material_of(j), quad, mid)
    for closed, (c, ring), step in ((close_start, rings[0], 1), (close_end, rings[-1], -1)):
        if closed:
            inner = rings[1][0] if step == 1 else rings[-2][0]
            outside = tuple(2 * c[k] - inner[k] for k in range(3))
            obj.face(cap_material or material_of(0), list(ring), tuple(2 * c[k] - outside[k] for k in range(3)))


def ellipse_ring(x, cy, cz, ry, rz, segments, x_tilt=0.0):
    return (x, cy, cz), [(x, cy + ry * math.cos(2 * math.pi * i / segments), cz + rz * math.sin(2 * math.pi * i / segments))
                         for i in range(segments)]


def katana():
    obj = Obj("SM_Katana")
    # Grip (tsuka): slightly waisted, oval (taller than wide), the cord in a diamond pattern of facets.
    rings = []
    for i in range(11):
        x = -GRIP_HALF + 2 * GRIP_HALF * i / 10
        waist = 1.0 - 0.06 * math.sin(math.pi * i / 10)
        c, pts = ellipse_ring(x, 0.0, 0.0, 1.35 * waist, 1.65 * waist, 10)
        # the cord's diamonds: every other ring twisted half a step
        if i % 2:
            pts = [(x, 1.35 * waist * math.cos(2 * math.pi * (k + 0.5) / 10), 1.65 * waist * math.sin(2 * math.pi * (k + 0.5) / 10))
                   for k in range(10)]
        rings.append((c, pts))
    for (c0, r0), (c1, r1) in zip(rings, rings[1:]):
        mid = tuple((c0[k] + c1[k]) / 2 for k in range(3))
        for j in range(10):
            obj.face("Wrap", [r0[j], r0[(j + 1) % 10], r1[(j + 1) % 10]], mid)
            obj.face("Wrap", [r0[j], r1[(j + 1) % 10], r1[j]], mid)
    # Kashira (pommel cap) and fuchi (collar at the tsuba end).
    loft(obj, [ellipse_ring(-GRIP_HALF - 1.0, 0, 0, 1.2, 1.5, 12), ellipse_ring(-GRIP_HALF - 0.6, 0, 0, 1.45, 1.75, 12),
               ellipse_ring(-GRIP_HALF + 0.2, 0, 0, 1.42, 1.72, 12)], lambda j: "Fitting")
    loft(obj, [ellipse_ring(GRIP_HALF - 1.2, 0, 0, 1.42, 1.72, 12), ellipse_ring(TSUBA[0], 0, 0, 1.5, 1.85, 12)],
         lambda j: "Fitting")
    # Tsuba: an oval guard with a rounded rim (a disc in YZ, 0.8 cm thick).
    loft(obj, [ellipse_ring(TSUBA[0], 0, 0.15, 3.3, 3.8, 24), ellipse_ring(TSUBA[0] + 0.15, 0, 0.15, 3.6, 4.1, 24),
               ellipse_ring(TSUBA[1] - 0.15, 0, 0.15, 3.6, 4.1, 24), ellipse_ring(TSUBA[1], 0, 0.15, 3.3, 3.8, 24)],
         lambda j: "Fitting")
    # Habaki: the gold collar.
    loft(obj, [ellipse_ring(HABAKI[0], 0, 0.1, 0.62, 1.75, 8), ellipse_ring(HABAKI[1], 0, 0.15, 0.55, 1.62, 8)],
         lambda j: "Gold")
    # Blade: a shinogi-zukuri section (spine, ridge line, edge) lofted along the curve, closing to a point.
    samples = 40
    rings = []
    for i in range(samples + 1):
        s = i / samples
        x = BLADE[0] + (BLADE[1] - BLADE[0]) * s
        top = 1.55 + curve(x)
        width = 3.1 + (2.45 - 3.1) * min(1.0, s / (1 - KISSAKI))
        thick = 0.72 + (0.5 - 0.72) * s
        if s > 1 - KISSAKI:
            k = (s - (1 - KISSAKI)) / KISSAKI
            width *= math.sqrt(max(0.0, 1 - k * k))  # the point: the edge sweeps up into the spine
            thick *= 1 - 0.7 * k
            top -= 0.15 * k
        bottom = top - max(width, 0.02)
        ridge = top - 0.32 * max(width, 0.02)
        hamon = ridge - 0.45 * (ridge - bottom)
        half = thick / 2
        pts = [(x, 0.0, top), (x, half * 0.65, top - 0.08 * width), (x, half, ridge), (x, half * 0.55, hamon),
               (x, 0.03, bottom), (x, -0.03, bottom), (x, -half * 0.55, hamon), (x, -half, ridge),
               (x, -half * 0.65, top - 0.08 * width)]
        rings.append(((x, 0.0, (top + bottom) / 2), pts))
    edge_faces = {3, 4, 5}  # the strips from the hamon line to the edge, both sides

    def blade_material(j):
        return "Edge" if j in edge_faces else "Steel"
    loft(obj, rings, blade_material, close_start=True, close_end=False, cap_material="Steel")
    obj.write()


def saya():
    obj = Obj("SM_Saya")
    length = BLADE[1] - TSUBA[1] + 1.5
    samples = 30
    rings = []
    for i in range(samples + 1):
        s = i / samples
        x = length * s
        kx = x + TSUBA[1]  # the same point along the sheathed blade
        centre_z = 1.55 + curve(kx) - 1.55 + 0.05
        half_h = 2.05 - 0.35 * s
        half_w = 1.25 - 0.2 * s
        if s > 0.97:
            k = (s - 0.97) / 0.03
            half_h *= 1 - 0.25 * k
            half_w *= 1 - 0.25 * k
        c, pts = ellipse_ring(x, 0.0, centre_z, half_w, half_h, 14)
        rings.append((c, pts))
    # Body: lacquer; the mouth ring (koiguchi, first 1.2 cm) and the end cap (kojiri, last 2.5 cm) are fittings.
    cut_mouth = 1
    cut_end = samples - 1
    loft(obj, rings[:cut_mouth + 1], lambda j: "Fitting", close_start=True, close_end=False)
    loft(obj, rings[cut_mouth:cut_end + 1], lambda j: "Lacquer", close_start=False, close_end=False)
    loft(obj, rings[cut_end:], lambda j: "Fitting", close_start=False, close_end=True)
    # The cord band (sageo wrapped round the saya near the mouth) and the kurikata knob on the side it is tied to.
    band = [ellipse_ring(x, 0, curve(x + TSUBA[1]) + 0.05, 1.32, 2.12, 14) for x in (9.0, 9.4, 11.6, 12.0)]
    loft(obj, band, lambda j: "Wrap", close_start=True, close_end=True)
    kx0, kx1 = 6.0, 8.2
    knob = [((kx0 + kx1) / 2, 1.25, 0.0)]
    corners = [(kx0, 1.15, -0.55), (kx1, 1.15, -0.55), (kx1, 1.15, 0.55), (kx0, 1.15, 0.55)]
    outer = [(x, 1.85, z * 0.8) for x, _, z in corners]
    centre = ((kx0 + kx1) / 2, 1.0, 0.0)
    for j in range(4):
        obj.face("Fitting", [corners[j], corners[(j + 1) % 4], outer[(j + 1) % 4], outer[j]], centre)
    obj.face("Fitting", outer, centre)
    obj.write(shift_x=TSUBA[1])  # built from the mouth; the pivot goes 13.8 cm outside it, at the katana's pivot


if __name__ == "__main__":
    katana()
    saya()
