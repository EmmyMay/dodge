#!/usr/bin/env python3
"""
James's ninja-trial outfit, made from his Mixamo download (pure Python 3, no packages; needs ffmpeg on the PATH).

James arrives in a hoodie, joggers, sneakers, a cap and headphones. This turns him into a trial entrant who
belongs in the temple, while keeping his body, face, skin and every animation:

  * the hoodie and the shirt hem under it become a dark indigo gi jacket (folds and stitching kept from the old
    colour map), with cream crossed lapels (left over right), a gold crest between the shoulder blades and
    pale wrist wraps; the joggers become dark trousers with pale shin wraps; the sneakers turn into dark tabi;
  * the headphones and the cap's peak are cut out of the mesh; the cap's crown becomes a dark cloth head wrap;
  * new skinned geometry is added on a fourth material slot ("James_outfit"): a gold sash around the waist with a
    knot and two hanging ends (every vertex copies the skin weights of the body under it, and the sash is also
    painted on the body underneath, so a bend that pushes the body through it shows sash, not hoodie), and a
    red headband (weighted to the head) with a knot at the back. The headband's long tails are not in the mesh:
    the game simulates them (UDodgeHeadbandTails in Source/Dodge/DodgePlayerOutfit.cpp, anchored at the knot).

Run it from the Dodge folder, then re-import the player:
  python3 -I Tools/make_player_outfit.py
  UnrealEditor Dodge.uproject -run=pythonscript -script="$PWD/Tools/import_player.py" ...   (see that script)

Reads   MixamoDownloads/player/James.fbx and MixamoDownloads/player/James.fbm/*.png
Writes  MixamoDownloads/player/gi/ (git-ignored, like every Mixamo-derived file):
          James_Gi.fbx                        the cut and extended character
          Gi_Body_Diffuse.png, Gi_Body_Rough.png   for the body material (the old Ch06_1001 map)
          Gi_Feet_Diffuse.png, Gi_Feet_Rough.png, Gi_Feet_Normal.png   for the feet and head-wrap material (the old
                                             Ch06_1002 maps; the normal map loses the cap's seams)
          Gi_Outfit_Diffuse.png              sash and headband cloth (generated, no Mixamo pixels)
          outfit_report.txt                  what was cut and added, and the numbers the tails need
"""

import array
import math
import os
import random
import struct
import subprocess
import sys
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SOURCE = os.path.join(ROOT, "MixamoDownloads", "player", "James.fbx")
TEXTURES = os.path.join(ROOT, "MixamoDownloads", "player", "James.fbm")
OUT = os.path.join(ROOT, "MixamoDownloads", "player", "gi")
N = 2048  # baked map size (the Mixamo body map is 4096; 2048 is plenty at the game's distances)

# ---- the look (sRGB albedo, 0-255) --------------------------------------------------------------------------
JACKET = (33, 37, 56)       # dark indigo gi: lighter than the old near-black hoodie so its folds read
JACKET_BACK = (30, 34, 51)
UNDER = (20, 21, 26)        # the under-layer inside the V of the collar
LAPEL = (172, 162, 142)     # cream collar band
PANTS = (26, 27, 35)
WRAP = (128, 121, 108)      # wrist and shin wraps
WRAP_LINE = (78, 73, 66)
SASH = (178, 112, 30)       # gold obi: different from every ninja rank, bright on stone and on snow
SASH_EDGE = (112, 64, 16)
HEADBAND = (158, 22, 18)    # vermilion hachimaki
HEADBAND_EDGE = (96, 12, 10)
TABI = (26, 26, 31)
SOLE = (78, 74, 68)
WRAP_HEAD = (28, 30, 42)    # the cap's crown as a cloth head wrap (HEAD_WRAP_AS_HAIR False)
HAIR = (30, 24, 21)         # or as short black hair
HEAD_WRAP_AS_HAIR = False
CREST = (164, 108, 34)

# Collar lines (front view, x is James's left, y up, cm): the left panel's edge runs from the left of the neck
# down across to the right hip; the right panel's edge mirrors it until it goes under the left panel.
COLLAR_TOP = 158.0
COLLAR_X = 6.5
COLLAR_SLOPE = 0.38
LAPEL_WIDTH = 4.6
SASH_LOW, SASH_HIGH = 93.0, 100.5
SLEEVE_END = 50.0           # |x| where the jacket sleeve ends; the wrist wraps run from there to the hand
CUFF = 1.6
SHIN_LOW, SHIN_HIGH = 22.5, 44.0
HEADBAND_CENTER = (0.0, 2.0)  # (x, z) of the head's vertical axis
HEADBAND_HALF = 1.75

REPORT = []


def log(text):
    print(text)
    REPORT.append(text)


# =============================================================================================================
# Binary FBX reading and writing (version 7.5+ layout; the Mixamo export is 7700)
# =============================================================================================================

class Node:
    __slots__ = ("name", "props", "children", "sentinel")

    def __init__(self, name, props=None, children=None, sentinel=False):
        self.name = name
        self.props = props or []
        self.children = children or []
        self.sentinel = sentinel

    def find(self, name):
        for c in self.children:
            if c.name == name:
                return c
        return None

    def findall(self, name):
        return [c for c in self.children if c.name == name]

    def value(self, index=0):
        return self.props[index][1]


ARRAY_FORMAT = {"f": "f", "d": "d", "l": "q", "i": "i", "b": "B"}


def read_prop(data, off):
    t = chr(data[off])
    off += 1
    if t == "Y":
        return (t, struct.unpack_from("<h", data, off)[0]), off + 2
    if t == "C":
        return (t, data[off]), off + 1
    if t == "I":
        return (t, struct.unpack_from("<i", data, off)[0]), off + 4
    if t == "F":
        return (t, struct.unpack_from("<f", data, off)[0]), off + 4
    if t == "D":
        return (t, struct.unpack_from("<d", data, off)[0]), off + 8
    if t == "L":
        return (t, struct.unpack_from("<q", data, off)[0]), off + 8
    if t in ARRAY_FORMAT:
        count, encoding, length = struct.unpack_from("<III", data, off)
        off += 12
        raw = data[off:off + length]
        off += length
        if encoding == 1:
            raw = zlib.decompress(raw)
        return (t, array.array(ARRAY_FORMAT[t] if t != "l" else "q", raw)), off
    if t in "SR":
        length = struct.unpack_from("<I", data, off)[0]
        off += 4
        return (t, bytes(data[off:off + length])), off + length
    raise ValueError("unknown FBX property type %r at %d" % (t, off))


