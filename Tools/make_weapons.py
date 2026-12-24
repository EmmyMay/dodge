"""
Builds the ninja weapon models as OBJ files (plain python3, no engine needed):

  WeaponSource/<Weapon>_<Part>.obj   one object per file, named like the file.

Parts take different materials in the game: Steel (the blade body), Edge (the ground, polished bevel that
catches the light and carries the weapon's colour), Wrap (cord on a grip, the raised hub).

Units are centimetres, Z up. Star weapons lie flat in XY with a radius of 50; the kunai points along +X.
Every face has its own normal (flat shading), which suits machined metal.

Run:  python3 Tools/make_weapons.py   then import with Tools/import_weapons.py.
"""

import math
import os

OUT = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "WeaponSource")


class Mesh:
    def __init__(self, name):
        self.name = name
        self.verts = []
        self.faces = []  # lists of vertex indices, counter-clockwise seen from outside
        self.normals = None  # optional: one smooth normal per vertex (else each face gets its own flat normal)

    def tri(self, a, b, c):
        base = len(self.verts)
        self.verts += [a, b, c]
        self.faces.append((base, base + 1, base + 2))

    def quad(self, a, b, c, d):
        self.tri(a, b, c)
        self.tri(a, c, d)

    def write(self):
        path = os.path.join(OUT, self.name + ".obj")
        lines = ["# Dodge weapon part, made by Tools/make_weapons.py", "o " + self.name]
        for v in self.verts:
            lines.append("v %.4f %.4f %.4f" % v)
        if self.normals:
            # Smooth normals, one per vertex (soft glows need them: they fade by how squarely a surface faces you).
            for n in self.normals:
                lines.append("vn %.4f %.4f %.4f" % n)
        else:
            # Flat normals: one per face.
            for f in self.faces:
                a, b, c = (self.verts[i] for i in f)
                n = cross(sub(b, a), sub(c, a))
                n = norm(n)
                lines.append("vn %.4f %.4f %.4f" % n)
        # Simple planar UVs (the materials do not use textures, but importers like having them).
        for v in self.verts:
            lines.append("vt %.4f %.4f" % (v[0] * 0.01, v[1] * 0.01))
        for index, f in enumerate(self.faces):
            n = index + 1
            if self.normals:
                lines.append("f " + " ".join("%d/%d/%d" % (i + 1, i + 1, i + 1) for i in f))
            else:
                lines.append("f " + " ".join("%d/%d/%d" % (i + 1, i + 1, n) for i in f))
        with open(path, "w") as out:
            out.write("\n".join(lines) + "\n")
        print("wrote %s (%d triangles)" % (path, len(self.faces)))


def sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def norm(a):
    length = math.sqrt(a[0] ** 2 + a[1] ** 2 + a[2] ** 2) or 1.0
    return (a[0] / length, a[1] / length, a[2] / length)


def lerp2(a, b, t):
    return (a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t)


