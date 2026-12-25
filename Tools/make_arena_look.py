"""
The arena-look pass (Dec 2026): pieces that make the courtyard and the throwers' pedestals look built, not blocked out.
Plain python3; uses Tools/make_temple.py's mesh and shape helpers and writes into TempleSource/ like it does:

  Temple_Pedestal       Level 1's thrower plinth, in its own space (origin = the middle of its foot, on the floor):
                        a stepped granite foot, a die with recessed panels framed in gold leaf and a gold diamond on
                        each face, a cornice, the warning band (slot Band, the game makes it glow) and a red lacquer
                        top with gold piping and corner brackets. Top 40 cm above the floor, like the old block.
  Temple_PedestalSnow   Level 2's: weathered, chipped stone blocks under a cap of snow that droops over the edges,
                        snow on the ledges, a few small icicles under the top. Top at 40 cm.
  Temple_Courtyard      Level 1, world space: a sunken court. The play floor stays exactly as it is (flat, at
                        Z = 5); round it a frame of dark granite flags inlaid flush just inside the railing, a stone
                        and bronze medallion at the centre, and outside the railing raised terraces on three sides
                        (two steps of dressed kerb and granite flags) with the open side toward the hall's stairs.
  Snow_Courtyard        Level 2, world space: the same flush border and medallion (under the snow layer); the
                        medallion's flags have their own slot (Medallion), so the frame can be swept clear alone.
  Temple_PedestalMaster Level 1's masters' plinth (second look pass): pale granite posts, black lacquer panels in
                        bright gold frames with a crest, a gold cornice and a broad gold border round the top.
  Snow_EdgeLamps        Level 2, world space: a lamp head (glowing paper, slot LampPaper) on every other post of the
                        kerb's rope fence.

The flush inlays sit 0.35 cm above the paving's top (Z 5.9), so nothing rises from the floor: the collision floor
is untouched and the game spawns the pieces with no collision.

Run:  python3 Tools/make_arena_look.py [piece names]   then import in a real editor session:
  UnrealEditor Dodge.uproject -ExecutePythonScript="$PWD/Tools/import_temple.py Temple_Pedestal Temple_PedestalSnow Temple_Courtyard Snow_Courtyard Temple_PedestalMaster Snow_EdgeLamps" -unattended -nosplash -nosound -windowed -ResX=640 -ResY=360
"""

import math
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_temple as T  # noqa: E402

FLOOR = T.FLOOR
HALF = T.HALF
INLAY_TOP = FLOOR + 1.25       # the paving's top is FLOOR + 0.9


def tone(rng, k=1.0, cool=0.0):
    c = T.stone_tone(rng, cool)
    return (c[0] * k, c[1] * k, c[2] * k)


# ------------------------------------------------------------------------------------------------ pedestals

def gold_frame(m, face, centre, half_w, half_h, width, proud):
    """A thin rectangular frame of gold leaf on a vertical face. face = (axis, sign): which face the panel is on."""
    axis, sign = face
    cx, cz = centre
    # Four strips: top, bottom, left, right, each a thin box standing proud of the face by `proud`.
    strips = [
        (cx - half_w, cx + half_w, cz + half_h - width, cz + half_h),
        (cx - half_w, cx + half_w, cz - half_h, cz - half_h + width),
        (cx - half_w, cx - half_w + width, cz - half_h, cz + half_h),
        (cx + half_w - width, cx + half_w, cz - half_h, cz + half_h),
    ]
    for a0, a1, z0, z1 in strips:
        f0, f1 = sorted((sign * 64.0, sign * (64.0 + proud)))
        if axis == "x":
            T.box(m, (f0, a0, z0), (f1, a1, z1), bottom=False)
        else:
            T.box(m, (a0, f0, z0), (a1, f1, z1), bottom=False)