def read_node(data, off):
    end, count, _ = struct.unpack_from("<QQQ", data, off)
    off += 24
    name_length = data[off]
    off += 1
    if end == 0:
        return None, off
    name = data[off:off + name_length].decode("latin1")
    off += name_length
    props = []
    for _ in range(count):
        p, off = read_prop(data, off)
        props.append(p)
    children = []
    sentinel = False
    if off < end:
        while True:
            child, off = read_node(data, off)
            if child is None:
                sentinel = True
                break
            children.append(child)
    if off != end:
        raise ValueError("FBX node %s ends at %d, expected %d" % (name, off, end))
    return Node(name, props, children, sentinel), end


def read_fbx(path):
    data = open(path, "rb").read()
    if data[:20] != b"Kaydara FBX Binary  ":
        raise ValueError(path + " is not a binary FBX")
    version = struct.unpack_from("<I", data, 23)[0]
    if version < 7500:
        raise ValueError("FBX version %d: this reader handles 7.5+ only" % version)
    off = 27
    top = []
    while True:
        node, off = read_node(data, off)
        if node is None:
            break
        top.append(node)
    footer_id = data[off:off + 16]
    return data[:27], version, Node("", [], top), footer_id


def write_prop(out, prop):
    t, v = prop
    out += t.encode()
    if t == "Y":
        out += struct.pack("<h", v)
    elif t == "C":
        out += struct.pack("<B", v)
    elif t == "I":
        out += struct.pack("<i", v)
    elif t == "F":
        out += struct.pack("<f", v)
    elif t == "D":
        out += struct.pack("<d", v)
    elif t == "L":
        out += struct.pack("<q", v)
    elif t in ARRAY_FORMAT:
        raw = v.tobytes()
        packed = zlib.compress(raw, 6)
        out += struct.pack("<III", len(v), 1, len(packed))
        out += packed
    elif t in "SR":
        out += struct.pack("<I", len(v))
        out += v
    else:
        raise ValueError(t)


def write_node(out, node):
    start = len(out)
    out += b"\0" * 24
    name = node.name.encode("latin1")
    out += bytes([len(name)]) + name
    props_start = len(out)
    for p in node.props:
        write_prop(out, p)
    props_length = len(out) - props_start
    if node.children or node.sentinel:
        for c in node.children:
            write_node(out, c)
        out += b"\0" * 25
    struct.pack_into("<QQQ", out, start, len(out), len(node.props), props_length)


def write_fbx(path, header, version, root, footer_id):
    out = bytearray(header)
    for node in root.children:
        write_node(out, node)
    out += b"\0" * 25
    out += footer_id
    pad = ((len(out) + 15) & ~15) - len(out)
    out += b"\0" * (pad or 16)
    out += struct.pack("<I", version)
    out += b"\0" * 120
    out += b"\xf8\x5a\x8c\x6a\xde\xf5\xd9\x7e\xec\xe9\x0c\xe3\x75\x8f\x29\x0b"
    with open(path, "wb") as f:
        f.write(out)


def name_of(node):
    return node.props[1][1].split(b"\x00")[0].decode("latin1")


# =============================================================================================================
# The mesh
# =============================================================================================================

class Mesh:
    def __init__(self, root):
        self.root = root
        objects = root.find("Objects")
        self.objects = objects
        self.geometry = objects.find("Geometry")
        g = self.geometry
        v = g.find("Vertices").value()
        self.verts = [(v[i], v[i + 1], v[i + 2]) for i in range(0, len(v), 3)]
        uv_layer = g.find("LayerElementUV")
        uv = uv_layer.find("UV").value()
        self.uvs = [(uv[i], uv[i + 1]) for i in range(0, len(uv), 2)]
        normals = g.find("LayerElementNormal")
        nrm = normals.find("Normals").value()
        nrm_w = normals.find("NormalsW").value()
        uv_index = uv_layer.find("UVIndex").value()
        materials = g.find("LayerElementMaterial").find("Materials").value()
        self.polys = []  # (vertex ids, uv ids, normals, normal w, material)
        cur = []
        corner = 0
        start = 0
        for k, i in enumerate(g.find("PolygonVertexIndex").value()):
            last = i < 0
            cur.append(~i if last else i)
            if last:
                n = len(cur)
                self.polys.append((cur, list(uv_index[start:start + n]),
                                   [tuple(nrm[(start + j) * 3:(start + j) * 3 + 3]) for j in range(n)],
                                   list(nrm_w[start:start + n]), materials[len(self.polys)]))
                start += n
                cur = []
        # Skin: bone name -> cluster node, and weights per vertex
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

    def components(self):
        parent = list(range(len(self.verts)))

        def find(x):
            while parent[x] != x:
                parent[x] = parent[parent[x]]
                x = parent[x]
            return x
        for vs, *_ in self.polys:
            for a in vs[1:]:
                ra, rb = find(vs[0]), find(a)
                if ra != rb:
                    parent[ra] = rb
        groups = {}
        for pi, (vs, *_) in enumerate(self.polys):
            groups.setdefault(find(vs[0]), []).append(pi)
        return sorted(groups.values(), key=len, reverse=True)


def dominant_bone(mesh, polys):
    count = {}
    for pi in polys:
        for v in mesh.polys[pi][0]:
            w = mesh.weights[v]
            if w:
                b = max(w, key=w.get)
                count[b] = count.get(b, 0) + 1
    return max(count, key=count.get) if count else ""


def classify(mesh):
    """Names every separate piece of the character (parts are separate meshes in one Mixamo geometry)."""
    kinds = {}
    for polys in mesh.components():
        vids = {v for pi in polys for v in mesh.polys[pi][0]}
        xs = [mesh.verts[v][0] for v in vids]
        ys = [mesh.verts[v][1] for v in vids]
        zs = [mesh.verts[v][2] for v in vids]
        material = mesh.polys[polys[0]][4]
        bone = dominant_bone(mesh, polys)
        if material == 1:
            kind = "lashes"
        elif material == 2:
            kind = "shoe" if bone != "Head" else ("cap peak" if max(zs) > 15.0 else "head wrap")
        elif bone == "Head":
            if max(abs(x) for x in xs) > 10.0 or min(ys) > 172.0:
                kind = "headphones"
            elif len(polys) > 2000:
                kind = "head"
            else:
                kind = "eye"
        elif "Hand" in bone:
            kind = "hand"
        elif bone.startswith("Spine"):
            kind = "jacket"
        elif min(ys) > 70.0 and max(ys) < 95.0:
            kind = "shirt hem"
        else:
            kind = "trousers"
        for pi in polys:
            kinds[pi] = kind
        log("piece %-10s %5d polys, bone %-12s y %.1f..%.1f" % (kind, len(polys), bone, min(ys), max(ys)))
    return kinds