def flat_blade(prefix, outline, hole_radius, thickness, plateau, hub_outer, hub_height, edge_thickness=0.25):
    """A flat, sharpened weapon: a hole in the middle, a flat plateau, then a bevel ground down to a sharp edge.

    outline: list of (x, y) around the weapon, counter-clockwise. Each point pairs with a hole point at the same angle.
    plateau: how far out (0..1) from the hole the flat part reaches before the bevel starts.
    """
    steel, edge, wrap = Mesh(prefix + "_Steel"), Mesh(prefix + "_Edge"), Mesh(prefix + "_Wrap")
    count = len(outline)
    t, e = thickness * 0.5, edge_thickness * 0.5
    holes, flats = [], []
    for x, y in outline:
        angle = math.atan2(y, x)
        hole = (hole_radius * math.cos(angle), hole_radius * math.sin(angle))
        holes.append(hole)
        flats.append(lerp2(hole, (x, y), plateau))
    for i in range(count):
        j = (i + 1) % count
        h0, h1, p0, p1, o0, o1 = holes[i], holes[j], flats[i], flats[j], outline[i], outline[j]
        for side in (1, -1):
            z, ze = t * side, e * side

            def face(mesh, a, b, c, d):
                # Counter-clockwise from above for the top, reversed for the bottom.
                if side > 0:
                    mesh.quad(a, b, c, d)
                else:
                    mesh.quad(d, c, b, a)

            face(steel, (h0[0], h0[1], z), (p0[0], p0[1], z), (p1[0], p1[1], z), (h1[0], h1[1], z))
            face(edge, (p0[0], p0[1], z), (o0[0], o0[1], ze), (o1[0], o1[1], ze), (p1[0], p1[1], z))
        # The thin cutting edge and the inside of the hole.
        edge.quad((o0[0], o0[1], -e), (o1[0], o1[1], -e), (o1[0], o1[1], e), (o0[0], o0[1], e))
        steel.quad((h0[0], h0[1], t), (h1[0], h1[1], t), (h1[0], h1[1], -t), (h0[0], h0[1], -t))

    # A raised collar around the hole on both faces, like a riveted hub.
    segments = 24
    for k in range(segments):
        a0 = 2 * math.pi * k / segments
        a1 = 2 * math.pi * (k + 1) / segments
        ri, ro = hole_radius, hub_outer
        c0, s0, c1, s1 = math.cos(a0), math.sin(a0), math.cos(a1), math.sin(a1)
        for side in (1, -1):
            z0, z1 = t * side, (t + hub_height) * side
            top = [(ri * c0, ri * s0, z1), (ro * c0, ro * s0, z1), (ro * c1, ro * s1, z1), (ri * c1, ri * s1, z1)]
            outer = [(ro * c0, ro * s0, z0), (ro * c1, ro * s1, z0), (ro * c1, ro * s1, z1), (ro * c0, ro * s0, z1)]
            inner = [(ri * c1, ri * s1, z0), (ri * c0, ri * s0, z0), (ri * c0, ri * s0, z1), (ri * c1, ri * s1, z1)]
            for quad in (top, outer, inner):
                if side > 0:
                    wrap.quad(*quad)
                else:
                    wrap.quad(*reversed(quad))
    return steel, edge, wrap


def star_outline(points, radius, valley, swirl=0.0, samples=10):
    """A star: tips at `radius`, valleys at `valley`, sides curving gently inward. swirl sweeps the tips round."""
    out = []
    for p in range(points):
        tip_angle = 2 * math.pi * p / points
        next_tip = 2 * math.pi * (p + 1) / points
        mid = (tip_angle + next_tip) * 0.5
        tip = (radius, tip_angle)
        low = (valley, mid)
        high = (radius, next_tip)
        for half, (start, end) in enumerate(((tip, low), (low, high))):
            for s in range(samples):
                u = s / samples
                r = start[0] + (end[0] - start[0]) * u
                # Concave sides: pull the middle of each side in a little.
                r -= math.sin(math.pi * u) * (radius - valley) * 0.12
                a = start[1] + (end[1] - start[1]) * u
                a += swirl * ((r - valley) / (radius - valley)) ** 1.5
                out.append((r * math.cos(a), r * math.sin(a)))
    return out


def toothed_outline(radius, teeth, depth, samples_per_tooth=4):
    """A chakram's rim: a ring of raked saw teeth."""
    out = []
    for k in range(teeth):
        for s in range(samples_per_tooth):
            u = s / samples_per_tooth
            a = 2 * math.pi * (k + u) / teeth
            r = radius - depth * u  # rises sharply at the start of each tooth, then rakes back
            out.append((r * math.cos(a), r * math.sin(a)))
    return out