def pedestal():
    m = T.Mesh("Temple_Pedestal")
    rng = random.Random(7)
    top = 40.0  # local top: the ninja stands 40 cm above the floor

    # Foot: a wide chamfered step.
    m.mat("PedStone")
    T.box(m, (-73, -73, -1.5), (73, 73, 6.5), color=tone(rng), bevel=2.0, bottom=False, bevel_shade=0.6)
    # The die: a recessed core, corner posts and rails standing 2 cm proud of it, so each face is a sunk panel.
    m.mat("PedPanel")
    T.box(m, (-64, -64, 6.5), (64, 64, 27.5), color=tone(rng, 0.9), bottom=False)
    m.mat("PedStone")
    for sx in (-1, 1):
        for sy in (-1, 1):
            lo = (min(sx * 52, sx * 66), min(sy * 52, sy * 66), 6.5)
            hi = (max(sx * 52, sx * 66), max(sy * 52, sy * 66), 27.5)
            T.box(m, lo, hi, color=tone(rng), bevel=1.2, bottom=False, bevel_shade=0.7)
    for z0, z1 in ((6.5, 9.5), (24.5, 27.5)):
        for s in (-1, 1):
            T.box(m, (-52, min(s * 64, s * 66), z0), (52, max(s * 64, s * 66), z1), color=tone(rng), bevel=0.8, bottom=False)
            T.box(m, (min(s * 64, s * 66), -52, z0), (max(s * 64, s * 66), 52, z1), color=tone(rng), bevel=0.8, bottom=False)
    # Gold leaf: a fine frame inside each panel and a diamond in its middle.
    m.mat("PedGold")
    for axis in ("x", "y"):
        for sign in (-1, 1):
            gold_frame(m, (axis, sign), (0.0, 18.5), 46.0, 7.4, 0.9, 0.35)
            if axis == "x":
                T.chamfer_box(m, (sign * 64.3, 0.0, 18.5), (0.5, 3.4, 3.4), 0.4, roll=math.radians(45))
            else:
                T.chamfer_box(m, (0.0, sign * 64.3, 18.5), (3.4, 0.5, 3.4), 0.4, pitch=math.radians(45))
    # Cornice, the warning band, the lacquered top.
    m.mat("PedStone")
    T.box(m, (-71, -71, 27.5), (71, 71, 31.5), color=tone(rng, 1.05), bevel=1.6, bottom=True, bevel_shade=0.6)
    m.mat("Band")
    T.box(m, (-66.5, -66.5, 31.5), (66.5, 66.5, 34.0), bottom=False)
    m.mat("PedLacquer")
    T.box(m, (-70, -70, 34.0), (70, 70, top), bevel=1.0, bottom=True, bevel_shade=0.75)
    # Gold piping round the top edge and brackets over each corner.
    m.mat("PedGold")
    for s in (-1, 1):
        T.box(m, (-70.4, min(s * 69.6, s * 70.4), top - 1.0), (70.4, max(s * 69.6, s * 70.4), top + 0.25), bottom=True)
        T.box(m, (min(s * 69.6, s * 70.4), -70.4, top - 1.0), (max(s * 69.6, s * 70.4), 70.4, top + 0.25), bottom=True)
        T.box(m, (-70.3, min(s * 69.8, s * 70.3), 34.0), (70.3, max(s * 69.8, s * 70.3), 34.8), bottom=True)
        T.box(m, (min(s * 69.8, s * 70.3), -70.3, 34.0), (max(s * 69.8, s * 70.3), 70.3, 34.8), bottom=True)
    # A gold-leaf line inlaid round the top, a hand's width in from the edge (what the game camera sees most of).
    for s in (-1, 1):
        T.box(m, (-62.0, min(s * 61.0, s * 62.2), top), (62.0, max(s * 61.0, s * 62.2), top + 0.12), bottom=False)
        T.box(m, (min(s * 61.0, s * 62.2), -61.0, top), (max(s * 61.0, s * 62.2), 61.0, top + 0.12), bottom=False)
    for sx in (-1, 1):
        for sy in (-1, 1):
            # An L of gold down each side of the corner, and a cap on top.
            T.box(m, (min(sx * 70.0, sx * 70.7), min(sy * 57, sy * 70.7), 33.6), (max(sx * 70.0, sx * 70.7), max(sy * 57, sy * 70.7), top + 0.3),
                  bevel=0.2, bottom=True)
            T.box(m, (min(sx * 57, sx * 70.7), min(sy * 70.0, sy * 70.7), 33.6), (max(sx * 57, sx * 70.7), max(sy * 70.0, sy * 70.7), top + 0.3),
                  bevel=0.2, bottom=True)
            T.box(m, (min(sx * 60, sx * 70.7), min(sy * 60, sy * 70.7), top), (max(sx * 60, sx * 70.7), max(sy * 60, sy * 70.7), top + 0.45),
                  bevel=0.2, bottom=False)
    return m


def snow_rim(m, rng, z, half, out, radius, segments_per_side=14, jitter=0.6):
    """A soft roll of snow along the four edges of a square ledge at height z: droops a little past the edge."""
    for side in range(4):
        pts, radii = [], []
        for k in range(segments_per_side + 1):
            t = -half + 2 * half * k / segments_per_side
            wob = rng.uniform(-jitter, jitter)
            r = radius * rng.uniform(0.75, 1.2)
            e = half + out + wob * 0.5
            if side == 0:
                p = (e, t, z + wob * 0.3)
            elif side == 1:
                p = (t, e, z + wob * 0.3)
            elif side == 2:
                p = (-e, t, z + wob * 0.3)
            else:
                p = (t, -e, z + wob * 0.3)
            pts.append(p)
            radii.append(r)
        radii[0] = radii[-1] = radius * 0.8
        T.tube(m, pts, radii, sides=7, cap=True)