# =============================================================================================================
# Small maths helpers
# =============================================================================================================

def clamp(x, lo=0.0, hi=1.0):
    return lo if x < lo else hi if x > hi else x


def smooth(e0, e1, x):
    t = clamp((x - e0) / (e1 - e0))
    return t * t * (3 - 2 * t)


def mix(a, b, t):
    return tuple(a[i] + (b[i] - a[i]) * t for i in range(3))


def hash3(i, j, k):
    h = (i * 73856093) ^ (j * 19349663) ^ (k * 83492791)
    h = ((h ^ (h >> 13)) * 1274126177) & 0xFFFFFFFF
    return ((h ^ (h >> 16)) & 0xFFFF) / 65535.0


def noise3(x, y, z):
    xi, yi, zi = math.floor(x), math.floor(y), math.floor(z)
    xf, yf, zf = x - xi, y - yi, z - zi
    u, v, w = xf * xf * (3 - 2 * xf), yf * yf * (3 - 2 * yf), zf * zf * (3 - 2 * zf)
    xi, yi, zi = int(xi), int(yi), int(zi)
    c000 = hash3(xi, yi, zi)
    c100 = hash3(xi + 1, yi, zi)
    c010 = hash3(xi, yi + 1, zi)
    c110 = hash3(xi + 1, yi + 1, zi)
    c001 = hash3(xi, yi, zi + 1)
    c101 = hash3(xi + 1, yi, zi + 1)
    c011 = hash3(xi, yi + 1, zi + 1)
    c111 = hash3(xi + 1, yi + 1, zi + 1)
    x00 = c000 + (c100 - c000) * u
    x10 = c010 + (c110 - c010) * u
    x01 = c001 + (c101 - c001) * u
    x11 = c011 + (c111 - c011) * u
    y0 = x00 + (x10 - x00) * v
    y1 = x01 + (x11 - x01) * v
    return y0 + (y1 - y0) * w


# =============================================================================================================
# Images through ffmpeg (raw RGB in and out)
# =============================================================================================================

def load_rgb(path, size):
    raw = subprocess.run(["ffmpeg", "-loglevel", "error", "-i", path, "-vf", "scale=%d:%d:flags=area" % (size, size),
                          "-f", "rawvideo", "-pix_fmt", "rgb24", "-"], check=True, capture_output=True).stdout
    if len(raw) != size * size * 3:
        raise RuntimeError("could not decode " + path)
    return bytearray(raw)


def save_rgb(path, size, rgb):
    subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", "%dx%d" % (size, size),
                    "-i", "-", "-frames:v", "1", path], input=bytes(rgb), check=True)


# =============================================================================================================
# Baking: where on the body each texel is (bind pose), then a colour per texel
# =============================================================================================================

def rasterize(mesh, kinds, material, size):
    """Per texel of one material's map: the piece it belongs to and its bind-pose position (-1 = none)."""
    kind_ids = {}
    piece = array.array("b", [-1]) * (size * size)
    px = array.array("f", [0.0]) * (size * size)
    py = array.array("f", [0.0]) * (size * size)
    pz = array.array("f", [0.0]) * (size * size)
    for grow in (1.5, 0.0):  # first a grown pass (gutters for filtering), then the exact one on top
        for pi, (vs, uvi, _, _, mat) in enumerate(mesh.polys):
            if mat != material:
                continue
            kind = kind_ids.setdefault(kinds[pi], len(kind_ids))
            for k in range(1, len(vs) - 1):
                corners = (0, k, k + 1)
                p = [(mesh.uvs[uvi[c]][0] * size - 0.5, (1.0 - mesh.uvs[uvi[c]][1]) * size - 0.5) for c in corners]
                q = [mesh.verts[vs[c]] for c in corners]
                (ax, ay), (bx, by), (cx, cy) = p
                area = (bx - ax) * (cy - ay) - (cx - ax) * (by - ay)
                if abs(area) < 1e-9:
                    continue
                sign = 1.0 if area > 0 else -1.0
                edges = []
                for (x0, y0), (x1, y1) in (((bx, by), (cx, cy)), ((cx, cy), (ax, ay)), ((ax, ay), (bx, by))):
                    length = math.hypot(x1 - x0, y1 - y0) or 1e-9
                    edges.append((x0, y0, x1, y1, length))
                lo_x = max(0, int(min(ax, bx, cx) - grow))
                hi_x = min(size - 1, int(max(ax, bx, cx) + grow) + 1)
                lo_y = max(0, int(min(ay, by, cy) - grow))
                hi_y = min(size - 1, int(max(ay, by, cy) + grow) + 1)
                inv = 1.0 / area
                for yy in range(lo_y, hi_y + 1):
                    for xx in range(lo_x, hi_x + 1):
                        # signed distances (px) to the three edges, positive inside
                        inside = True
                        for x0, y0, x1, y1, length in edges:
                            if sign * ((x1 - x0) * (yy - y0) - (xx - x0) * (y1 - y0)) / length < -grow - 1e-6:
                                inside = False
                                break
                        if not inside:
                            continue
                        w0 = ((bx - xx) * (cy - yy) - (cx - xx) * (by - yy)) * inv
                        w1 = ((cx - xx) * (ay - yy) - (ax - xx) * (cy - yy)) * inv
                        w2 = 1.0 - w0 - w1
                        i = yy * size + xx
                        piece[i] = kind
                        px[i] = w0 * q[0][0] + w1 * q[1][0] + w2 * q[2][0]
                        py[i] = w0 * q[0][1] + w1 * q[1][1] + w2 * q[2][1]
                        pz[i] = w0 * q[0][2] + w1 * q[1][2] + w2 * q[2][2]
    names = {v: k for k, v in kind_ids.items()}
    return piece, px, py, pz, names