def kunai():
    steel, edge, wrap = Mesh("Kunai_Steel"), Mesh("Kunai_Edge"), Mesh("Kunai_Wrap")
    length, width, ridge = 26.0, 3.4, 0.9
    stations = 20
    sections = []
    for s in range(stations + 1):
        u = s / stations
        x = u * length
        # Leaf blade: widest a third of the way along, to a needle point.
        w = width * math.sin(math.pi * min(1.0, 0.35 + 0.65 * u) ** 0.9) * (1.0 - u ** 3) ** 0.5
        w = max(w, 0.0) if s < stations else 0.0
        w = max(w, 1.1) if s == 0 else w
        r = ridge * (1.0 - 0.85 * u)
        # Six points round the blade: edge, bevel and ridge on each face.
        sections.append([
            (x, w, 0.0),
            (x, w * 0.55, r * 0.55),
            (x, 0.0, r),
            (x, -w * 0.55, r * 0.55),
            (x, -w, 0.0),
            (x, -w * 0.55, -r * 0.55),
            (x, 0.0, -r),
            (x, w * 0.55, -r * 0.55),
        ])
    for s in range(stations):
        a, b = sections[s], sections[s + 1]
        for k in range(8):
            m = (k + 1) % 8
            # Faces touching the cutting edges (points 0 and 4) are the polished bevel.
            mesh = edge if k in (0, 3, 4, 7) else steel
            mesh.quad(a[k], a[m], b[m], b[k])
    # Close the blade's base with a guard plate.
    guard = [(0.0, 1.6, 1.2), (0.0, -1.6, 1.2), (0.0, -1.6, -1.2), (0.0, 1.6, -1.2)]
    back = [(-1.0, y, z) for _, y, z in guard]
    for k in range(4):
        m = (k + 1) % 4
        steel.quad(back[k], back[m], guard[m], guard[k])
    steel.quad(*guard)
    steel.quad(*reversed(back))
    # Cord-wrapped grip: a tube with a bump per turn of cord.
    grip_length, grip_radius, turns, around = 13.0, 1.05, 11, 12
    rings = []
    for s in range(turns * 4 + 1):
        x = -1.0 - grip_length * s / (turns * 4)
        bump = 0.18 * math.cos(2 * math.pi * s / 4)
        r = grip_radius + bump
        rings.append([(x, r * math.cos(2 * math.pi * k / around), r * math.sin(2 * math.pi * k / around)) for k in range(around)])
    for s in range(len(rings) - 1):
        for k in range(around):
            m = (k + 1) % around
            wrap.quad(rings[s][k], rings[s + 1][k], rings[s + 1][m], rings[s][m])
    # Ring pommel: a torus standing in the XZ plane, so the kunai's ring faces sideways.
    centre_x = -1.0 - grip_length - 2.9
    major, minor, seg_major, seg_minor = 2.4, 0.55, 20, 8
    grid = []
    for i in range(seg_major):
        a = 2 * math.pi * i / seg_major
        row = []
        for j in range(seg_minor):
            b = 2 * math.pi * j / seg_minor
            rr = major + minor * math.cos(b)
            row.append((centre_x + rr * math.cos(a), minor * math.sin(b), rr * math.sin(a)))
        grid.append(row)
    for i in range(seg_major):
        for j in range(seg_minor):
            i2, j2 = (i + 1) % seg_major, (j + 1) % seg_minor
            steel.quad(grid[i][j], grid[i][j2], grid[i2][j2], grid[i2][j])
    return steel, edge, wrap


def lathe(name, profile, segments, mesh=None):
    """Spins a profile of (radius, z) points, top to bottom, round the Z axis."""
    mesh = mesh or Mesh(name)
    for k in range(segments):
        a0, a1 = 2 * math.pi * k / segments, 2 * math.pi * (k + 1) / segments
        for (r0, z0), (r1, z1) in zip(profile, profile[1:]):
            p00 = (r0 * math.cos(a0), r0 * math.sin(a0), z0)
            p01 = (r0 * math.cos(a1), r0 * math.sin(a1), z0)
            p10 = (r1 * math.cos(a0), r1 * math.sin(a0), z1)
            p11 = (r1 * math.cos(a1), r1 * math.sin(a1), z1)
            mesh.quad(p00, p10, p11, p01)
    return mesh


def torus(name, major, minor, seg_major=48, seg_minor=10):
    mesh = Mesh(name)
    grid = []
    for i in range(seg_major):
        a = 2 * math.pi * i / seg_major
        row = []
        for j in range(seg_minor):
            b = 2 * math.pi * j / seg_minor
            rr = major + minor * math.cos(b)
            row.append((rr * math.cos(a), rr * math.sin(a), minor * math.sin(b)))
        grid.append(row)
    for i in range(seg_major):
        for j in range(seg_minor):
            i2, j2 = (i + 1) % seg_major, (j + 1) % seg_minor
            mesh.quad(grid[i][j], grid[i2][j], grid[i2][j2], grid[i][j2])
    return mesh