def pedestal_snow():
    m = T.Mesh("Temple_PedestalSnow")
    rng = random.Random(29)
    top = 40.0

    m.mat("PedStone")
    # Foot of two worn blocks, slightly off true.
    T.chamfer_box(m, (0, 0, 2.5), (73, 73, 4.5), 3.5, yaw=math.radians(0.6), color=tone(rng, 0.95), bevel_shade=0.5)
    # Die: two stacked courses of rough blocks, each a little out of line, chipped corners (big chamfers).
    for z0, z1, h in ((7.0, 17.5, 66.0), (17.5, 28.0, 65.0)):
        T.chamfer_box(m, (rng.uniform(-0.8, 0.8), rng.uniform(-0.8, 0.8), (z0 + z1) * 0.5), (h, h, (z1 - z0) * 0.5),
                      rng.uniform(2.5, 3.5), yaw=math.radians(rng.uniform(-1.2, 1.2)), color=tone(rng, 0.9, cool=0.02),
                      bevel_shade=0.45, bottom=True)
    # Cornice slab and the top stone.
    T.chamfer_box(m, (0, 0, 30.0), (71, 71, 2.0), 2.4, yaw=math.radians(-0.5), color=tone(rng, 1.0), bevel_shade=0.5, bottom=True)
    m.mat("Band")
    T.box(m, (-66.5, -66.5, 32.0), (66.5, 66.5, 34.0), bottom=False)
    m.mat("PedStone")
    T.chamfer_box(m, (0, 0, (34.0 + top - 0.8) * 0.5), (70, 70, (top - 0.8 - 34.0) * 0.5), 2.2, color=tone(rng, 0.92),
                  bevel_shade=0.5, bottom=True)
    # Iron straps round the band's corners (bronze slot: dark, cold metal).
    m.mat("PedIron")
    for sx in (-1, 1):
        for sy in (-1, 1):
            T.box(m, (min(sx * 66.0, sx * 67.2), min(sy * 58, sy * 67.2), 31.6), (max(sx * 66.0, sx * 67.2), max(sy * 58, sy * 67.2), 34.4), bottom=True)
            T.box(m, (min(sx * 58, sx * 67.2), min(sy * 66.0, sy * 67.2), 31.6), (max(sx * 58, sx * 67.2), max(sy * 66.0, sy * 67.2), 34.4), bottom=True)

    # Snow: a cap over the top (the thrower stands in it, 0.8 cm deep at the middle), rolls drooping over the edges,
    # and thin ledges on the cornice and the foot.
    m.mat("PedSnow")
    cap = []
    n = 12
    for i in range(n + 1):
        row = []
        for j in range(n + 1):
            x = -71.0 + 142.0 * i / n
            y = -71.0 + 142.0 * j / n
            edge = max(abs(x), abs(y)) / 71.0
            z = top - 0.8 + 1.0 * (1 - edge ** 6) + rng.uniform(-0.15, 0.15)
            row.append((x, y, z))
        cap.append(row)
    T.grid_surface(m, cap, flip=True)
    snow_rim(m, rng, top - 1.6, 69.5, 1.0, 2.4)
    snow_rim(m, rng, 32.0, 70.0, 0.4, 1.4, jitter=0.9)
    snow_rim(m, rng, 7.2, 72.0, 0.3, 1.8, jitter=1.0)
    # A drift banked against the foot on two sides (the windward ones).
    for side in (0, 1):
        pts = []
        for k in range(9):
            t = -72 + 144 * k / 8
            pts.append((74.5, t, 0.5) if side == 0 else (t, -74.5, 0.5))
        T.tube(m, pts, [rng.uniform(3.5, 5.0) for _ in pts], sides=8)

    # Icicles under the top stone's edge.
    m.mat("PedIce")
    for side in range(4):
        for k in range(rng.randint(3, 6)):
            t = rng.uniform(-62, 62)
            length_ = rng.uniform(2.5, 7.5)
            r = rng.uniform(0.5, 1.1)
            e = 70.4
            base = (e, t, 34.2) if side == 0 else (t, e, 34.2) if side == 1 else (-e, t, 34.2) if side == 2 else (t, -e, 34.2)
            T.lathe(m, (base[0], base[1], base[2] - length_), [(0.0, 0.0), (r * 0.35, length_ * 0.5), (r, length_)], segments=6,
                    cap_top=True)
    return m


def face_prism(m, axis, sign, face, centre, radius, proud, segments=16, color=(1, 1, 1)):
    """A flat round boss standing `proud` off a vertical face at `face` (x or y = sign * face): its front and its rim."""
    cu, cz = centre

    def at(u, z, d):
        f = sign * (face + d)
        return (f, u, z) if axis == "x" else (u, f, z)

    ring = [(cu + radius * math.cos(2 * math.pi * k / segments), cz + radius * math.sin(2 * math.pi * k / segments))
            for k in range(segments)]
    out = (sign, 0, 0) if axis == "x" else (0, sign, 0)
    m.poly([at(u, z, proud) for u, z in ring], outward=out, color=color)
    for k in range(segments):
        (u0, z0), (u1, z1) = ring[k], ring[(k + 1) % segments]
        mid_u, mid_z = (u0 + u1) * 0.5 - cu, (z0 + z1) * 0.5 - cz
        rim_out = (0, mid_u, mid_z) if axis == "x" else (mid_u, 0, mid_z)
        m.poly([at(u0, z0, 0.0), at(u1, z1, 0.0), at(u1, z1, proud), at(u0, z0, proud)], outward=rim_out, color=color)