def box_blur_luma(rgb, size, radius):
    luma = array.array("f", [0.0]) * (size * size)
    for i in range(size * size):
        luma[i] = 0.2126 * rgb[i * 3] + 0.7152 * rgb[i * 3 + 1] + 0.0722 * rgb[i * 3 + 2]
    tmp = array.array("f", [0.0]) * (size * size)
    span = 2 * radius + 1
    for y in range(size):
        row = y * size
        acc = 0.0
        for x in range(-radius, radius + 1):
            acc += luma[row + min(size - 1, max(0, x))]
        for x in range(size):
            tmp[row + x] = acc / span
            acc += luma[row + min(size - 1, x + radius + 1)] - luma[row + max(0, x - radius)]
    out = array.array("f", [0.0]) * (size * size)
    for x in range(size):
        acc = 0.0
        for y in range(-radius, radius + 1):
            acc += tmp[min(size - 1, max(0, y)) * size + x]
        for y in range(size):
            out[y * size + x] = acc / span
            acc += tmp[min(size - 1, y + radius + 1) * size + x] - tmp[max(0, y - radius) * size + x]
    return luma, out


def lapel_mask(x, y, z):
    """0..1 cream collar band, plus the inside of the V (2 = under-layer). Front of the jacket only."""
    if z < -1.0 or y < 74.0 or y > COLLAR_TOP + 8.0:
        return 0.0, 0.0
    width = LAPEL_WIDTH * math.sqrt(1 + COLLAR_SLOPE * COLLAR_SLOPE)
    yy = min(y, COLLAR_TOP)
    flare = max(0.0, y - COLLAR_TOP) * 0.9  # above the collar line the band opens round the neck
    if y >= SASH_LOW:
        left = COLLAR_X + flare - COLLAR_SLOPE * (COLLAR_TOP - yy)
    else:  # under the sash the jacket's front edge drops nearly straight to the hem, on the flat front of the thigh
        # (the step from the collar line is hidden under the sash); further round, the skirt's folds break it up
        if z < 2.0:
            return 0.0, 0.0
        left = -9.5 - 0.1 * (SASH_LOW - y)
    right = -COLLAR_X - flare + COLLAR_SLOPE * (COLLAR_TOP - yy)
    soft = 0.35
    band_left = smooth(left - soft, left + soft, x) * (1 - smooth(left + width - soft, left + width + soft, x))
    over_left = smooth(left - soft, left + soft, x)
    band_right = smooth(right - width - soft, right - width + soft, x) * (1 - smooth(right - soft, right + soft, x))
    band_right *= 1 - over_left
    inside = (1 - over_left) * smooth(right - soft, right + soft, x)
    if y < SASH_LOW:
        band_right = 0.0
        inside = 0.0
    return max(band_left, band_right), inside


def crest_mask(x, y, z):
    """A gold ring with a four-point star (a shuriken) between the shoulder blades."""
    if z > -4.0:
        return 0.0
    dx, dy = x, y - 136.0
    r = math.hypot(dx, dy)
    if r > 7.0:
        return 0.0
    ring = smooth(5.0, 5.3, r) * (1 - smooth(6.0, 6.3, r))
    a = math.atan2(dy, dx) + math.pi / 4
    star_r = 1.0 + 3.4 * abs(math.cos(2 * a)) ** 6
    star = 1 - smooth(star_r - 0.25, star_r + 0.05, r)
    hole = smooth(0.55, 0.8, r)
    return max(ring, star * hole)


def wrap_stripes(along, angle):
    """Diagonal bands of a wrapped strip of cloth: 0 between turns, 1 on the line where turns overlap."""
    t = (along / 2.3 + angle / (2 * math.pi)) % 1.0
    return smooth(0.80, 0.9, t) * (1 - smooth(0.92, 0.99, t))


def paint_body(rgb, piece, px, py, pz, names, size):
    luma, blur = box_blur_luma(rgb, size, 9)
    rough = bytearray(size * size * 3)
    for i in range(size * size):
        g = int(255 * 0.55)  # default: skin and anything kept
        rough[i * 3:i * 3 + 3] = bytes((g, g, g))
    for i in range(size * size):
        k = piece[i]
        if k < 0:
            continue
        kind = names[k]
        if kind in ("head", "eye", "hand", "lashes", "headphones"):
            continue
        x, y, z = px[i], py[i], pz[i]
        detail = clamp(luma[i] / max(blur[i], 1.0), 0.6, 1.45)
        detail = 1 + (detail - 1) * 0.75
        n = noise3(x * 0.35, y * 0.35, z * 0.35) * 0.6 + noise3(x * 1.3, y * 1.3, z * 1.3) * 0.4
        mottle = 0.93 + 0.14 * n
        r = 0.86
        if kind in ("jacket", "shirt hem"):
            if abs(x) > SLEEVE_END - 4.0 and y > 125.0:  # forearm: sleeve end then the wrist wraps
                ax = abs(x)
                if ax > SLEEVE_END + CUFF:
                    angle = math.atan2(z + 3.5, y - 146.5)
                    c = mix(WRAP, WRAP_LINE, wrap_stripes(ax, angle) * 0.8)
                    c = mix(c, WRAP_LINE, smooth(SLEEVE_END + CUFF + 0.6, SLEEVE_END + CUFF, ax) * 0.7)
                elif ax > SLEEVE_END:
                    c = mix(JACKET, (20, 22, 34), 0.6)  # the sleeve's folded hem
                else:
                    c = JACKET
            else:
                c = JACKET if z > -2.0 else JACKET_BACK
                if kind == "shirt hem":
                    c = mix(JACKET, (20, 22, 34), smooth(78.5, 76.0, y) * 0.8)  # the jacket's hem
                band, inside = lapel_mask(x, y, z)
                if inside > 0:
                    c = mix(c, UNDER, inside)
                if band > 0:
                    c = mix(c, LAPEL, band)
                crest = crest_mask(x, y, z)
                if crest > 0:
                    c = mix(c, CREST, crest * 0.92)
                if SASH_LOW - 0.6 < y < SASH_HIGH + 0.6:
                    s = smooth(SASH_LOW - 0.6, SASH_LOW, y) * (1 - smooth(SASH_HIGH, SASH_HIGH + 0.6, y))
                    edge = max(smooth(SASH_LOW + 0.9, SASH_LOW + 0.5, y), smooth(SASH_HIGH - 0.9, SASH_HIGH - 0.5, y))
                    c = mix(c, mix(SASH, SASH_EDGE, edge * 0.7), s)
        elif kind == "trousers":
            c = PANTS
            if SHIN_LOW < y < SHIN_HIGH + 0.8:
                side = 1.0 if x > 0 else -1.0
                angle = math.atan2(z + 2.5, x - side * 14.0)
                w = mix(WRAP, WRAP_LINE, wrap_stripes(y, angle * side) * 0.8)
                w = mix(w, WRAP_LINE, smooth(SHIN_HIGH - 0.8, SHIN_HIGH, y) * 0.8)
                c = mix(c, w, 1 - smooth(SHIN_HIGH, SHIN_HIGH + 0.8, y))
        else:
            continue
        out = tuple(clamp(c[j] * detail * mottle / 255.0) * 255.0 for j in range(3))
        rgb[i * 3:i * 3 + 3] = bytes(int(v + 0.5) for v in out)
        g = int(255 * r)
        rough[i * 3:i * 3 + 3] = bytes((g, g, g))
    return rgb, rough


