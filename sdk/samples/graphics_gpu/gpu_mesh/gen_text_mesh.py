# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 XODK contributors

"""Generate an extruded 3D text mesh (verts.h) for the XODK gpu_mesh sample: block letters drawn here from straight lines and
ellipse arcs (no font), extruded, with smooth side normals and texel-space texture coordinates.

usage: python3 gen_text_mesh.py [TEXT] [OUT]   (TEXT from the letters D, K, O and X; default "XODK", OUT "verts.h")
Needs numpy and mapbox_earcut (pip install numpy mapbox_earcut).
"""
import math, sys
import numpy as np
import mapbox_earcut as earcut

TEXT = sys.argv[1] if len(sys.argv) > 1 else "XODK"
OUT = sys.argv[2] if len(sys.argv) > 2 else "verts.h"
HALF_W, HALF_D = 96.75, 12.5      # the model's half width and half depth
ARC_STEPS = 24                    # points on a half ellipse
SMOOTH_ANGLE = math.radians(35)
TEX_SCALE, TEX_OFF = 1.32, 128.0  # texel-space texcoords
STROKE = 22                       # the letters' stroke, in units of a 100-unit letter height
GAP = 12                          # space between letters

def arc(cx, cy, rx, ry, start, end, steps=ARC_STEPS):
    """Points on an ellipse from angle start to end (degrees, counter-clockwise when end > start)."""
    return [(cx + rx * math.cos(math.radians(start + (end - start) * k / steps)),
             cy + ry * math.sin(math.radians(start + (end - start) * k / steps))) for k in range(steps + 1)]

def letter(ch):
    """A letter's outlines in a 100-unit-high box with its left edge at 0: (outers, holes, width)."""
    t = STROKE
    if ch == "X":
        w = 82
        outer = [(0, 0), (t, 0), (w / 2, 32), (w - t, 0), (w, 0), (w / 2 + 11, 50), (w, 100), (w - t, 100), (w / 2, 68),
                 (t, 100), (0, 100), (w / 2 - 11, 50)]
        return [outer], [], w
    if ch == "O":
        w = 86
        outer = arc(w / 2, 50, w / 2, 50, 0, 360, 2 * ARC_STEPS)[:-1]
        hole = arc(w / 2, 50, w / 2 - t, 50 - t, 0, 360, 2 * ARC_STEPS)[:-1]
        return [outer], [hole], w
    if ch == "D":
        w = 84
        straight = 34
        outer = [(0, 0)] + arc(straight, 50, w - straight, 50, -90, 90)[:] + [(0, 100)]
        hole = [(t, t)] + arc(straight, 50, w - straight - t, 50 - t, -90, 90) + [(t, 100 - t)]
        return [outer], [hole], w
    if ch == "K":
        w = 84
        outer = [(0, 0), (t, 0), (t, 36), (31, 46), (57, 0), (w, 0), (47, 61), (w - 2, 100), (55, 100), (t, 64), (t, 100),
                 (0, 100)]
        return [outer], [], w
    raise SystemExit(f"gen_text_mesh: no outline for {ch!r} (letters D, K, O and X)")

def area(c):
    return 0.5 * sum(c[i][0]*c[(i+1) % len(c)][1] - c[(i+1) % len(c)][0]*c[i][1] for i in range(len(c)))

def inside(pt, c):
    x, y = pt; r = False
    for i in range(len(c)):
        (x1, y1), (x2, y2) = c[i], c[i-1]
        if (y1 > y) != (y2 > y) and x < (x2-x1)*(y-y1)/(y2-y1) + x1:
            r = not r
    return r

# Lay out the letters
outers, holes = [], []
x = 0
for ch in TEXT:
    letter_outers, letter_holes, width = letter(ch)
    outers += [[(p[0] + x, p[1]) for p in c] for c in letter_outers]
    holes += [[(p[0] + x, p[1]) for p in c] for c in letter_holes]
    x += width + GAP

# Normalise: centre, scale width to 2*HALF_W
allp = [p for c in outers for p in c]
minx, maxx = min(p[0] for p in allp), max(p[0] for p in allp)
miny, maxy = min(p[1] for p in allp), max(p[1] for p in allp)
s = 2 * HALF_W / (maxx - minx)
cx, cy = (minx + maxx) / 2, (miny + maxy) / 2
outers = [[((p[0]-cx)*s, (p[1]-cy)*s) for p in c] for c in outers]
holes = [[((p[0]-cx)*s, (p[1]-cy)*s) for p in c] for c in holes]
# Outers counter-clockwise, holes clockwise (y up)
outers = [c[::-1] if area(c) < 0 else c for c in outers]
holes = [c[::-1] if area(c) > 0 else c for c in holes]