def pedestal_master():
    """Level 1's masters' plinth (Dec 2026, second look pass): the same block and top height as Temple_Pedestal, but
    built to read from the wide camera: pale granite corner posts and foot, black lacquer panels with bright gold
    frames and a gold crest on each face, a solid gold cornice, and a lacquer top framed by a broad gold border.
    The lacquer's bevels carry full-bright vertex colour (its faces half), so its edges catch the light; the
    material's colour is set to twice the lacquer's albedo to match."""
    m = T.Mesh("Temple_PedestalMaster")
    rng = random.Random(17)
    top = 40.0
    face_k = 0.5

    # Foot: the granite step, with a gold strip along its top edge.
    m.mat("PedStone")
    T.box(m, (-73, -73, -1.5), (73, 73, 6.5), color=tone(rng, 1.08), bevel=2.0, bottom=False, bevel_shade=0.6)
    m.mat("MasterGold")
    for s in (-1, 1):
        T.box(m, (-73.4, min(s * 72.6, s * 73.4), 4.8), (73.4, max(s * 72.6, s * 73.4), 6.7), bottom=True)
        T.box(m, (min(s * 72.6, s * 73.4), -73.4, 4.8), (max(s * 72.6, s * 73.4), 73.4, 6.7), bottom=True)
    # The die: black lacquer, sunk between pale corner posts and rails.
    m.mat("MasterLacquer")
    T.box(m, (-63, -63, 6.5), (63, 63, 27.5), color=(face_k,) * 3, bottom=False)
    m.mat("PedStone")
    for sx in (-1, 1):
        for sy in (-1, 1):
            lo = (min(sx * 51, sx * 66), min(sy * 51, sy * 66), 6.5)
            hi = (max(sx * 51, sx * 66), max(sy * 51, sy * 66), 27.5)
            T.box(m, lo, hi, color=tone(rng, 1.1), bevel=1.2, bottom=False, bevel_shade=0.7)
    for z0, z1 in ((6.5, 9.0), (25.0, 27.5)):
        for s in (-1, 1):
            T.box(m, (-51, min(s * 63, s * 65.5), z0), (51, max(s * 63, s * 65.5), z1), color=tone(rng, 1.1), bevel=0.8, bottom=False)
            T.box(m, (min(s * 63, s * 65.5), -51, z0), (max(s * 63, s * 65.5), 51, z1), color=tone(rng, 1.1), bevel=0.8, bottom=False)
    # Gold: a broad frame inside each panel, a crest (a gold boss with a lacquer ring and a gold centre) in its middle,
    # and short bars either side of the crest.
    for axis in ("x", "y"):
        for sign in (-1, 1):
            m.mat("MasterGold")
            strips = [(-47.0, 47.0, 21.6, 23.6), (-47.0, 47.0, 10.9, 12.9), (-47.0, -45.0, 10.9, 23.6), (45.0, 47.0, 10.9, 23.6)]
            for a0, a1, z0, z1 in strips:
                f0, f1 = sorted((sign * 63.0, sign * 63.9))
                if axis == "x":
                    T.box(m, (f0, a0, z0), (f1, a1, z1), bottom=False)
                else:
                    T.box(m, (a0, f0, z0), (a1, f1, z1), bottom=False)
            face_prism(m, axis, sign, 63.0, (0.0, 17.25), 5.6, 1.0, segments=20)
            for a0, a1 in ((-38.0, -11.0), (11.0, 38.0)):
                f0, f1 = sorted((sign * 63.0, sign * 63.6))
                if axis == "x":
                    T.box(m, (f0, a0, 16.5), (f1, a1, 18.0), bottom=False)
                else:
                    T.box(m, (a0, f0, 16.5), (a1, f1, 18.0), bottom=False)
            m.mat("MasterLacquer")
            face_prism(m, axis, sign, 64.0, (0.0, 17.25), 3.6, 0.15, segments=20, color=(face_k,) * 3)
            m.mat("MasterGold")
            face_prism(m, axis, sign, 64.15, (0.0, 17.25), 1.6, 0.25, segments=12)
    # The cornice in solid gold, the warning band, the lacquered top.
    m.mat("MasterGold")
    T.box(m, (-71, -71, 27.5), (71, 71, 31.5), bevel=1.2, bottom=True, bevel_shade=0.8)
    m.mat("Band")
    T.box(m, (-66.5, -66.5, 31.5), (66.5, 66.5, 34.0), bottom=False)
    m.mat("MasterLacquer")
    T.box(m, (-70, -70, 34.0), (70, 70, top), color=(face_k,) * 3, bevel=1.4, bottom=True, bevel_shade=1.0 / face_k)
    # The top, as the wide camera sees it: a broad gold border, a fine gold line inside it, gold corner plates with a
    # lacquer diamond, and gold piping down the top's edges.
    m.mat("MasterGold")
    for s in (-1, 1):
        T.box(m, (-70.3, min(s * 62.0, s * 70.3), top), (70.3, max(s * 62.0, s * 70.3), top + 0.2), bottom=False)
        T.box(m, (min(s * 62.0, s * 70.3), -62.0, top), (max(s * 62.0, s * 70.3), 62.0, top + 0.2), bottom=False)
        T.box(m, (-54.0, min(s * 52.6, s * 54.0), top), (54.0, max(s * 52.6, s * 54.0), top + 0.15), bottom=False)
        T.box(m, (min(s * 52.6, s * 54.0), -52.6, top), (max(s * 52.6, s * 54.0), 52.6, top + 0.15), bottom=False)
        T.box(m, (-70.4, min(s * 69.6, s * 70.4), 34.0), (70.4, max(s * 69.6, s * 70.4), 35.2), bottom=True)
        T.box(m, (min(s * 69.6, s * 70.4), -70.4, 34.0), (max(s * 69.6, s * 70.4), 70.4, 35.2), bottom=True)
    for sx in (-1, 1):
        for sy in (-1, 1):
            T.box(m, (min(sx * 54, sx * 70.5), min(sy * 54, sy * 70.5), top), (max(sx * 54, sx * 70.5), max(sy * 54, sy * 70.5), top + 0.4),
                  bevel=0.2, bottom=False)
            T.box(m, (min(sx * 70.0, sx * 70.8), min(sy * 56, sy * 70.8), 33.6), (max(sx * 70.0, sx * 70.8), max(sy * 56, sy * 70.8), top + 0.3),
                  bevel=0.2, bottom=True)
            T.box(m, (min(sx * 56, sx * 70.8), min(sy * 70.0, sy * 70.8), 33.6), (max(sx * 56, sx * 70.8), max(sy * 70.0, sy * 70.8), top + 0.3),
                  bevel=0.2, bottom=True)
    m.mat("MasterLacquer")
    for sx in (-1, 1):
        for sy in (-1, 1):
            c = (sx * 62.25, sy * 62.25, top + 0.4)
            T.chamfer_box(m, (c[0], c[1], c[2] + 0.1), (3.2, 3.2, 0.12), 0.0, yaw=math.radians(45), color=(face_k,) * 3)
    return m