def smooth_torus(name, major, minor, seg_major=64, seg_minor=12):
    """A torus with smooth normals, lying in XY: soft rings of light (shockwaves, halos) are drawn with it."""
    mesh = Mesh(name)
    mesh.normals = []
    for i in range(seg_major):
        a = 2 * math.pi * i / seg_major
        for j in range(seg_minor):
            b = 2 * math.pi * j / seg_minor
            rr = major + minor * math.cos(b)
            mesh.verts.append((rr * math.cos(a), rr * math.sin(a), minor * math.sin(b)))
            mesh.normals.append((math.cos(b) * math.cos(a), math.cos(b) * math.sin(a), math.sin(b)))
    for i in range(seg_major):
        for j in range(seg_minor):
            i2, j2 = (i + 1) % seg_major, (j + 1) % seg_minor
            a, b, c, d = i * seg_minor + j, i2 * seg_minor + j, i2 * seg_minor + j2, i * seg_minor + j2
            mesh.faces.append((a, b, c))
            mesh.faces.append((a, c, d))
    return mesh


def merge(target, part):
    base = len(target.verts)
    target.verts += part.verts
    target.faces += [tuple(i + base for i in f) for f in part.faces]


def box(name, centre, size):
    mesh = Mesh(name)
    cx, cy, cz = centre
    hx, hy, hz = size[0] * 0.5, size[1] * 0.5, size[2] * 0.5
    p = lambda sx, sy, sz: (cx + sx * hx, cy + sy * hy, cz + sz * hz)
    mesh.quad(p(-1, -1, 1), p(1, -1, 1), p(1, 1, 1), p(-1, 1, 1))      # top
    mesh.quad(p(-1, 1, -1), p(1, 1, -1), p(1, -1, -1), p(-1, -1, -1))  # bottom
    mesh.quad(p(-1, -1, -1), p(1, -1, -1), p(1, -1, 1), p(-1, -1, 1))  # -y
    mesh.quad(p(1, 1, -1), p(-1, 1, -1), p(-1, 1, 1), p(1, 1, 1))      # +y
    mesh.quad(p(1, -1, -1), p(1, 1, -1), p(1, 1, 1), p(1, -1, 1))      # +x
    mesh.quad(p(-1, 1, -1), p(-1, -1, -1), p(-1, -1, 1), p(-1, 1, 1))  # -x
    return mesh


def fx_hourglass():
    """Focus Surge: an hourglass of cut glass between two caps, on three posts. About 150 tall, 72 across."""
    glass = lathe("FX_Hourglass", [(0.0, 60.0), (29.0, 58.0), (30.0, 48.0), (24.0, 30.0), (12.0, 12.0), (4.5, 0.0),
                                   (12.0, -12.0), (24.0, -30.0), (30.0, -48.0), (29.0, -58.0), (0.0, -60.0)], 12)
    for top in (1, -1):
        cap = lathe("cap", [(0.0, 74.0 * top), (36.0, 74.0 * top), (38.0, 68.0 * top), (36.0, 62.0 * top), (0.0, 62.0 * top)]
                    if top > 0 else [(0.0, -62.0), (36.0, -62.0), (38.0, -68.0), (36.0, -74.0), (0.0, -74.0)], 16)
        merge(glass, cap)
    for k in range(3):
        a = 2 * math.pi * k / 3 + math.pi / 6
        merge(glass, box("post", (33.0 * math.cos(a), 33.0 * math.sin(a), 0.0), (4.0, 4.0, 124.0)))
    return glass


def fx_shield():
    """Shield: a heater shield standing in XZ (faces -Y and +Y), with a raised boss. About 104 tall."""
    outline = [(0.0, 46.0), (20.0, 47.0), (40.0, 50.0), (42.0, 20.0), (38.0, -5.0), (29.0, -28.0), (15.0, -45.0),
               (0.0, -55.0), (-15.0, -45.0), (-29.0, -28.0), (-38.0, -5.0), (-42.0, 20.0), (-40.0, 50.0), (-20.0, 47.0)]
    shield = extrude("FX_Shield", outline, 16.0, 0.16)
    cx = sum(p[0] for p in outline) / len(outline)
    cz = sum(p[1] for p in outline) / len(outline)
    inner = [(cx + (x - cx) * 0.55, cz + (z - cz) * 0.55) for x, z in outline]
    merge(shield, extrude("boss", inner, 26.0, 0.3))
    return shield