def paint_feet(rgb, piece, px, py, pz, names, size):
    luma, blur = box_blur_luma(rgb, size, 9)
    rough = bytearray(b"\xd8" * (size * size * 3))
    for i in range(size * size):
        k = piece[i]
        if k < 0:
            continue
        kind = names[k]
        x, y, z = px[i], py[i], pz[i]
        detail = clamp(luma[i] / max(blur[i], 1.0), 0.7, 1.3)
        n = noise3(x * 0.5, y * 0.5, z * 0.5)
        if kind == "shoe":
            detail = 1 + (detail - 1) * 0.5
            c = mix(TABI, SOLE, smooth(2.6, 1.6, y))
            # split-toe seam on top of the toes
            side = 1.0 if x > 0 else -1.0
            seam = (1 - smooth(0.15, 0.45, abs(x - side * 13.6))) * smooth(9.0, 12.0, z) * smooth(2.5, 4.0, y)
            c = mix(c, (16, 16, 20), seam * 0.8)
        elif kind in ("head wrap", "cap peak"):
            if HEAD_WRAP_AS_HAIR:  # short black hair under the headband
                detail = 1 + (detail - 1) * 0.12
                grain = noise3(x * 2.6, y * 2.6, z * 2.6) * 0.55 + noise3(x * 8.0, y * 8.0, z * 8.0) * 0.45
                c = tuple(ch * (0.62 + 0.7 * grain) for ch in HAIR)
                rough[i * 3:i * 3 + 3] = b"\x8c\x8c\x8c"
            else:  # loose diagonal folds of a wrapped cloth
                detail = 1 + (detail - 1) * 0.35
                fold = 0.5 + 0.5 * math.sin((y * 0.9 + z * 0.35 + x * 0.25) * 1.3 + n * 2.5)
                c = mix(WRAP_HEAD, (18, 20, 30), fold * 0.45)
        else:
            continue
        mottle = 0.94 + 0.12 * n
        out = tuple(clamp(c[j] * detail * mottle / 255.0) * 255.0 for j in range(3))
        rgb[i * 3:i * 3 + 3] = bytes(int(v + 0.5) for v in out)
    return rgb, rough


def paint_outfit(size=512):
    """The new geometry's cloth: rows 0-0.25 headband red (v across the band), 0.25-0.5 sash gold, 0.5-0.75 plain
    red (knot, tails), 0.75-1 plain gold (knot, ends). Only generated colours, so it has no Mixamo pixels."""
    rgb = bytearray(size * size * 3)
    for y in range(size):
        v = (y + 0.5) / size
        for x in range(size):
            u = (x + 0.5) / size
            n = noise3(u * 40, v * 40, 0.5) * 0.5 + noise3(u * 160, v * 160, 3.5) * 0.5
            weave = 0.5 + 0.5 * math.sin(u * 2 * math.pi * 96) * math.sin(v * 2 * math.pi * 96)
            if v < 0.25:
                t = v / 0.25
                edge = max(smooth(0.16, 0.08, t), smooth(0.84, 0.92, t))
                c = mix(HEADBAND, HEADBAND_EDGE, edge * 0.8)
            elif v < 0.5:
                t = (v - 0.25) / 0.25
                edge = max(smooth(0.12, 0.06, t), smooth(0.88, 0.94, t))
                stripe = smooth(0.48, 0.5, t) * (1 - smooth(0.5, 0.52, t)) * 0.25
                c = mix(SASH, SASH_EDGE, edge * 0.75 + stripe)
            elif v < 0.75:
                c = HEADBAND
            else:
                c = SASH
            f = (0.92 + 0.1 * n) * (0.95 + 0.07 * weave)
            rgb[(y * size + x) * 3:(y * size + x) * 3 + 3] = bytes(int(clamp(ch * f / 255.0) * 255) for ch in c)
    return rgb


# =============================================================================================================
# New geometry: sash, headband, knots (skinned; added to the FBX on a fourth material)
# =============================================================================================================

class Part:
    def __init__(self):
        self.verts = []    # positions (FBX space)
        self.weights = []  # dict bone -> weight
        self.polys = []    # list of (vertex index list, uv list, normal list)


_points_cache = {}


def body_points(mesh, kinds, wanted, centre):
    """(angle round the axis in degrees, 0 = front, 90 = James's left; radius; height) of every vertex of the pieces."""
    key = (wanted, centre)
    if key not in _points_cache:
        cx, cz = centre
        ids = {v for pi, (vs, *_) in enumerate(mesh.polys) if kinds[pi] in wanted for v in vs}
        pts = []
        for v in ids:
            x, y, z = mesh.verts[v]
            pts.append((math.degrees(math.atan2(x - cx, z - cz)) % 360.0, math.hypot(x - cx, z - cz), y))
        _points_cache[key] = pts
    return _points_cache[key]


def column_radius(points, angle, spread, y_lo, y_hi):
    best = 0.0
    for a, r, y in points:
        if r > best and y_lo <= y <= y_hi and abs((a - angle + 180.0) % 360.0 - 180.0) <= spread:
            best = r
    return best