# ------------------------------------------------------------------------------------------------ level 2's edge

def snow_edge_lamps():
    """Level 2, world space: a lamp head on every other post of the kerb's rope fence (Tools/make_snow.py kerb()),
    so a dotted line of warm light frames the play area at night. Each: a stone plate over the post's cap, four
    slender corner pillars round glowing paper (slot LampPaper) and a hipped stone roof the snow settles on (slot
    Kerb, as the posts). No collision: the posts stand outside the play area's walls."""
    import make_snow as S
    m = T.Mesh("Snow_EdgeLamps")
    rng = random.Random(53)
    kerb_top = S.FLOOR + 24.0
    post_top = kerb_top + 78.0
    mid = (S.HALF + S.KERB_OUT) * 0.5
    spacing = 2 * mid / 10.0
    for side in range(4):
        horizontal = side >= 2
        sign = 1 if side in (0, 2) else -1
        for i in (1, 3, 5, 7, 9):
            p = -mid + spacing * i
            if side == 0 and abs(p) <= S.GATE_HALF + 80:
                continue
            cx, cy = (p, sign * mid) if horizontal else (sign * mid, p)
            z = post_top
            k = 1.35  # the lamp's size against the post (1: a 29 cm head on the 22 cm post); bigger reads from the game camera
            m.mat("Kerb")
            T.chamfer_box(m, (cx, cy, z + 2.75 * k), (14.5 * k, 14.5 * k, 1.75 * k), 1.0, color=T.stone_tone(rng), bevel_shade=0.7, bottom=True)
            for sx in (-1, 1):
                for sy in (-1, 1):
                    T.box(m, (cx + min(sx * 6.2, sx * 8.6) * k, cy + min(sy * 6.2, sy * 8.6) * k, z + 4.5 * k),
                          (cx + max(sx * 6.2, sx * 8.6) * k, cy + max(sy * 6.2, sy * 8.6) * k, z + 19.5 * k), color=T.stone_tone(rng), bottom=False)
            m.mat("LampPaper")
            T.box(m, (cx - 7.0 * k, cy - 7.0 * k, z + 4.5 * k), (cx + 7.0 * k, cy + 7.0 * k, z + 19.5 * k), bottom=False)
            m.mat("Kerb")
            T.chamfer_box(m, (cx, cy, z + 20.75 * k), (15.5 * k, 15.5 * k, 1.25 * k), 0.8, color=T.stone_tone(rng), bevel_shade=0.7, bottom=True)
            r = 15.5 * k
            pts = [(cx - r, cy - r, z + 22.0 * k), (cx + r, cy - r, z + 22.0 * k), (cx + r, cy + r, z + 22.0 * k), (cx - r, cy + r, z + 22.0 * k)]
            apex = (cx, cy, z + 29.0 * k)
            col = T.stone_tone(rng)
            for q in range(4):
                tri = [pts[q], pts[(q + 1) % 4], apex]
                m.poly(tri, outward=T.sub(T.centroid(tri), (cx, cy, z + 19.0 * k)), color=col)
            T.chamfer_box(m, (cx, cy, z + 30.5 * k), (2.2 * k, 2.2 * k, 2.0 * k), 0.6, color=col, bottom=False)
    return m