def extrude(name, outline, depth, bevel):
    """A flat shape with bevelled faces, standing in the XZ plane (facing -Y and +Y)."""
    mesh = Mesh(name)
    cx = sum(p[0] for p in outline) / len(outline)
    cz = sum(p[1] for p in outline) / len(outline)
    count = len(outline)
    inner = [(cx + (x - cx) * (1 - bevel), cz + (z - cz) * (1 - bevel)) for x, z in outline]
    d, f = depth * 0.5, depth * 0.5 * 0.35
    for i in range(count):
        j = (i + 1) % count
        o0, o1, i0, i1 = outline[i], outline[j], inner[i], inner[j]
        for side in (1, -1):
            yf, ye = d * side, f * side
            centre = (cx, yf, cz)
            face = [centre, (i0[0], yf, i0[1]), (i1[0], yf, i1[1])]
            bev = [(i0[0], yf, i0[1]), (o0[0], ye, o0[1]), (o1[0], ye, o1[1]), (i1[0], yf, i1[1])]
            if side > 0:
                mesh.tri(*face)
                mesh.quad(*bev)
            else:
                mesh.tri(*reversed(face))
                mesh.quad(*reversed(bev))
        # The rim, counter-clockwise from outside for a clockwise outline (as the heart and boot are drawn).
        mesh.quad((o1[0], -f, o1[1]), (o1[0], f, o1[1]), (o0[0], f, o0[1]), (o0[0], -f, o0[1]))
    return mesh


def fx_meshes():
    meshes = []
    # A thin ring for orbits round the power-ups.
    meshes.append(torus("FX_Torus", 50.0, 1.4))
    # A cut crystal: a pointed top, a girdle, a long point below. Eight facets round.
    meshes.append(lathe("FX_Crystal", [(0.0, 70.0), (30.0, 22.0), (34.0, 8.0), (30.0, -6.0), (0.0, -78.0)], 8))
    # A heart, 100 across, standing up, for the extra life.
    heart = []
    for k in range(64):
        t = 2 * math.pi * k / 64
        x = 16 * math.sin(t) ** 3
        z = 13 * math.cos(t) - 5 * math.cos(2 * t) - 2 * math.cos(3 * t) - math.cos(4 * t)
        heart.append((x * 3.0, z * 3.0 + 6.0))
    meshes.append(extrude("FX_Heart", heart, 34.0, 0.22))
    # An old mon coin: a disc with a square hole and a raised rim, standing in XZ.
    coin = Mesh("FX_Coin")
    outer, rim, hole, segments = 50.0, 42.0, 11.0, 48
    for k in range(segments):
        a0, a1 = 2 * math.pi * k / segments, 2 * math.pi * (k + 1) / segments

        def ring(r, a):
            return r * math.cos(a), r * math.sin(a)

        def square(a):
            # The square hole's edge at this angle.
            c, s_ = math.cos(a), math.sin(a)
            m = max(abs(c), abs(s_))
            return hole * c / m, hole * s_ / m

        for side in (1, -1):
            yr, yf = 5.0 * side, 3.5 * side
            pts = [(ring(outer, a0), yr), (ring(rim, a0), yr), (ring(rim, a1), yr), (ring(outer, a1), yr)]
            lip = [(ring(rim, a0), yr), (ring(rim * 0.94, a0), yf), (ring(rim * 0.94, a1), yf), (ring(rim, a1), yr)]
            field = [(ring(rim * 0.94, a0), yf), (square(a0), yf), (square(a1), yf), (ring(rim * 0.94, a1), yf)]
            for quad in (pts, lip, field):
                verts = [(p[0], y, p[1]) for p, y in quad]
                if side > 0:
                    coin.quad(*reversed(verts))
                else:
                    coin.quad(*verts)
        e0, e1 = ring(outer, a0), ring(outer, a1)
        coin.quad((e0[0], -5.0, e0[1]), (e0[0], 5.0, e0[1]), (e1[0], 5.0, e1[1]), (e1[0], -5.0, e1[1]))
        h0, h1 = square(a0), square(a1)
        coin.quad((h1[0], -3.5, h1[1]), (h1[0], 3.5, h1[1]), (h0[0], 3.5, h0[1]), (h0[0], -3.5, h0[1]))
    meshes.append(coin)
    # A smoke bomb: a round shell with a little neck and fuse cap on top.
    meshes.append(lathe("FX_Bomb", [(0.0, 62.0), (9.0, 62.0), (9.0, 50.0), (14.0, 46.0)] +
                        [(46.0 * math.sin(math.pi * u / 12), 46.0 * math.cos(math.pi * u / 12)) for u in range(1, 13)], 24))
    # A cherry blossom petal: a small cupped oval with a notch at the tip, about 3 cm long, both faces.
    petal = Mesh("FX_Petal")
    rim = []
    for k in range(12):
        t = 2 * math.pi * k / 12
        x, y = 1.6 * math.cos(t), 1.0 * math.sin(t)
        if abs(t - 0.0) < 0.3 or abs(t - 2 * math.pi) < 0.3:
            x -= 0.35  # the notch
        rim.append((x, y, 0.25 * (x / 1.6) ** 2 + 0.2 * (y / 1.0) ** 2))
    centre = (0.0, 0.0, 0.0)
    for k in range(12):
        a, b = rim[k], rim[(k + 1) % 12]
        petal.tri(centre, a, b)
        petal.tri(centre, b, a)
    meshes.append(petal)
    meshes.append(fx_boot())
    meshes.append(fx_skate())
    meshes.append(fx_hourglass())
    meshes.append(fx_shield())
    # A soft ring of light: shockwaves and halos (smooth normals for the glow material).
    meshes.append(smooth_torus("FX_GlowRing", 50.0, 2.6, 64, 10))
    meshes += fx_new_powers()
    return meshes