verts, tris = [], []

def tex(a, b):
    return (round(a*TEX_SCALE + TEX_OFF), round(b*TEX_SCALE + TEX_OFF))

def add_v(p, n, t):
    verts.append((p, n, t)); return len(verts) - 1

def add_tri(a, b, c, n):
    # original mesh: (b-a)x(c-a) points opposite to the normal
    pa, pb, pc = (np.array(verts[i][0]) for i in (a, b, c))
    if np.dot(np.cross(pb-pa, pc-pa), n) > 0:
        b, c = c, b
    tris.append((a, b, c))

# Caps
for o in outers:
    hs = [h for h in holes if inside(h[0], o)]
    rings = [o] + hs
    flat = np.array([p for r in rings for p in r], dtype=np.float64)
    ends = np.cumsum([len(r) for r in rings]).astype(np.uint32)
    tri = earcut.triangulate_float64(flat, ends).reshape(-1, 3)
    for z, nz in ((-HALF_D, -1.0), (HALF_D, 1.0)):
        base = len(verts)
        for p in flat:
            add_v((p[0], p[1], z), (0.0, 0.0, nz), tex(p[0], p[1]))
        for a, b, c in tri:
            add_tri(base+a, base+b, base+c, np.array((0, 0, nz)))

# Sides
for c in outers + holes:
    n = len(c)
    # outward edge normals; outers CCW -> outward is (dy,-dx); holes CW -> same formula points into the hole (outward from solid)
    en = []
    for i in range(n):
        (x1, y1), (x2, y2) = c[i], c[(i+1) % n]
        dx, dy = x2-x1, y2-y1; L = math.hypot(dx, dy)
        en.append(np.array((dy/L, -dx/L, 0.0)))
    for i in range(n):
        j = (i+1) % n
        def vnorm(k, e):
            other = en[k-1] if e == i else en[(k) % n]
            # vertex k shared between edge e and neighbour
            if math.acos(max(-1, min(1, float(np.dot(en[e], other))))) < SMOOTH_ANGLE:
                v = en[e] + other; return v / np.linalg.norm(v)
            return en[e]
        ni = vnorm(i, i)            # start vertex: neighbour edge i-1
        nj = en[i] + en[j % n]
        nj = nj/np.linalg.norm(nj) if math.acos(max(-1, min(1, float(np.dot(en[i], en[j % n]))))) < SMOOTH_ANGLE else en[i]
        quad = []
        for p, nn in ((c[i], ni), (c[j], nj)):
            for z in (-HALF_D, HALF_D):
                if abs(en[i][0]) > abs(en[i][1]):
                    t = tex(z, p[1])
                else:
                    t = tex(p[0], z)
                quad.append(add_v((p[0], p[1], z), tuple(nn), t))
        a0, a1, b0, b1 = quad
        add_tri(a0, b0, b1, en[i]); add_tri(a0, b1, a1, en[i])

assert len(verts) < 65536
if len(tris) % 2:  # pairs of uint16 per dword -> need even number of triangles
    tris.append(tris[-1])
idx = [i for t in tris for i in t]

def f(v):
    r = f"{v:.3f}".rstrip("0").rstrip(".")
    return r if r not in ("-0", "") else "0"

with open(OUT, "w") as fh:
    fh.write("struct Vertex vertices[] = {\n")
    for p, nn, t in verts:
        fh.write(f"\t{{ {{{f(p[0])}, {f(p[1])}, {f(p[2])}}}, {{{f(nn[0])}, {f(nn[1])}, {f(nn[2])}}}, {{{t[0]}, {t[1]}}},}},\n")
    fh.write("};\n\nuint32_t indices[] = {\n")
    for k in range(0, len(idx), 2):
        fh.write(f"\t0x{(idx[k+1] << 16) | idx[k]:08x},\n")
    fh.write("};\n")
print(f"{TEXT}: {len(verts)} vertices, {len(tris)} triangles, y range {min(v[0][1] for v in verts):.1f}..{max(v[0][1] for v in verts):.1f}")