def fill_and_smooth(values):
    n = len(values)
    for _ in range(4):
        values = [v if v > 0 else max(values[(s - 1) % n], values[(s + 1) % n]) for s, v in enumerate(values)]
    return [max(values[s], (values[(s - 1) % n] + 2 * values[s] + values[(s + 1) % n]) / 4) for s in range(n)]


def nearest_weights(mesh, kinds, wanted, point, count=4):
    cands = getattr(nearest_weights, "cache", {}).get(wanted)
    if cands is None:
        ids = sorted({v for pi, (vs, *_) in enumerate(mesh.polys) if kinds[pi] in wanted for v in vs})
        cands = [(mesh.verts[v], mesh.weights[v]) for v in ids if mesh.weights[v]]
        nearest_weights.cache = getattr(nearest_weights, "cache", {})
        nearest_weights.cache[wanted] = cands
    best = sorted(cands, key=lambda c: (c[0][0] - point[0]) ** 2 + (c[0][1] - point[1]) ** 2 + (c[0][2] - point[2]) ** 2)[:count]
    total = {}
    norm = 0.0
    for pos, w in best:
        d = math.sqrt((pos[0] - point[0]) ** 2 + (pos[1] - point[1]) ** 2 + (pos[2] - point[2]) ** 2)
        k = 1.0 / (d + 0.3) ** 2
        norm += k
        for b, x in w.items():
            total[b] = total.get(b, 0.0) + x * k
    out = {b: x / norm for b, x in total.items()}
    # at most 4 influences, renormalised
    top = sorted(out.items(), key=lambda kv: -kv[1])[:4]
    s = sum(x for _, x in top)
    return {b: x / s for b, x in top if x / s > 0.01}


def ring_band(part, mesh, kinds, wanted, centre, height_of, half, rows, segments, v_lo, v_hi, u_repeat, weight_of,
              spread=7.0, extra=0.0):
    """A closed band round the body: rows are (height offset / half, radius offset cm, v 0..1 across)."""
    cx, cz = centre
    points = body_points(mesh, kinds, wanted, centre)
    per_column = fill_and_smooth([column_radius(points, s * 360.0 / segments, spread,
                                                height_of(s * 360.0 / segments) - half - 0.8,
                                                height_of(s * 360.0 / segments) + half + 0.8)
                                  for s in range(segments)])
    grid = []
    for s in range(segments + 1):
        col = []
        a = (s % segments) * 360.0 / segments
        rad = math.radians(a)
        base = per_column[s % segments] + extra
        for (h, dr, v) in rows:
            y = height_of(a) + h * half
            r = base + dr
            p = (cx + math.sin(rad) * r, y, cz + math.cos(rad) * r)
            col.append(p)
        grid.append(col)
    first = len(part.verts)
    for s in range(segments + 1):
        for j, p in enumerate(grid[s]):
            part.verts.append(p)
            part.weights.append(weight_of(p))
    stride = len(rows)
    for s in range(segments):
        for j in range(len(rows) - 1):
            a = first + s * stride + j
            b = first + (s + 1) * stride + j
            c = b + 1
            d = a + 1
            us = (s / segments * u_repeat, (s + 1) / segments * u_repeat)
            uv = [(us[0], v_lo + (v_hi - v_lo) * rows[j][2]), (us[1], v_lo + (v_hi - v_lo) * rows[j][2]),
                  (us[1], v_lo + (v_hi - v_lo) * rows[j + 1][2]), (us[0], v_lo + (v_hi - v_lo) * rows[j + 1][2])]
            part.polys.append(([a, d, c, b], [uv[0], uv[3], uv[2], uv[1]]))
    return per_column


def blob(part, centre, radii, axes, weights, uv_centre, uv_size, rings=7, segs=12, squash=None):
    """An ellipsoid knot. axes = (side, up, out) unit vectors; radii along them."""
    first = len(part.verts)
    side, up, out = axes
    for i in range(rings + 1):
        th = math.pi * i / rings
        for j in range(segs + 1):
            ph = 2 * math.pi * j / segs
            a, b, c = math.sin(th) * math.cos(ph), math.cos(th), math.sin(th) * math.sin(ph)
            # flatten the back half against the body
            if c < 0:
                c *= 0.35
            p = tuple(centre[k] + side[k] * a * radii[0] + up[k] * b * radii[1] + out[k] * c * radii[2] for k in range(3))
            part.verts.append(p)
            part.weights.append(weights)
    for i in range(rings):
        for j in range(segs):
            a = first + i * (segs + 1) + j
            b = a + 1
            c = a + segs + 1 + 1
            d = a + segs + 1
            uv = [(uv_centre[0] + uv_size * (j / segs - 0.5), uv_centre[1] + uv_size * (i / rings - 0.5)) for _ in range(1)]
            u0, v0 = uv_centre[0] + uv_size * (j / segs - 0.5), uv_centre[1] + uv_size * 0.5 * (i / rings - 0.5)
            u1, v1 = uv_centre[0] + uv_size * ((j + 1) / segs - 0.5), uv_centre[1] + uv_size * 0.5 * ((i + 1) / rings - 0.5)
            part.polys.append(([a, d, c, b], [(u0, v0), (u0, v1), (u1, v1), (u1, v0)]))


def ribbon(part, path, widths, sides, weight_of, uv_v, offset_out):
    """A flat hanging ribbon along path (list of points), each row spanning widths[i] along sides[i]."""
    first = len(part.verts)
    for p, w, s in zip(path, widths, sides):
        for t in (-0.5, 0.0, 0.5):
            q = tuple(p[k] + s[k] * w * t for k in range(3))
            part.verts.append(q)
            part.weights.append(weight_of(q))
    rows = len(path)
    for i in range(rows - 1):
        for j in range(2):
            a = first + i * 3 + j
            b = a + 1
            c = a + 3 + 1
            d = a + 3
            v0 = uv_v[0] + (uv_v[1] - uv_v[0]) * (j / 2)
            v1 = uv_v[0] + (uv_v[1] - uv_v[0]) * ((j + 1) / 2)
            u0, u1 = i / (rows - 1), (i + 1) / (rows - 1)
            part.polys.append(([a, b, c, d], [(u0, v0), (u0, v1), (u1, v1), (u1, v0)]))