def smooth_sphere(mesh, centre, radius, rings=12, segments=20, squash=1.0):
    """Adds a sphere with smooth normals to a mesh that keeps one normal per vertex."""
    cx, cy, cz = centre
    base = len(mesh.verts)
    for i in range(rings + 1):
        v = math.pi * i / rings
        for j in range(segments + 1):
            u = 2 * math.pi * j / segments
            n = (math.sin(v) * math.cos(u), math.sin(v) * math.sin(u), math.cos(v))
            mesh.verts.append((cx + radius * n[0], cy + radius * n[1], cz + radius * squash * n[2]))
            mesh.normals.append(norm((n[0], n[1], n[2] / squash)))
    row = segments + 1
    for i in range(rings):
        for j in range(segments):
            a, b, c, d = base + i * row + j, base + (i + 1) * row + j, base + (i + 1) * row + j + 1, base + i * row + j + 1
            mesh.faces.append((a, b, c))
            mesh.faces.append((a, c, d))


def layered(name, layers):
    """Merges convex extruded layers (outline, depth, bevel) into one flat-shaded mesh in the XZ plane."""
    mesh = Mesh(name)
    for outline, depth, bevel in layers:
        merge(mesh, extrude("part", outline, depth, bevel))
    return mesh


def fx_new_powers():
    """The four power-ups added on 23 Dec 2026: Super Speed, Still Water, Thunder Clap and Cloud Step."""
    meshes = []
    # Super Speed: a double chevron racing forward (+X), each chevron two bevelled arms, the front one proud of the
    # back one so the step between them catches the light. About 100 across.
    def chevron(x, width, arm, depth):
        # Upper arm from the back-top down to the point, lower arm back up: two convex parallelograms (clockwise).
        top = [(x - width, 46.0), (x - width + arm, 46.0), (x + arm, 0.0), (x, 0.0)]
        bottom = [(x, 0.0), (x + arm, 0.0), (x - width + arm, -46.0), (x - width, -46.0)]
        return [(top, depth, 0.2), (bottom, depth, 0.2)]
    meshes.append(layered("FX_Chevron", chevron(-14.0, 30.0, 24.0, 20.0) + chevron(24.0, 30.0, 24.0, 26.0)))
    # Still Water: a drop of water, pointed on top and full below, cut like glass. About 104 tall.
    profile = [(0.0, 60.0)]
    for k in range(1, 9):
        t = k / 8.0
        profile.append((32.0 * math.sin(t * math.pi * 0.5) ** 1.6, 60.0 - 65.0 * t))
    for k in range(1, 7):
        a = math.pi * 0.5 * k / 6.0
        profile.append((32.0 * math.cos(a), -5.0 - 32.0 * math.sin(a)))
    meshes.append(lathe("FX_Drop", profile, 16))
    # Thunder Clap: a lightning bolt, standing in XZ. extrude() fans from the centre, so it is built from two convex
    # pieces at different depths: the upper slab leaning right and the long lower spike. About 116 tall.
    upper = [(-4.0, 58.0), (24.0, 58.0), (10.0, 14.0), (-22.0, 6.0)]
    middle = [(-26.0, 12.0), (26.0, 18.0), (12.0, 2.0), (-14.0, -2.0)]
    lower = [(-6.0, 14.0), (26.0, 18.0), (-8.0, -58.0)]
    meshes.append(layered("FX_Bolt", [(upper, 22.0, 0.18), (middle, 18.0, 0.18), (lower, 26.0, 0.2)]))
    # Cloud Step: a soft little cloud of five puffs, smooth-shaded like a dumpling. About 110 across.
    cloud = Mesh("FX_Cloud")
    cloud.normals = []
    for centre, radius in [((0.0, 0.0, 10.0), 30.0), ((-30.0, 0.0, -2.0), 22.0), ((30.0, 0.0, -2.0), 23.0),
                           ((-14.0, 2.0, 22.0), 20.0), ((16.0, -2.0, 18.0), 21.0), ((0.0, 0.0, -10.0), 24.0)]:
        smooth_sphere(cloud, centre, radius, squash=0.92)
    meshes.append(cloud)
    return meshes


