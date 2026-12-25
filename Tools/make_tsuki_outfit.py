#!/usr/bin/env python3
"""
Tsuki, "the Fox of the Pass": a fox spirit of the Frozen Pass shrine, made from a Mixamo character
(pure Python 3, no packages; needs ffmpeg on the PATH). Same approach as James's gi (Tools/make_player_outfit.py,
whose binary FBX reader and writer and bake helpers this reuses).

The download (MixamoDownloads/tsuki/Akai E Espiritu.fbx, T-pose, with skin) is a hooded rogue in dark leather with
gold trim and a quiver. This makes her belong to the snow shrine, while keeping her body, face and every animation:

  * the dark leather and cloth turn pale: the hood, cape and coat snow white, the trousers ash grey, boots,
    gloves and bracers a darker ash, belts a warm grey (each texel keeps its own light and dark, so folds,
    stitching and wear stay); the gold trim and the red cloth become foxfire teal; her red hair turns silver;
    skin, face and eyes are kept;
  * the quiver and its arrows are cut out of the mesh (she fights with foxfire, not a bow);
  * new geometry on a second material slot ("Tsuki_outfit"): a fox mask pushed up on the front of the hood (its
    two ears stand above the hood, so they read from the game's camera behind her) weighted to the head, and a big
    stylised fox tail at the small of the back. The tail is baked in the mesh, weighted to the hips (it moves with
    them but does not sway: a simulated tail would need code, like James's headband tails).

Run it from the Dodge folder, then import the heroes:
  python3 -I Tools/make_tsuki_outfit.py
  UnrealEditor Dodge.uproject -run=pythonscript -script="$PWD/Tools/import_hero.py" ...   (see that script)

Reads   MixamoDownloads/tsuki/Akai E Espiritu.fbx (its diffuse map is embedded in it)
Writes  MixamoDownloads/tsuki/fox/ (git-ignored, like every Mixamo-derived file):
          Tsuki_Fox.fbx                 the cut and extended character
          Fox_Body_Diffuse.png, Fox_Body_Rough.png, Fox_Body_Normal.png (flat)   for the body material
          Fox_Outfit_Diffuse.png        mask and tail (generated, no Mixamo pixels)
          outfit_report.txt
"""

import array
import colorsys
import math
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_player_outfit as base  # noqa: E402  (the FBX reader/writer and bake helpers)
from make_player_outfit import Node, clamp, smooth, mix, noise3, read_fbx, write_fbx, name_of  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SOURCE = os.path.join(ROOT, "MixamoDownloads", "tsuki", "Akai E Espiritu.fbx")
OUT = os.path.join(ROOT, "MixamoDownloads", "tsuki", "fox")
N = 2048            # the Mixamo map is 2048
OUTFIT_N = 512

# ---- the look (sRGB albedo, 0-255): (darkest, lightest) for each kind of cloth ------------------------------------
SNOW = ((132, 137, 146), (236, 238, 242))       # hood, cape, coat
ASH = ((82, 86, 95), (176, 180, 188))           # trousers
SLATE = ((52, 56, 64), (128, 133, 142))         # boots, gloves, bracers
LEATHER = ((86, 80, 76), (166, 158, 150))       # belts, straps, pouches
FOXFIRE = ((16, 84, 92), (86, 214, 204))        # the gold trim
FOXFIRE_DEEP = ((14, 62, 80), (58, 160, 182))   # the red cloth
SILVER = ((120, 126, 136), (226, 230, 236))     # hair

REPORT = []


def log(text):
    print(text)
    REPORT.append(text)


# =============================================================================================================
# The mesh: Mixamo's newer characters store one material for all polygons ("AllSame") and normals per vertex
# ("ByVertice"); this reads both forms into the same per-polygon lists make_player_outfit.Mesh uses.
# =============================================================================================================