def build_outfit(mesh, kinds):
    part = Part()
    head_weight = {"Head": 1.0}

    # ---- headband: level across the brow, a little lower at the back, over the head wrap's lower edge ----
    def band_height(a):
        return 172.05 + 0.85 * math.cos(math.radians(a))

    rows = [(-1.0, -0.45, 0.0), (-0.9, -0.05, 0.06), (-0.4, 0.12, 0.3), (0.4, 0.12, 0.7), (0.9, -0.05, 0.94),
            (1.0, -0.45, 1.0)]
    band_r = ring_band(part, mesh, kinds, ("head", "head wrap"), HEADBAND_CENTER, band_height, HEADBAND_HALF, rows, 72,
                       0.015, 0.235, 6.0, lambda p: head_weight, spread=6.0, extra=0.3)
    back = band_r[36] + 0.4
    knot = (HEADBAND_CENTER[0], band_height(180.0), HEADBAND_CENTER[1] - back - 1.1)
    blob(part, knot, (2.6, 1.8, 1.4), ((1, 0, 0), (0, 1, 0), (0, 0, -1)), head_weight, (0.5, 0.625), 0.4)
    log("headband: radius front %.1f, sides %.1f/%.1f, back %.1f; knot at %.2f %.2f %.2f (FBX)" %
        (band_r[0], band_r[18], band_r[54], band_r[36], *knot))
    ue = (knot[0], knot[2] - 1.0, knot[1])  # UE mesh space = (x, z, y); the tails start just behind the knot
    log("TAILS: knot anchor in UE mesh space (ref pose) = FVector(%.2ff, %.2ff, %.2ff)" % ue)

    # ---- sash: round the hips, skinned like the jacket under it ----
    def sash_height(a):
        return (SASH_LOW + SASH_HIGH) / 2

    half = (SASH_HIGH - SASH_LOW) / 2
    rows = [(-1.0, -0.5, 0.0), (-0.93, 0.0, 0.05), (-0.5, 0.22, 0.3), (0.5, 0.22, 0.7), (0.93, 0.0, 0.95), (1.0, -0.5, 1.0)]
    jacket = ("jacket",)
    sash_r = ring_band(part, mesh, kinds, jacket, (0.0, 2.0), sash_height, half, rows, 96, 0.265, 0.485, 8.0,
                       lambda p: nearest_weights(mesh, kinds, jacket, p), spread=5.0, extra=0.7)
    # knot a little to James's left of centre, and two hanging ends over the jacket's skirt
    knot_angle = 12.0
    s = int(round(knot_angle / 3.75)) % 96
    r = sash_r[s] + 0.7 + 1.3
    a = math.radians(knot_angle)
    centre = (math.sin(a) * r, (SASH_LOW + SASH_HIGH) / 2 + 0.3, 2.0 + math.cos(a) * r)
    side = (math.cos(a), 0.0, -math.sin(a))
    out = (math.sin(a), 0.0, math.cos(a))
    blob(part, centre, (3.8, 2.5, 1.7), (side, (0, 1, 0), out), nearest_weights(mesh, kinds, jacket, centre),
         (0.5, 0.875), 0.4)
    skirt = ("jacket", "shirt hem")
    for k, (top_angle, bottom_angle, bottom_y, width) in enumerate(((knot_angle + 4.0, knot_angle + 14.0, 76.5, 5.0),
                                                                    (knot_angle - 3.0, knot_angle - 11.0, 79.0, 4.6))):
        path, widths, sides = [], [], []
        rows_n = 9
        for i in range(rows_n):
            t = i / (rows_n - 1)
            y = (SASH_LOW + 1.0) + (bottom_y - SASH_LOW - 1.0) * t
            ang = top_angle + (bottom_angle - top_angle) * t
            surface = column_radius(body_points(mesh, kinds, skirt, (0.0, 2.0)), ang % 360.0, 6.0, y - 1.5, y + 1.5)
            lift = 1.6 * (1 - smooth(0.0, 0.35, t)) + 0.9  # over the knot and sash first, then on the skirt
            rr = surface + lift + 0.15 * math.sin(t * 7 + k)
            aa = math.radians(ang)
            path.append((math.sin(aa) * rr, y, 2.0 + math.cos(aa) * rr))
            widths.append(width * (1 + 0.1 * t))
            sides.append((math.cos(aa), 0.0, -math.sin(aa)))
        ribbon(part, path, widths, sides, lambda p: nearest_weights(mesh, kinds, skirt, p), (0.77, 0.98), 0.0)
    log("sash: radius front %.1f, sides %.1f/%.1f, back %.1f; knot at %.1f %.1f %.1f" %
        (sash_r[0], sash_r[24], sash_r[72], sash_r[48], *centre))
    return part


def poly_normal(points):
    nx = ny = nz = 0.0
    for i in range(len(points)):
        x0, y0, z0 = points[i]
        x1, y1, z1 = points[(i + 1) % len(points)]
        nx += (y0 - y1) * (z0 + z1)
        ny += (z0 - z1) * (x0 + x1)
        nz += (x0 - x1) * (y0 + y1)
    length = math.sqrt(nx * nx + ny * ny + nz * nz) or 1.0
    return (nx / length, ny / length, nz / length)


# =============================================================================================================
# Writing the new FBX
# =============================================================================================================