def fx_boot():
    """
    A ninja kicking boot for the Kick Back power-up, side-on in the XZ plane like the heart, toe forward (+X) and
    tipped up mid-kick. extrude() fans from the centre, so the boot is built from convex layers (sole, foot, shaft,
    cuff) of slightly different depths: the steps between them catch the light. About 90 cm tall.
    """
    def rounded(x0, z0, x1, z1, r, steps=3):
        # A rounded rectangle, clockwise in (x, z) like the heart outline.
        corners = [(x1 - r, z1 - r, 90, 0), (x1 - r, z0 + r, 0, -90), (x0 + r, z0 + r, -90, -180), (x0 + r, z1 - r, 180, 90)]
        out = []
        for cx, cz, a0, a1 in corners:
            for s in range(steps + 1):
                a = math.radians(a0 + (a1 - a0) * s / steps)
                out.append((cx + r * math.cos(a), cz + r * math.sin(a)))
        return out

    # The foot: a long low heel, the instep sweeping down to a rounded toe.
    foot = [(-22.0, 2.0), (8.0, 3.0), (22.0, -6.0), (34.0, -15.0), (42.0, -22.0), (46.0, -29.0), (45.5, -35.0),
            (42.0, -39.0), (-17.0, -39.0), (-23.0, -35.0), (-25.0, -26.0), (-24.5, -10.0)]
    layers = [
        (rounded(-27.0, -46.0, 48.0, -38.0, 3.5), 30.0, 0.12),  # sole
        (foot, 27.0, 0.16),
        (rounded(-21.0, -12.0, 9.0, 44.0, 7.0), 23.0, 0.14),  # shaft
        (rounded(-24.0, 37.0, 12.0, 50.0, 4.0), 29.0, 0.14),  # cuff
    ]
    tilt = math.radians(14.0)  # toe up, as if caught mid-kick
    cx, cz = 10.5, 2.0
    boot = Mesh("FX_Boot")
    for outline, depth, bevel in layers:
        turned = []
        for x, z in outline:
            x, z = x - cx, z - cz
            turned.append((x * math.cos(tilt) - z * math.sin(tilt), x * math.sin(tilt) + z * math.cos(tilt)))
        part = extrude("part", turned, depth, bevel)
        base = len(boot.verts)
        boot.verts += part.verts
        boot.faces += [tuple(i + base for i in f) for f in part.faces]
    return boot