# ------------------------------------------------------------------------------------------------ the court

def ring_segment_slab(m, r0, r1, a0, a1, z0, z1, col, steps=3):
    """A curved flag of a ring, from angle a0 to a1 (radians), top at z1."""
    outer = [(r1 * math.cos(a0 + (a1 - a0) * k / steps), r1 * math.sin(a0 + (a1 - a0) * k / steps)) for k in range(steps + 1)]
    inner = [(r0 * math.cos(a0 + (a1 - a0) * k / steps), r0 * math.sin(a0 + (a1 - a0) * k / steps)) for k in range(steps + 1)]
    for k in range(steps):
        quad = [(inner[k][0], inner[k][1], z1), (outer[k][0], outer[k][1], z1), (outer[k + 1][0], outer[k + 1][1], z1),
                (inner[k + 1][0], inner[k + 1][1], z1)]
        m.poly(quad, outward=(0, 0, 1), color=col)
        # Edge faces down to z0 on the inner and outer rims (only the rims show; the ring's ends are hidden by joints).
        for a, b, out in ((outer[k], outer[k + 1], 1), (inner[k + 1], inner[k], -1)):
            mid = ((a[0] + b[0]) * 0.5, (a[1] + b[1]) * 0.5)
            m.poly([(a[0], a[1], z0), (b[0], b[1], z0), (b[0], b[1], z1), (a[0], a[1], z1)],
                   outward=(mid[0] * out, mid[1] * out, 0), color=T.tint(col, 0.7))


def flat_ring(m, r0, r1, z, segments=72, color=(1, 1, 1)):
    for k in range(segments):
        a0 = 2 * math.pi * k / segments
        a1 = 2 * math.pi * (k + 1) / segments
        quad = [(r0 * math.cos(a0), r0 * math.sin(a0), z), (r1 * math.cos(a0), r1 * math.sin(a0), z),
                (r1 * math.cos(a1), r1 * math.sin(a1), z), (r0 * math.cos(a1), r0 * math.sin(a1), z)]
        m.poly(quad, outward=(0, 0, 1), color=color)


def flat_disc(m, r, z, segments=48, color=(1, 1, 1)):
    pts = [(r * math.cos(2 * math.pi * k / segments), r * math.sin(2 * math.pi * k / segments), z) for k in range(segments)]
    m.poly(pts, outward=(0, 0, 1), color=color)