def rebuild_fbx(mesh, kinds, part):
    cut = {"headphones", "cap peak"}
    keep_polys = [p for pi, p in enumerate(mesh.polys) if kinds[pi] not in cut]
    log("cut %d polygons (headphones and the cap's peak), kept %d" % (len(mesh.polys) - len(keep_polys), len(keep_polys)))
    used = sorted({v for vs, *_ in keep_polys for v in vs})
    remap = {old: new for new, old in enumerate(used)}
    verts = [mesh.verts[v] for v in used]
    weights = [mesh.weights[v] for v in used]
    uvs = list(mesh.uvs)

    poly_index, uv_index, normals, normals_w, materials = [], [], [], [], []
    for vs, uvi, nrm, nw, mat in keep_polys:
        ids = [remap[v] for v in vs]
        poly_index.extend(ids[:-1] + [~ids[-1]])
        uv_index.extend(uvi)
        for n in nrm:
            normals.extend(n)
        normals_w.extend(nw)
        materials.append(mat)

    # new geometry: smooth normals per vertex from the faces round it
    base = len(verts)
    acc = [[0.0, 0.0, 0.0] for _ in part.verts]
    for ids, _ in part.polys:
        n = poly_normal([part.verts[i] for i in ids])
        for i in ids:
            for k in range(3):
                acc[i][k] += n[k]
    vnorm = []
    for a in acc:
        length = math.sqrt(sum(c * c for c in a)) or 1.0
        vnorm.append((a[0] / length, a[1] / length, a[2] / length))
    verts.extend(part.verts)
    weights.extend(part.weights)
    for ids, puv in part.polys:
        poly_index.extend([base + i for i in ids[:-1]] + [~(base + ids[-1])])
        for (u, v) in puv:
            uv_index.append(len(uvs))
            uvs.append((u, 1.0 - v))
        for i in ids:
            normals.extend(vnorm[i])
        normals_w.extend([1.0] * len(ids))
        materials.append(3)
    log("added %d vertices and %d polygons of sash and headband" % (len(part.verts), len(part.polys)))

    g = mesh.geometry
    g.find("Vertices").props[0] = ("d", array.array("d", [c for p in verts for c in p]))
    g.find("PolygonVertexIndex").props[0] = ("i", array.array("i", poly_index))
    # Edges: one polygon-vertex index per unique edge
    edges, seen, start = [], set(), 0
    corners = []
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
    nl.find("Normals").props[0] = ("d", array.array("d", normals))
    nl.find("NormalsW").props[0] = ("d", array.array("d", normals_w))
    ul = g.find("LayerElementUV")
    ul.find("UV").props[0] = ("d", array.array("d", [c for p in uvs for c in p]))
    ul.find("UVIndex").props[0] = ("i", array.array("i", uv_index))
    g.find("LayerElementMaterial").find("Materials").props[0] = ("i", array.array("i", materials))

    # skin clusters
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

    # a fourth material, James_outfit, connected to the mesh after the other three
    objects = mesh.objects
    template = objects.findall("Material")[-1]
    new_id = max(n.value(0) for n in objects.children if n.props and n.props[0][0] == "L") + 1000
    material = Node("Material", [("L", new_id), ("S", b"James_outfit\x00\x01Material"), template.props[2]],
                    [clone(c) for c in template.children], template.sentinel)
    objects.children.insert(objects.children.index(template) + 1, material)
    conns = mesh.connections.children
    model_id = mesh.mesh_model.value(0)
    mat_ids = {m.value(0) for m in objects.findall("Material")}
    last = max(i for i, c in enumerate(conns) if c.props[1][1] in mat_ids and c.props[2][1] == model_id)
    conns.insert(last + 1, Node("C", [("S", b"OO"), ("L", new_id), ("L", model_id)]))
    # Definitions: one more Material object
    for d in mesh.root.find("Definitions").findall("ObjectType"):
        if d.props[0][1] == b"Material":
            count = d.find("Count")
            count.props[0] = (count.props[0][0], count.props[0][1] + 1)


def clone(node):
    return Node(node.name, list(node.props), [clone(c) for c in node.children], node.sentinel)


# =============================================================================================================

def main():
    os.makedirs(OUT, exist_ok=True)
    header, version, root, footer = read_fbx(SOURCE)
    mesh = Mesh(root)
    log("read %s: %d vertices, %d polygons, %d bones" % (SOURCE, len(mesh.verts), len(mesh.polys), len(mesh.clusters)))
    for bone in ("Hips", "Spine1", "Spine2", "Neck", "Head", "LeftShoulder", "RightShoulder"):
        b = mesh.bind[bone]
        log("bone %-13s FBX %.1f %.1f %.1f   UE mesh %.1f %.1f %.1f" % (bone, b[0], b[1], b[2], b[0], b[2], b[1]))
    kinds = classify(mesh)

    # The back of the head, neck and upper back, for the tails' collision spheres
    for y in (176, 170, 164, 158, 152, 146, 140, 134):
        zs = [mesh.verts[v][2] for pi, (vs, *_) in enumerate(mesh.polys) if kinds[pi] in ("head", "head wrap", "jacket")
              for v in vs if abs(mesh.verts[v][1] - y) < 1.0 and abs(mesh.verts[v][0]) < 4.0]
        if zs:
            log("back surface at y %d: z %.1f (front %.1f)" % (y, min(zs), max(zs)))

    part = build_outfit(mesh, kinds)

    bake = not os.environ.get("DODGE_OUTFIT_SKIP_BAKE")  # set it to try geometry changes quickly
    for material, source, name, painter in () if not bake else ((0, "Ch06_1001_Diffuse.png", "Body", paint_body),
                                            (2, "Ch06_1002_Diffuse.png", "Feet", paint_feet)):
        rgb = load_rgb(os.path.join(TEXTURES, source), N)
        piece, px, py, pz, names = rasterize(mesh, kinds, material, N)
        rgb, rough = painter(rgb, piece, px, py, pz, names, N)
        save_rgb(os.path.join(OUT, "Gi_%s_Diffuse.png" % name), N, rgb)
        save_rgb(os.path.join(OUT, "Gi_%s_Rough.png" % name), N, rough)
        if material == 2:
            # the cap's seams and button live in its normal map: flatten it under the head wrap
            normal = load_rgb(os.path.join(TEXTURES, "Ch06_1002_Normal.png"), N)
            wrap = [k for k, v in names.items() if v in ("head wrap", "cap peak")]
            for i in range(N * N):
                if piece[i] in wrap:
                    normal[i * 3:i * 3 + 3] = b"\x80\x80\xff"
            save_rgb(os.path.join(OUT, "Gi_Feet_Normal.png"), N, normal)
        log("baked Gi_%s_Diffuse.png and Gi_%s_Rough.png (%d px)" % (name, name, N))
    if bake:
        save_rgb(os.path.join(OUT, "Gi_Outfit_Diffuse.png"), 512, paint_outfit(512))

    rebuild_fbx(mesh, kinds, part)
    write_fbx(os.path.join(OUT, "James_Gi.fbx"), header, version, root, footer)
    # read it back as a check
    read_fbx(os.path.join(OUT, "James_Gi.fbx"))
    log("wrote " + os.path.join(OUT, "James_Gi.fbx"))
    with open(os.path.join(OUT, "outfit_report.txt"), "w") as f:
        f.write("\n".join(REPORT) + "\n")


if __name__ == "__main__":
    main()