def fx_skate():
    """
    An ice skate for the Ice Skates power-up (23 Dec 2026, level 2 only): a laced boot standing upright, side-on in the
    XZ plane like the kick-back boot, toe forward (+X), on a long steel blade with a curled toe, joined by two posts.
    Built from convex layers of different depths (the thin blade, the posts, the sole, foot, shaft and cuff), so the
    steps catch the light. About 110 cm tall.
    """
    def rounded(x0, z0, x1, z1, r, steps=3):
        corners = [(x1 - r, z1 - r, 90, 0), (x1 - r, z0 + r, 0, -90), (x0 + r, z0 + r, -90, -180), (x0 + r, z1 - r, 180, 90)]
        out = []
        for cx, cz, a0, a1 in corners:
            for s in range(steps + 1):
                a = math.radians(a0 + (a1 - a0) * s / steps)
                out.append((cx + r * math.cos(a), cz + r * math.sin(a)))
        return out

    foot = [(-22.0, 2.0), (8.0, 3.0), (22.0, -6.0), (34.0, -15.0), (40.0, -22.0), (43.0, -29.0), (42.5, -35.0),
            (39.0, -39.0), (-17.0, -39.0), (-23.0, -35.0), (-25.0, -26.0), (-24.5, -10.0)]
    # The blade: a long thin strip, its toe curled up and round (clockwise in x, z).
    blade = [(-33.0, -49.0), (44.0, -49.0), (53.0, -45.5), (56.0, -50.0), (52.0, -56.5), (42.0, -60.0), (-28.0, -60.0),
             (-34.0, -56.0)]
    layers = [
        (blade, 5.0, 0.12),
        (rounded(-24.0, -51.0, -12.0, -43.0, 2.0), 11.0, 0.12),  # heel post
        (rounded(24.0, -51.0, 36.0, -43.0, 2.0), 11.0, 0.12),  # toe post
        (rounded(-27.0, -46.0, 44.0, -38.0, 3.5), 26.0, 0.12),  # sole
        (foot, 25.0, 0.16),
        (rounded(-21.0, -12.0, 9.0, 44.0, 7.0), 22.0, 0.14),  # shaft
        (rounded(-24.0, 37.0, 12.0, 50.0, 4.0), 27.0, 0.14),  # cuff
    ]
    skate = Mesh("FX_Skate")
    for outline, depth, bevel in layers:
        # Centred on its middle (x 11, z -5), so it spins about itself on the pickup.
        part = extrude("part", [(x - 11.0, z + 5.0) for x, z in outline], depth, bevel)
        base = len(skate.verts)
        skate.verts += part.verts
        skate.faces += [tuple(i + base for i in f) for f in part.faces]
    return skate


def main():
    os.makedirs(OUT, exist_ok=True)
    parts = []
    # Shuriken: a classic four-point star, sharp and fairly thin, with a hole and hub.
    parts += flat_blade("Shuriken", star_outline(4, 50.0, 13.0), hole_radius=4.5, thickness=3.2, plateau=0.45,
                        hub_outer=9.5, hub_height=0.8)
    # Skimmer: a chakram ring with raked teeth and a big open middle.
    parts += flat_blade("Skimmer", toothed_outline(50.0, 14, 7.0), hole_radius=30.0, thickness=3.0, plateau=0.4,
                        hub_outer=33.0, hub_height=0.6)
    # Fuma: the big folding star, four long blades swept round like a pinwheel.
    parts += flat_blade("Fuma", star_outline(4, 50.0, 9.0, swirl=0.55, samples=14), hole_radius=6.0, thickness=4.0,
                        plateau=0.5, hub_outer=14.0, hub_height=1.4)
    parts += kunai()
    parts += fx_meshes()
    for part in parts:
        part.write()


main()