class HeroMesh(base.Mesh):
    def __init__(self, root):
        self.root = root
        objects = root.find("Objects")
        self.objects = objects
        g = objects.find("Geometry")
        self.geometry = g
        v = g.find("Vertices").value()
        self.verts = [(v[i], v[i + 1], v[i + 2]) for i in range(0, len(v), 3)]
        ul = g.find("LayerElementUV")
        uv = ul.find("UV").value()
        self.uvs = [(uv[i], uv[i + 1]) for i in range(0, len(uv), 2)]
        uv_index = ul.find("UVIndex").value()
        nl = g.find("LayerElementNormal")
        nrm = nl.find("Normals").value()
        nrm_w = nl.find("NormalsW").value() if nl.find("NormalsW") else None
        by_vertex = nl.find("MappingInformationType").value() == b"ByVertice"
        ml = g.find("LayerElementMaterial")
        mats = ml.find("Materials").value()
        all_same = ml.find("MappingInformationType").value() == b"AllSame"
        self.polys = []
        cur, start = [], 0
        for i in g.find("PolygonVertexIndex").value():
            last = i < 0
            cur.append(~i if last else i)
            if last:
                n = len(cur)
                if by_vertex:
                    normals = [tuple(nrm[c * 3:c * 3 + 3]) for c in cur]
                else:
                    normals = [tuple(nrm[(start + j) * 3:(start + j) * 3 + 3]) for j in range(n)]
                self.polys.append((cur, list(uv_index[start:start + n]), normals, [1.0] * n,
                                   mats[0] if all_same else mats[len(self.polys)]))
                start += n
                cur = []
        models = {m.value(0): m for m in objects.findall("Model")}
        deformers = {d.value(0): d for d in objects.findall("Deformer")}
        self.connections = root.find("Connections")
        self.clusters = {}
        for c in self.connections.children:
            child, parent = c.props[1][1], c.props[2][1]
            if child in models and parent in deformers and deformers[parent].props[2][1] == b"Cluster":
                self.clusters[name_of(models[child]).split(":")[-1]] = deformers[parent]
        self.weights = [dict() for _ in self.verts]
        self.bind = {}
        for bone, cluster in self.clusters.items():
            link = cluster.find("TransformLink").value()
            self.bind[bone] = (link[12], link[13], link[14])
            idx = cluster.find("Indexes")
            if idx is None:
                continue
            for i, w in zip(idx.value(), cluster.find("Weights").value()):
                self.weights[i][bone] = w
        self.mesh_model = next(m for m in objects.findall("Model") if m.props[2][1] == b"Mesh")
        self.material_count = len(objects.findall("Material"))


def classify(mesh):
    kinds = {}
    for polys in mesh.components():
        vids = {v for pi in polys for v in mesh.polys[pi][0]}
        xs = [mesh.verts[v][0] for v in vids]
        ys = [mesh.verts[v][1] for v in vids]
        zs = [mesh.verts[v][2] for v in vids]
        bone = base.dominant_bone(mesh, polys)
        n = len(polys)
        if bone == "Head":
            if n > 800:
                kind = "head"
            elif max(xs) - min(xs) > 40.0:
                kind = "hood"
            elif n == 60 and max(abs(x) for x in xs) < 6.0:
                kind = "eye"
            else:
                kind = "hair"
        elif bone == "Spine2" and max(zs) < -15.0:
            kind = "quiver"  # the quiver, its arrows and their fletching, all on the back
        elif bone == "Spine2" and n > 300:
            kind = "coat"
        elif "Hand" in bone:
            kind = "hand"
        elif "ForeArm" in bone:
            kind = "bracer"
        elif bone in ("LeftLeg", "RightLeg"):
            kind = "boot"
        elif "UpLeg" in bone:
            kind = "trousers"
        else:
            kind = "belt"
        for pi in polys:
            kinds[pi] = kind
        log("piece %-8s %5d polys, bone %-12s x %.1f..%.1f y %.1f..%.1f z %.1f..%.1f" %
            (kind, n, bone, min(xs), max(xs), min(ys), max(ys), min(zs), max(zs)))
    return kinds