def inlays(m, rng, border_slot, joint_slot, inlay_slot, wear, medallion_slot=None):
    """The flush frame of dark flags just inside the railing, and the medallion at the centre (its flags in
    medallion_slot, or the frame's slot)."""
    medallion_slot = medallion_slot or border_slot
    inner, outer = HALF - 92.0, HALF - 2.0
    joint = 1.6
    # Joints under the frame: a dark strip the flags sit on, showing between them.
    m.mat(joint_slot)
    for s in (-1, 1):
        m.poly([(-outer, s * inner, INLAY_TOP - 0.2), (outer, s * inner, INLAY_TOP - 0.2), (outer, s * outer, INLAY_TOP - 0.2),
                (-outer, s * outer, INLAY_TOP - 0.2)], outward=(0, 0, 1))
        m.poly([(s * inner, -inner, INLAY_TOP - 0.2), (s * outer, -inner, INLAY_TOP - 0.2), (s * outer, inner, INLAY_TOP - 0.2),
                (s * inner, inner, INLAY_TOP - 0.2)], outward=(0, 0, 1))
    m.mat(border_slot)

    def flag(x0, x1, y0, y1, k=1.0):
        col = tone(rng, k)
        col = wear(col, (x0 + x1) * 0.5, (y0 + y1) * 0.5)
        T.box(m, (x0 + joint * 0.5, y0 + joint * 0.5, INLAY_TOP - 1.2), (x1 - joint * 0.5, y1 - joint * 0.5, INLAY_TOP), color=col,
              bevel=1.0, bottom=False, bevel_shade=0.55, top_only_bevel=True)

    # Corner squares (a shade darker), then long flags in between, along each side.
    for sx in (-1, 1):
        for sy in (-1, 1):
            lo_x, hi_x = sorted((sx * inner, sx * outer))
            lo_y, hi_y = sorted((sy * inner, sy * outer))
            flag(lo_x, hi_x, lo_y, hi_y, 0.82)
    for s in (-1, 1):
        a = -inner
        while a < inner - 1:
            b = min(a + rng.choice((90.0, 135.0, 180.0)), inner)
            if inner - b < 45:
                b = inner
            lo, hi = sorted((s * inner, s * outer))
            flag(a, b, lo, hi)
            flag(lo, hi, a, b)
            a = b

    # The medallion: a ring of curved dark flags between two fine bronze lines, eight bronze diamonds where the ring
    # points at the throwers, and a small disc of the same stone at the centre.
    r0, r1 = 372.0, 432.0
    m.mat(joint_slot)
    flat_ring(m, r0 - 1, r1 + 1, INLAY_TOP - 0.2, segments=96)
    m.mat(medallion_slot)
    count = 24
    for k in range(count):
        a0 = 2 * math.pi * k / count + 0.004
        a1 = 2 * math.pi * (k + 1) / count - 0.004
        ring_segment_slab(m, r0, r1, a0, a1, INLAY_TOP - 1.2, INLAY_TOP, wear(tone(rng, 0.92), r0 * math.cos(a0), r0 * math.sin(a0)))
    m.mat(inlay_slot)
    flat_ring(m, r0 - 9.0, r0 - 6.0, INLAY_TOP + 0.05, segments=96)
    flat_ring(m, r1 + 6.0, r1 + 9.0, INLAY_TOP + 0.05, segments=96)
    for k in range(8):
        a = math.radians(22.5 + 45.0 * k)
        c = ((r0 + r1) * 0.5 * math.cos(a), (r0 + r1) * 0.5 * math.sin(a))
        d = 20.0
        w = 7.0
        along = (math.cos(a), math.sin(a))
        side = (-math.sin(a), math.cos(a))
        pts = [(c[0] + along[0] * d, c[1] + along[1] * d, INLAY_TOP + 0.08), (c[0] + side[0] * w, c[1] + side[1] * w, INLAY_TOP + 0.08),
               (c[0] - along[0] * d, c[1] - along[1] * d, INLAY_TOP + 0.08), (c[0] - side[0] * w, c[1] - side[1] * w, INLAY_TOP + 0.08)]
        m.poly(pts, outward=(0, 0, 1))
    flat_ring(m, 58.0, 61.0, INLAY_TOP + 0.05, segments=48)
    m.mat(medallion_slot)
    flat_disc(m, 52.0, INLAY_TOP, color=tone(rng, 0.85))