# =============================================================================================================
# The body map
# =============================================================================================================

def extract_diffuse(root, path):
    """The diffuse map embedded in the FBX (Video 'Content')."""
    for video in root.find("Objects").findall("Video"):
        content = video.find("Content")
        filename = video.find("RelativeFilename")
        if content is None or not content.props or len(content.value()) == 0:
            continue
        if filename is not None and b"diffuse" in filename.value().lower():
            with open(path, "wb") as f:
                f.write(bytes(content.value()))
            return path
    raise RuntimeError("no embedded diffuse map in " + SOURCE)


def remap(pair, luma):
    """A dark original texel (leather, cloth: luma about 10-110) moved into the new colour's range, keeping its
    light and dark."""
    t = clamp((luma - 8.0) / 100.0) ** 0.85
    return mix(pair[0], pair[1], t)


def paint_body(rgb, piece, names, size):
    rough = bytearray(b"\x8c" * (size * size * 3))  # 0.55: skin, face, anything kept
    counts = {}
    for i in range(size * size):
        k = piece[i]
        if k < 0:
            continue
        kind = names[k]
        if kind in ("head", "eye", "quiver"):
            continue
        r, g, b = rgb[i * 3], rgb[i * 3 + 1], rgb[i * 3 + 2]
        h, s, v = colorsys.rgb_to_hsv(r / 255.0, g / 255.0, b / 255.0)
        hue = h * 360.0
        luma = 0.2126 * r + 0.7152 * g + 0.0722 * b
        if kind == "hand" and 5.0 < hue < 45.0 and 0.15 < s < 0.7 and v > 0.4:
            continue  # fingers and skin between the glove straps
        roughness = 0.86
        if kind == "hair":
            c, roughness, what = remap(SILVER, luma * 1.4), 0.5, "hair"
        elif 33.0 < hue < 72.0 and s > 0.3 and v > 0.25:
            c, roughness, what = remap(FOXFIRE, luma), 0.38, "trim"
        elif (hue < 18.0 or hue > 335.0) and s > 0.42 and v > 0.18:
            c, roughness, what = remap(FOXFIRE_DEEP, luma * 1.3), 0.8, "red cloth"
        else:
            pair = {"hood": SNOW, "coat": SNOW, "trousers": ASH, "boot": SLATE, "hand": SLATE, "bracer": SLATE,
                    "belt": LEATHER}[kind]
            c, what = remap(pair, luma), kind
            if kind in ("boot", "hand", "bracer", "belt"):
                roughness = 0.62
        counts[what] = counts.get(what, 0) + 1
        rgb[i * 3:i * 3 + 3] = bytes(int(clamp(ch / 255.0) * 255.0 + 0.5) for ch in c)
        q = int(255 * roughness)
        rough[i * 3:i * 3 + 3] = bytes((q, q, q))
    log("repainted texels: " + ", ".join("%s %d" % kv for kv in sorted(counts.items())))
    return rgb, rough


# =============================================================================================================
# New geometry: the fox mask and tail (material slot "Tsuki_outfit", texture Fox_Outfit_Diffuse.png)
#   outfit map rows (image space, v down): 0.00-0.58 the tail (u round it, v root to tip),
#   0.62-0.94 the mask's face, 0.95-1.00 the ears (u 0-0.5 outside, 0.5-1 inside)
# =============================================================================================================

def add(a, b):
    return (a[0] + b[0], a[1] + b[1], a[2] + b[2])


def sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def scale(a, k):
    return (a[0] * k, a[1] * k, a[2] * k)


def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def unit(a):
    length = math.sqrt(dot(a, a)) or 1.0
    return (a[0] / length, a[1] / length, a[2] / length)


def face_out(part, first_poly, centre_of):
    """Turns each new polygon so its winding faces away from its centre (centre_of(poly index) gives it)."""
    flipped = 0
    for pi in range(first_poly, len(part.polys)):
        ids, uvs = part.polys[pi]
        pts = [part.verts[i] for i in ids]
        n = base.poly_normal(pts)
        mid = scale(tuple(sum(p[k] for p in pts) for k in range(3)), 1.0 / len(pts))
        if dot(n, sub(mid, centre_of(pi))) < 0:
            part.polys[pi] = (list(reversed(ids)), list(reversed(uvs)))
            flipped += 1
    return flipped


def catmull(points, t):
    n = len(points) - 1
    f = clamp(t) * n
    i = min(int(f), n - 1)
    u = f - i
    p0, p1, p2, p3 = points[max(i - 1, 0)], points[i], points[i + 1], points[min(i + 2, n)]
    return tuple(0.5 * ((2 * p1[k]) + (-p0[k] + p2[k]) * u + (2 * p0[k] - 5 * p1[k] + 4 * p2[k] - p3[k]) * u * u
                        + (-p0[k] + 3 * p1[k] - 3 * p2[k] + p3[k]) * u * u * u) for k in range(3))


# The tail: from inside the coat at the small of the back, down and back, then sweeping up to a brush tip, a
# little to her right. FBX space: X her left, Y up, Z forward.
TAIL_PATH = [(0.0, 101.0, -12.5), (0.0, 98.0, -21.0), (-1.0, 92.5, -31.0), (-2.5, 88.5, -42.0), (-4.5, 89.0, -53.0),
             (-6.5, 94.5, -62.0), (-7.5, 102.5, -68.0), (-8.0, 111.0, -70.5)]
TAIL_RADIUS = [3.5, 5.5, 8.5, 10.5, 11.0, 9.8, 7.0, 0.6]