def terraces(m, rng):
    """Raised terraces outside the railing on three sides, two steps up, open toward the hall's stairs (+X)."""
    step1, step2 = FLOOR + 16.0, FLOOR + 32.0
    inner = HALF + 70.0          # the first riser, clear of the kerb (outer face at HALF + 44)
    tread = 78.0
    y_out = 1988.0
    x_back = -3288.0
    x_end = 1620.0              # the side terraces stop short of the cherry trees by the stairs

    def kerb_run(axis, fixed, a0, a1, z_top, depth, sgn):
        """Dressed kerb stones along a step's front edge."""
        m.mat("Kerb")
        a = a0
        while a < a1 - 1:
            b = min(a + rng.uniform(150, 240), a1)
            if a1 - b < 60:
                b = a1
            col = tone(rng)
            lo_f, hi_f = sorted((fixed, fixed + sgn * depth))
            if axis == "y":
                T.box(m, (a + 0.7, lo_f, FLOOR - 3), (b - 0.7, hi_f, z_top), color=col, bevel=2.2, bottom=False, bevel_shade=0.6)
            else:
                T.box(m, (lo_f, a + 0.7, FLOOR - 3), (hi_f, b - 0.7, z_top), color=col, bevel=2.2, bottom=False, bevel_shade=0.6)
            a = b

    def flags(x0, x1, y0, y1, z_top, size):
        """Granite flags in running bond over a rectangle (rows along X)."""
        m.mat("Granite")
        y = y0
        row = 0
        while y < y1 - 1:
            h = min(size[1] * rng.uniform(0.8, 1.2), y1 - y)
            if y1 - (y + h) < 30:
                h = y1 - y
            x = x0 - (size[0] * 0.5 if row % 2 else 0.0)
            while x < x1 - 1:
                w = size[0] * rng.uniform(0.75, 1.3)
                xa, xb = max(x, x0), min(x + w, x1)
                if x1 - xb < 30:
                    xb = x1
                if xb - xa > 8:
                    col = tone(rng, 0.97)
                    # Moss in a few joints toward the outer edges.
                    if rng.random() < 0.12:
                        col = (col[0] * 0.82, col[1] * 0.9, col[2] * 0.72)
                    T.box(m, (xa + 0.8, y + 0.8, FLOOR - 3), (xb - 0.8, y + h - 0.8, z_top + rng.uniform(-0.25, 0.25)), color=col,
                          bevel=1.4, bottom=False, bevel_shade=0.6, top_only_bevel=True)
                x += w
            y += h
            row += 1

    # Side terraces (+Y and -Y): a kerb at each step's front, flags behind.
    for s in (-1, 1):
        # Step 1: from the first riser out to the second.
        kerb_run("y", s * inner, -inner, x_end - 30.0, step1, 30.0, s)
        lo, hi = sorted((s * (inner + 30.0), s * (inner + tread)))
        flags(-inner, x_end - tread, lo, hi, step1, (110.0, 48.0))
        # Step 2: the terrace itself, out to the wall's coping.
        kerb_run("y", s * (inner + tread), -inner - tread, x_end - tread - 32.0, step2, 32.0, s)
        lo, hi = sorted((s * (inner + tread + 32.0), s * y_out))
        flags(-inner - tread, x_end - tread - 32.0, lo, hi, step2, (130.0, 95.0))
        # The terrace's end toward the stairs steps down too (risers facing +X).
        lo, hi = sorted((s * inner, s * y_out))
        kerb_run("x", x_end, lo, hi, step1, -30.0, 1)
        flags(x_end - tread, x_end - 30.0, min(s * (inner + 30.0), s * y_out), max(s * (inner + 30.0), s * y_out), step1, (48.0, 110.0))
        lo2, hi2 = sorted((s * (inner + tread), s * y_out))
        kerb_run("x", x_end - tread, lo2, hi2, step2, -32.0, 1)
    # The back terrace (-X, behind the game camera), across the full width.
    kerb_run("x", -inner, -inner, inner, step1, -30.0, 1)
    flags(-inner - tread, -inner - 30.0, -inner, inner, step1, (48.0, 110.0))
    kerb_run("x", -inner - tread, -y_out, y_out, step2, -32.0, 1)
    flags(x_back, -inner - tread - 32.0, -y_out, y_out, step2, (130.0, 95.0))
    # Fill the back corners of the side terraces' first step (where the back and side steps meet).
    for s in (-1, 1):
        lo, hi = sorted((s * inner, s * (inner + tread)))
        flags(-inner - tread, -inner, lo, hi, step1, (60.0, 60.0))
    # A dry garden on the back terrace: a bed of raked gravel in a kerb, for the boulders the game sets in it.
    gx0, gx1, gy = -3020.0, -1960.0, 1180.0
    m.mat("Kerb")
    for s in (-1, 1):
        lo, hi = sorted((s * gy, s * (gy + 26.0)))
        T.box(m, (gx0 - 26.0, lo, step2 - 2), (gx1 + 26.0, hi, step2 + 7.0), color=tone(rng), bevel=2.0, bottom=False)
    for x in (gx0 - 26.0, gx1):
        T.box(m, (x, -gy, step2 - 2), (x + 26.0, gy, step2 + 7.0), color=tone(rng), bevel=2.0, bottom=False)
    m.mat("Raked")
    rows = []
    for i in range(121):
        x = gx0 + (gx1 - gx0) * i / 120
        row = []
        for j in range(25):
            y = -gy + 2 * gy * j / 24
            # Raked in long ridges along Y.
            row.append((x, y, step2 + 2.2 + 0.6 * math.sin(x / 9.0)))
        rows.append(row)
    T.grid_surface(m, rows, flip=True)
    # The terraces' outer faces, down past the wall's coping (seen from the far side and from above).
    m.mat("Kerb")
    for s in (-1, 1):
        lo, hi = sorted((s * (y_out - 2.0), s * (y_out + 10.0)))
        T.box(m, (x_back, lo, FLOOR - 14), (x_end - tread, hi, step2 + 1.5), color=tone(rng), bevel=2.0, bottom=False)
    T.box(m, (x_back - 10.0, -y_out - 10.0, FLOOR - 14), (x_back + 2.0, y_out + 10.0, step2 + 1.5), color=tone(rng), bevel=2.0, bottom=False)


def courtyard():
    m = T.Mesh("Temple_Courtyard")
    rng = random.Random(41)

    def wear(col, x, y):
        # Darker and a touch greener toward the railing, where fewer feet go.
        d = HALF - max(abs(x), abs(y))
        k = 0.88 + 0.12 * min(1.0, max(0.0, d / 300.0))
        g = 0.06 * (1.0 - min(1.0, max(0.0, d / 200.0)))
        return (col[0] * k * (1 - g), col[1] * k, col[2] * k * (1 - 2 * g))

    inlays(m, rng, "Border", "Joint", "Bronze", wear)
    terraces(m, rng)
    return m


def snow_courtyard():
    m = T.Mesh("Snow_Courtyard")
    rng = random.Random(43)
    inlays(m, rng, "Border", "Joint", "Bronze", lambda col, x, y: col, medallion_slot="Medallion")
    return m


PIECES = {
    "Temple_Pedestal": pedestal, "Temple_PedestalSnow": pedestal_snow, "Temple_Courtyard": courtyard,
    "Snow_Courtyard": snow_courtyard, "Temple_PedestalMaster": pedestal_master, "Snow_EdgeLamps": snow_edge_lamps,
}


def main():
    # Names on the command line build only those pieces (all of them by default).
    for name in (sys.argv[1:] or list(PIECES)):
        PIECES[name]().write()


if __name__ == "__main__":
    main()