def build_tail(part, weights):
    rings, segs = 30, 16
    first = len(part.verts)
    first_poly = len(part.polys)
    centres = []
    for i in range(rings + 1):
        t = i / rings
        p = catmull(TAIL_PATH, t)
        tangent = unit(sub(catmull(TAIL_PATH, min(1.0, t + 0.01)), catmull(TAIL_PATH, max(0.0, t - 0.01))))
        side = unit(cross(tangent, (0.0, 1.0, 0.0)))
        if dot(side, side) < 0.5:
            side = (1.0, 0.0, 0.0)
        up = unit(cross(side, tangent))
        f = t * (len(TAIL_RADIUS) - 1)
        j = min(int(f), len(TAIL_RADIUS) - 2)
        radius = TAIL_RADIUS[j] + (TAIL_RADIUS[j + 1] - TAIL_RADIUS[j]) * (f - j)
        centres.append(p)
        for s in range(segs + 1):
            a = 2 * math.pi * (s % segs) / segs
            tuft = 1.0 + 0.09 * (noise3(t * 9.0, math.cos(a) * 1.7, math.sin(a) * 1.7) - 0.5) * 2 * smooth(0.1, 0.3, t)
            q = add(p, add(scale(side, math.cos(a) * radius * 1.12 * tuft), scale(up, math.sin(a) * radius * tuft)))
            part.verts.append(q)
            part.weights.append(weights)
    for i in range(rings):
        for s in range(segs):
            a = first + i * (segs + 1) + s
            b = a + 1
            c = a + segs + 1 + 1
            d = a + segs + 1
            u0, u1 = s / segs, (s + 1) / segs
            v0, v1 = 0.58 * i / rings, 0.58 * (i + 1) / rings
            part.polys.append(([a, b, c, d], [(u0, v0), (u1, v0), (u1, v1), (u0, v1)]))
    flipped = face_out(part, first_poly, lambda pi: centres[(pi - first_poly) // segs])
    log("tail: %d rings x %d, %d vertices, from %s to %s (FBX), %d faces turned" %
        (rings, segs, len(part.verts) - first, TAIL_PATH[0], TAIL_PATH[-1], flipped))


# The mask: on the hood's front, tilted up the head (face pointing forward and up), ears standing above the hood.
MASK_CENTRE = (0.0, 196.6, 6.3)
MASK_FACE = unit((0.0, 0.62, 0.78))      # the way the mask looks
MASK_UP = unit(cross(MASK_FACE, (1.0, 0.0, 0.0)))  # from its chin to its brow (back and up along the head)
MASK_SIDE = (1.0, 0.0, 0.0)
MASK_RADII = (7.2, 8.6, 3.6)             # half width, half height, bulge


def mask_point(a, b, bulge=1.0):
    """a, b in -1..1 across the mask (side, chin to brow); the face bulges out on an ellipse."""
    c = math.sqrt(max(0.0, 1.0 - a * a * 0.85 - b * b * 0.85)) * bulge
    return add(MASK_CENTRE, add(scale(MASK_SIDE, a * MASK_RADII[0]),
                                add(scale(MASK_UP, b * MASK_RADII[1]), scale(MASK_FACE, c * MASK_RADII[2]))))


def mask_uv(a, b):
    return (0.5 + 0.5 * a, 0.62 + 0.32 * (0.5 - 0.5 * b))


def build_mask(part, weights):
    first = len(part.verts)
    first_poly = len(part.polys)
    rows, cols = 12, 12
    grid = []
    for i in range(rows + 1):
        b = 1.0 - 2.0 * i / rows
        row = []
        for j in range(cols + 1):
            a = -1.0 + 2.0 * j / cols
            # an oval outline: squeeze the rows towards the middle at the corners, narrower at the chin
            width = math.sqrt(max(0.0, 1.0 - b * b)) * (0.78 + 0.22 * (b + 1) / 2) if abs(b) < 1 else 0.0
            width = max(width, 0.12)
            aa = a * width
            # the snout: the lower middle pushes forward
            snout = math.exp(-((aa / 0.32) ** 2) - ((b + 0.42) / 0.36) ** 2) * 1.35
            p = mask_point(aa, b, 1.0)
            p = add(p, scale(MASK_FACE, snout * 2.6))
            part.verts.append(p)
            part.weights.append(weights)
            row.append((len(part.verts) - 1, mask_uv(aa, b)))
        grid.append(row)
    for i in range(rows):
        for j in range(cols):
            a, b, c, d = grid[i][j], grid[i][j + 1], grid[i + 1][j + 1], grid[i + 1][j]
            part.polys.append(([a[0], b[0], c[0], d[0]], [a[1], b[1], c[1], d[1]]))
    face_out(part, first_poly, lambda pi: sub(MASK_CENTRE, scale(MASK_FACE, 4.0)))
    # the ears: two thin pyramids on the brow edge, leaning out, their tips above the hood
    for side in (-1.0, 1.0):
        root = add(mask_point(0.5 * side, 0.86, 0.6), scale(MASK_FACE, -0.4))
        tip = add(root, add(scale(MASK_UP, 6.8), add(scale(MASK_SIDE, 1.5 * side), scale(MASK_FACE, -0.9))))
        half = 2.4
        front = add(root, scale(MASK_FACE, 1.0))
        back = add(root, scale(MASK_FACE, -1.0))
        left = add(root, scale(MASK_SIDE, -half))
        right = add(root, scale(MASK_SIDE, half))
        base_points = [add(left, scale(MASK_FACE, 0.2)), front, add(right, scale(MASK_FACE, 0.2)), back]
        ids = []
        for p in base_points + [tip]:
            part.verts.append(p)
            part.weights.append(weights)
            ids.append(len(part.verts) - 1)
        l, f, r, bk, t = ids
        ear_first = len(part.polys)
        # front faces are the ear's inside (teal), the back ones its outside (white)
        part.polys.append(([l, f, t], [(0.55, 1.0), (0.75, 1.0), (0.65, 0.95)]))
        part.polys.append(([f, r, t], [(0.75, 1.0), (0.95, 1.0), (0.85, 0.95)]))
        part.polys.append(([r, bk, t], [(0.05, 1.0), (0.25, 1.0), (0.15, 0.95)]))
        part.polys.append(([bk, l, t], [(0.25, 1.0), (0.45, 1.0), (0.35, 0.95)]))
        face_out(part, ear_first, lambda pi, root=root, tip=tip: scale(add(root, tip), 0.5))
    log("mask: centre %.1f %.1f %.1f, looking %.2f %.2f %.2f; %d vertices with the ears" %
        (*MASK_CENTRE, *MASK_FACE, len(part.verts) - first))
    top = max(p[1] for p in part.verts[first:])
    log("mask: ear tips reach y %.1f (the hood's top is about 200)" % top)


def paint_outfit(size):
    rgb = bytearray(size * size * 3)
    fur_root, fur, tip, tip_end = (150, 155, 164), (220, 223, 228), (84, 210, 202), (196, 246, 240)
    white, mark, ink, dot_red = (238, 236, 229), (44, 178, 176), (26, 27, 33), (196, 52, 40)
    for y in range(size):
        v = (y + 0.5) / size
        for x in range(size):
            u = (x + 0.5) / size
            if v < 0.6:
                t = v / 0.58
                strand = noise3(u * 30.0, v * 2.5, 0.5) * 0.65 + noise3(u * 90.0, v * 6.0, 7.5) * 0.35
                c = mix(fur_root, fur, smooth(0.0, 0.22, t))
                c = mix(c, tip, smooth(0.7, 0.86, t))
                c = mix(c, tip_end, smooth(0.9, 1.0, t))
                f = 0.84 + 0.24 * strand
            elif v < 0.945:
                # the mask's face: a = -1..1 across, b = -1 chin .. 1 brow
                a = u * 2 - 1
                b = 1 - 2 * (v - 0.62) / 0.32
                c = white
                # eye slits, slanting up to the outside
                for side in (-1.0, 1.0):
                    ex, ey = a - side * 0.38, b - 0.12 - (a * side - 0.38) * 0.35
                    if (ex / 0.2) ** 2 + (ey / 0.055) ** 2 < 1.0:
                        c = ink
                    # foxfire flames: a brow arc over each eye, sweeping up and out, and a streak down each cheek
                    arc = abs(math.hypot(a - side * 0.3, b - 0.02) - 0.3)
                    if arc < 0.03 and b > 0.2 and a * side > 0.12:
                        c = mark
                    cheek = abs((a * side - 0.5) - (b + 0.05) * 0.45)
                    if cheek < 0.028 and -0.45 < b < -0.05:
                        c = mark
                if math.hypot(a / 0.07, (b - 0.55) / 0.09) < 1.0:
                    c = dot_red  # the shrine mark on the brow
                if math.hypot(a / 0.1, (b + 0.62) / 0.07) < 1.0:
                    c = ink      # the nose, at the snout's tip
                if abs(b + 0.8) < 0.02 and abs(a) < 0.2:
                    c = ink      # the mouth line
                f = 0.97 + 0.05 * noise3(u * 60, v * 60, 1.5)
            elif v >= 0.945:
                c = white if u < 0.5 else mark
                f = 0.96 + 0.06 * noise3(u * 60, v * 60, 2.5)
            else:
                c, f = white, 1.0
            rgb[(y * size + x) * 3:(y * size + x) * 3 + 3] = bytes(int(clamp(ch * f / 255.0) * 255) for ch in c)
    return rgb


# =============================================================================================================
# Writing the new FBX (the same steps as make_player_outfit.rebuild_fbx, for a one-material, per-vertex-normal mesh)
# =============================================================================================================

def rebuild_fbx(mesh, kinds, part, cut, new_material):
    keep_polys = [p for pi, p in enumerate(mesh.polys) if kinds[pi] not in cut]
    log("cut %d polygons (%s), kept %d" % (len(mesh.polys) - len(keep_polys), ", ".join(sorted(cut)), len(keep_polys)))
    used = sorted({v for vs, *_ in keep_polys for v in vs})
    remap_ids = {old: new for new, old in enumerate(used)}
    verts = [mesh.verts[v] for v in used]
    weights = [mesh.weights[v] for v in used]
    uvs = list(mesh.uvs)
    poly_index, uv_index, normals, normals_w, materials = [], [], [], [], []
    for vs, uvi, nrm, nw, mat in keep_polys:
        ids = [remap_ids[v] for v in vs]
        poly_index.extend(ids[:-1] + [~ids[-1]])
        uv_index.extend(uvi)
        for n in nrm:
            normals.extend(n)
        normals_w.extend(nw)
        materials.append(mat)
    first_new = len(verts)
    acc = [[0.0, 0.0, 0.0] for _ in part.verts]
    for ids, _ in part.polys:
        n = base.poly_normal([part.verts[i] for i in ids])
        for i in ids:
            for k in range(3):
                acc[i][k] += n[k]
    vnorm = [unit(tuple(a)) for a in acc]
    verts.extend(part.verts)
    weights.extend(part.weights)
    new_index = mesh.material_count
    for ids, puv in part.polys:
        poly_index.extend([first_new + i for i in ids[:-1]] + [~(first_new + ids[-1])])
        for (u, v) in puv:
            uv_index.append(len(uvs))
            uvs.append((u, 1.0 - v))
        for i in ids:
            normals.extend(vnorm[i])
        normals_w.extend([1.0] * len(ids))
        materials.append(new_index)
    log("added %d vertices and %d polygons of mask and tail" % (len(part.verts), len(part.polys)))

    g = mesh.geometry
    g.find("Vertices").props[0] = ("d", array.array("d", [c for p in verts for c in p]))
    g.find("PolygonVertexIndex").props[0] = ("i", array.array("i", poly_index))
    edges, seen, corners = [], set(), []
    for k, i in enumerate(poly_index):
        corners.append(k)
        if i < 0:
            n = len(corners)
            for j in range(n):
                a = poly_index[corners[j]]
                b = poly_index[corners[(j + 1) % n]]
                a = ~a if a < 0 else a
                b = ~b if b < 0 else b
                key = (min(a, b), max(a, b))
                if key not in seen:
                    seen.add(key)
                    edges.append(corners[j])
            corners = []
    g.find("Edges").props[0] = ("i", array.array("i", edges))
    nl = g.find("LayerElementNormal")
    nl.find("MappingInformationType").props[0] = ("S", b"ByPolygonVertex")
    nl.find("Normals").props[0] = ("d", array.array("d", normals))
    if nl.find("NormalsW") is not None:
        nl.find("NormalsW").props[0] = ("d", array.array("d", normals_w))
    ul = g.find("LayerElementUV")
    ul.find("UV").props[0] = ("d", array.array("d", [c for p in uvs for c in p]))
    ul.find("UVIndex").props[0] = ("i", array.array("i", uv_index))
    ml = g.find("LayerElementMaterial")
    ml.find("MappingInformationType").props[0] = ("S", b"ByPolygon")
    ml.find("Materials").props[0] = ("i", array.array("i", materials))

    per_bone = {}
    for vi, w in enumerate(weights):
        for b, x in w.items():
            per_bone.setdefault(b, []).append((vi, x))
    for bone, cluster in mesh.clusters.items():
        entries = per_bone.get(bone, [])
        idx = cluster.find("Indexes")
        wts = cluster.find("Weights")
        if not entries:
            if idx is not None:
                cluster.children.remove(idx)
                cluster.children.remove(wts)
            continue
        if idx is None:
            idx = Node("Indexes", [("i", array.array("i"))])
            wts = Node("Weights", [("d", array.array("d"))])
            at = cluster.children.index(cluster.find("Transform"))
            cluster.children[at:at] = [idx, wts]
        idx.props[0] = ("i", array.array("i", [e[0] for e in entries]))
        wts.props[0] = ("d", array.array("d", [e[1] for e in entries]))
    missing = set(per_bone) - set(mesh.clusters)
    if missing:
        raise RuntimeError("weights on bones with no cluster: %s" % missing)

    objects = mesh.objects
    template = objects.findall("Material")[-1]
    new_id = max(n.value(0) for n in objects.children if n.props and n.props[0][0] == "L") + 1000
    material = Node("Material", [("L", new_id), ("S", new_material.encode() + b"\x00\x01Material"), template.props[2]],
                    [base.clone(c) for c in template.children], template.sentinel)
    objects.children.insert(objects.children.index(template) + 1, material)
    conns = mesh.connections.children
    model_id = mesh.mesh_model.value(0)
    mat_ids = {m.value(0) for m in objects.findall("Material")}
    last = max(i for i, c in enumerate(conns) if c.props[1][1] in mat_ids and c.props[2][1] == model_id)
    conns.insert(last + 1, base.Node("C", [("S", b"OO"), ("L", new_id), ("L", model_id)]))
    for d in mesh.root.find("Definitions").findall("ObjectType"):
        if d.props[0][1] == b"Material":
            count = d.find("Count")
            count.props[0] = (count.props[0][0], count.props[0][1] + 1)


def main():
    os.makedirs(OUT, exist_ok=True)
    header, version, root, footer = read_fbx(SOURCE)
    mesh = HeroMesh(root)
    log("read %s: %d vertices, %d polygons, %d bones, %d material(s)" %
        (SOURCE, len(mesh.verts), len(mesh.polys), len(mesh.clusters), mesh.material_count))
    for bone in ("Hips", "Spine", "Spine2", "Neck", "Head", "HeadTop_End"):
        b = mesh.bind[bone]
        log("bone %-12s FBX %.1f %.1f %.1f" % (bone, *b))
    kinds = classify(mesh)

    part = base.Part()
    build_tail(part, {"Hips": 1.0})
    build_mask(part, {"Head": 1.0})

    if not os.environ.get("DODGE_OUTFIT_SKIP_BAKE"):
        source_map = extract_diffuse(root, os.path.join(OUT, "akai_source_diffuse.png"))
        rgb = base.load_rgb(source_map, N)
        piece, px, py, pz, names = base.rasterize(mesh, kinds, 0, N)
        rgb, rough = paint_body(rgb, piece, names, N)
        base.save_rgb(os.path.join(OUT, "Fox_Body_Diffuse.png"), N, rgb)
        base.save_rgb(os.path.join(OUT, "Fox_Body_Rough.png"), N, rough)
        base.save_rgb(os.path.join(OUT, "Fox_Body_Normal.png"), 4, bytearray(b"\x80\x80\xff" * 16))
        os.remove(source_map)
        base.save_rgb(os.path.join(OUT, "Fox_Outfit_Diffuse.png"), OUTFIT_N, paint_outfit(OUTFIT_N))
        log("baked Fox_Body_Diffuse.png, Fox_Body_Rough.png (%d px) and Fox_Outfit_Diffuse.png (%d px)" % (N, OUTFIT_N))

    rebuild_fbx(mesh, kinds, part, {"quiver"}, "Tsuki_outfit")
    path = os.path.join(OUT, "Tsuki_Fox.fbx")
    write_fbx(path, header, version, root, footer)
    read_fbx(path)
    log("wrote " + path)
    with open(os.path.join(OUT, "outfit_report.txt"), "w") as f:
        f.write("\n".join(REPORT) + "\n")


if __name__ == "__main__":
    main()
