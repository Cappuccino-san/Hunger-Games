"""
Procedural weapon / ammo / trap mesh generator (Blender 4.5, headless, deterministic).

Run:
  "C:\\Program Files\\Blender Foundation\\Blender 4.5\\blender.exe" --background --python Scripts/blender/generate_weapons.py
  ... --python Scripts/blender/generate_weapons.py -- --only SM_WPN_Trident [--only SM_AMMO_Arrow] [--skip-roundtrip]

Outputs (relative to repo root):
  Tools/BlenderSources/Weapons/<Name>.blend
  Content/External/BlenderWeapons/<Name>.fbx

Conventions
  * 1 Blender unit = 1 cm, scene unit scale 0.01 (so FBX arrives in UE in correct centimetres).
  * Origin (0,0,0) = right-hand grip (bow: left-hand riser grip; ammo: mid-shaft / centre; snare: loop centre on Z=0).
  * Weapon long axis = +X (tip/blade/pole toward +X, butt toward -X). Blade flat width on Y, thickness on Z.
    Bow / slingshot / sling: long axis is Z (limbs / fork up, cords hang down).

FBX axis choice (documented as requested)
  The FBX exporter's axis_forward/axis_up describe how Blender's own (-Y.. i.e. Y-forward, Z-up) frame is
  re-expressed in the file and are written into the file's axis metadata. axis_forward='Y', axis_up='Z'
  makes the conversion matrix the IDENTITY: file vertices == Blender vertices, so Blender +X is literally +X
  in the file and the file declares Z-up. UE then only applies its fixed right->left handedness (Y flip) and
  keeps +X as +X and units in cm. (forward='X' would physically rotate Blender +Y onto file +X, which is the
  opposite of what we want, so it is NOT used.)  global_scale=1.0, apply_unit_scale=True,
  apply_scale_options='FBX_SCALE_ALL' + scene unit scale 0.01 -> FBX UnitScaleFactor = 1 (cm).
  The round-trip check re-imports each FBX and compares world-space bbox against the source mesh.
"""
import bpy
import bmesh
import math
import os
import sys
import random
from pathlib import Path
from mathutils import Vector

try:
    ROOT = Path(__file__).resolve().parents[2]
except NameError:
    ROOT = Path(os.getcwd())
BLEND_DIR = ROOT / "Tools" / "BlenderSources" / "Weapons"
FBX_DIR = ROOT / "Content" / "External" / "BlenderWeapons"

# --------------------------------------------------------------------------- materials
M_METAL, M_BRONZE, M_WOOD, M_LEATHER, M_CORD, M_POISON = (
    "Mat_WeaponMetal", "Mat_WeaponBronze", "Mat_WeaponWood",
    "Mat_WeaponLeather", "Mat_WeaponCordage", "Mat_WeaponPoison")

MAT_DEFS = {  # name: (base color rgba, metallic, roughness)
    M_METAL: ((0.54, 0.56, 0.60, 1), 0.86, 0.32),
    M_BRONZE: ((0.58, 0.36, 0.13, 1), 1.0, 0.45),
    M_WOOD: ((0.22, 0.12, 0.06, 1), 0.0, 0.72),
    M_LEATHER: ((0.16, 0.085, 0.05, 1), 0.0, 0.62),
    M_CORD: ((0.46, 0.39, 0.27, 1), 0.0, 0.92),
    M_POISON: ((0.12, 0.72, 0.10, 1), 0.0, 0.50),
}


def make_material(name):
    base, metallic, rough = MAT_DEFS[name]
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    bsdf = mat.node_tree.nodes.get("Principled BSDF")
    bsdf.inputs["Base Color"].default_value = base
    bsdf.inputs["Metallic"].default_value = metallic
    bsdf.inputs["Roughness"].default_value = rough
    mat.diffuse_color = base
    mat.metallic = metallic
    mat.roughness = rough
    return mat


# --------------------------------------------------------------------------- geometry kit
def V3(x, y, z):
    return Vector((x, y, z))


def circ_sec(n):
    return [(math.cos(2 * math.pi * i / n), math.sin(2 * math.pi * i / n)) for i in range(n)]


RECT = [(1, 1), (-1, 1), (-1, -1), (1, -1)]


def catmull(pts, k_per=6, closed=False):
    P = [Vector(p) for p in pts]
    n = len(P)
    out = []
    for i in range(n if closed else n - 1):
        p0 = P[(i - 1) % n] if (closed or i > 0) else P[i] * 2 - P[i + 1]
        p1 = P[i]
        p2 = P[(i + 1) % n]
        p3 = P[(i + 2) % n] if (closed or i + 2 < n) else P[i + 1] * 2 - P[i]
        for j in range(k_per):
            t = j / k_per
            out.append(0.5 * ((2 * p1) + (-p0 + p2) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t * t
                              + (-p0 + 3 * p1 - 3 * p2 + p3) * t ** 3))
    if not closed:
        out.append(P[-1])
    return out


def circle_pts(c, R, k, plane="xy"):
    c = Vector(c)
    pts = []
    for i in range(k):
        a = 2 * math.pi * i / k
        u, v = R * math.cos(a), R * math.sin(a)
        pts.append(c + (V3(u, v, 0) if plane == "xy" else V3(0, u, v) if plane == "yz" else V3(u, 0, v)))
    return pts


def edge_ring(x, ys, ye, t):
    """single-edged blade section: flat spine (ys, +-t) and an edge point (ye,0)."""
    return [V3(x, ys, t), V3(x, ye, 0), V3(x, ys, -t)]


def diamond(x, hw, t, yc=0.0):
    """double-edged blade section."""
    return [V3(x, yc + hw, 0), V3(x, yc, t), V3(x, yc - hw, 0), V3(x, yc, -t)]


class B:
    """Accumulates one bmesh with per-face material index."""

    def __init__(self):
        self.bm = bmesh.new()
        self.mats = []

    def mi(self, name):
        if name not in self.mats:
            self.mats.append(name)
        return self.mats.index(name)

    def face(self, vs, m):
        try:
            f = self.bm.faces.new(vs)
            f.material_index = m
            return f
        except ValueError:
            return None

    def loft(self, rings, mat, cap0=True, cap1=True, closed=False):
        m = self.mi(mat)
        bm = self.bm
        R = []
        for r in rings:
            if isinstance(r, Vector):
                R.append([bm.verts.new(r)])
            else:
                R.append([bm.verts.new(p) for p in r])
        n = len(R)
        for i in range(n if closed else n - 1):
            a, b = R[i], R[(i + 1) % n]
            if len(a) == 1 and len(b) == 1:
                continue
            if len(a) == 1:
                for k in range(len(b)):
                    self.face([a[0], b[(k + 1) % len(b)], b[k]], m)
            elif len(b) == 1:
                for k in range(len(a)):
                    self.face([a[k], a[(k + 1) % len(a)], b[0]], m)
            else:
                L = len(a)
                assert L == len(b), "ring size mismatch"
                for k in range(L):
                    self.face([a[k], a[(k + 1) % L], b[(k + 1) % L], b[k]], m)
        if not closed:
            if cap0 and len(R[0]) > 2:
                self.face(R[0], m)
            if cap1 and len(R[-1]) > 2:
                self.face(R[-1], m)

    def tube(self, pts, radii, mat, n=12, section=None, ref=None, closed=False, caps=True):
        """Sweep a section along a polyline. radii: scalar | (rN,rB) tuple | list per point | f(u)."""
        pts = [Vector(p) for p in pts]
        k = len(pts)
        sec = section or circ_sec(n)
        if callable(radii):
            rad = [radii(i / max(k - 1, 1)) for i in range(k)]
        elif isinstance(radii, list):
            rad = radii
        else:
            rad = [radii] * k
        rad = [(r, r) if isinstance(r, (int, float)) else tuple(r) for r in rad]
        assert len(rad) == k
        rings = []
        prevN = None
        for i, p in enumerate(pts):
            if closed:
                T = pts[(i + 1) % k] - pts[(i - 1) % k]
            elif i == 0:
                T = pts[1] - pts[0]
            elif i == k - 1:
                T = pts[-1] - pts[-2]
            else:
                T = pts[i + 1] - pts[i - 1]
            T.normalize()
            if callable(ref):
                r = Vector(ref(p, T))
            elif prevN is not None:
                r = prevN
            else:
                r = Vector(ref) if ref is not None else V3(0, 0, 1)
            N = r - T * r.dot(T)
            if N.length < 1e-4:
                alt = V3(1, 0, 0) if abs(T.x) < 0.9 else V3(0, 1, 0)
                N = alt - T * alt.dot(T)
            N.normalize()
            prevN = N
            Bv = T.cross(N)
            rn, rb = rad[i]
            if rn <= 1e-6 and rb <= 1e-6:
                rings.append(p.copy())
            else:
                rings.append([p + N * (a * rn) + Bv * (b * rb) for a, b in sec])
        self.loft(rings, mat, caps, caps, closed)

    # ---- convenience primitives
    def box(self, lo, hi, mat):
        x0, y0, z0 = lo
        x1, y1, z1 = hi
        def ring(x):
            return [V3(x, y0, z0), V3(x, y1, z0), V3(x, y1, z1), V3(x, y0, z1)]
        self.loft([ring(x0), ring(x1)], mat)

    def cyl(self, p0, p1, r, mat, n=12, ref=None):
        self.tube([p0, p1], r, mat, n=n, ref=ref)

    def cone(self, p0, p1, r0, r1, mat, n=12, ref=None):
        self.tube([p0, p1], [r0, r1], mat, n=n, ref=ref)

    def sphere(self, c, r, mat, n=12, rings=8, scale=(1, 1, 1)):
        c = Vector(c)
        sx, sy, sz = scale
        pts, rad = [], []
        for j in range(rings + 1):
            phi = math.pi * j / rings
            pts.append(c + V3(-r * sx * math.cos(phi), 0, 0))
            s = math.sin(phi)
            rad.append((r * sz * s, r * sy * s))
        self.tube(pts, rad, mat, n=n)

    def wrap(self, p0, p1, r, mat, bands=8, amp=0.1, n=12, ref=None):
        p0, p1 = Vector(p0), Vector(p1)
        m = 2 * bands + 1
        r0, r1 = (r, r) if isinstance(r, (int, float)) else r
        pts = [p0.lerp(p1, i / (m - 1)) for i in range(m)]
        rad = [(r0 + amp * (i % 2), r1 + amp * (i % 2)) for i in range(m)]
        self.tube(pts, rad, mat, n=n, ref=ref)

    def blade(self, rings, mat):
        self.loft(rings, mat)


# --------------------------------------------------------------------------- the 19 builders
REG = {}  # name -> dict(fn, bevel, axis, length, near, sharp)


def weapon(name, axis, length, bevel=0.04, near=4.0, sharp=40.0, tol=0.12, center=False):
    def deco(fn):
        REG[name] = dict(fn=fn, axis=axis, length=length, bevel=bevel, near=near, sharp=sharp,
                         tol=tol, center=center)
        return fn
    return deco


@weapon("SM_WPN_CombatKnife", 0, 33)
def combat_knife():
    b = B()
    b.wrap((-10, 0, 0), (2, 0, 0), (1.2, 1.4), M_CORD, bands=10, amp=0.14)
    b.box((-11.2, -1.7, -1.5), (-10, 1.7, 1.5), M_METAL)  # pommel cap
    b.box((2, -2.8, -0.8), (3.3, 2.8, 0.8), M_METAL)  # guard
    b.blade([edge_ring(3.3, 1.5, -1.6, 0.30), edge_ring(15, 1.5, -1.8, 0.30),
             edge_ring(19, 1.3, -1.3, 0.26), edge_ring(21.5, 0.6, -0.6, 0.18), V3(22.8, -0.4, 0)], M_METAL)
    return b


@weapon("SM_WPN_ThrowingKnife", 0, 25, bevel=0.03)
def throwing_knife():
    b = B()
    b.tube(circle_pts((-10.4, 0, 0), 1.75, 24), (0.28, 0.5), M_METAL, section=RECT, closed=True)  # skeleton ring pommel
    b.wrap((-9, 0, 0), (1, 0, 0), (0.85, 0.95), M_LEATHER, bands=8, amp=0.1)
    b.blade([diamond(1, 0.9, 0.25), diamond(4, 1.7, 0.28), diamond(8, 1.4, 0.25),
             diamond(11.5, 0.6, 0.18), V3(13.5, 0, 0)], M_METAL)
    return b


@weapon("SM_WPN_ArenaSword", 0, 80)
def arena_sword():
    b = B()
    b.wrap((-8, 0, 0), (4, 0, 0), (1.2, 1.5), M_LEATHER, bands=12, amp=0.12)
    b.sphere((-10, 0, 0), 2.1, M_BRONZE)
    b.box((4, -9, -1.1), (5.8, 9, 1.1), M_BRONZE)
    for s in (-1, 1):
        b.sphere((5, s * 9.2, 0), 1.35, M_BRONZE, n=10, rings=6)
    b.cyl((3.6, 0, 0), (6.8, 0, 0), 1.9, M_BRONZE)
    b.blade([diamond(5.8, 3.0, 0.95), diamond(12, 3.2, 0.95), diamond(40, 2.8, 0.85),
             diamond(58, 2.2, 0.70), diamond(65, 1.2, 0.40), V3(68.5, 0, 0)], M_METAL)
    return b


@weapon("SM_WPN_Machete", 0, 65)
def machete():
    b = B()
    b.box((-12, -1.8, -1.5), (1, 1.8, 1.5), M_WOOD)
    b.box((-12.6, -2.3, -1.9), (-10.8, 2.3, 1.9), M_WOOD)
    for x in (-9, -5.5, -2):
        b.cyl((x, 0, -1.75), (x, 0, 1.75), 0.5, M_METAL, n=10)
    b.box((0.4, -2.2, -0.9), (1.4, 2.2, 0.9), M_METAL)
    xs = [1.4, 10, 22, 34, 44, 50]
    W = [3.0, 3.6, 4.6, 5.2, 5.0, 4.0]
    def yc(x):
        return 6.0 * ((x - 1) / 52.0) ** 2
    rings = [edge_ring(x, yc(x) + w * 0.5, yc(x) - w * 0.5, 0.32) for x, w in zip(xs, W)]
    rings.append(V3(53, yc(53) + 0.4, 0))
    b.blade(rings, M_METAL)
    return b


@weapon("SM_WPN_Sickle", 0, 53)
def sickle():
    b = B()
    b.tube([V3(x, 0, 0) for x in (-22, -12, 0, 3)], [(1.2, 1.4), (1.35, 1.55), (1.3, 1.45), (1.25, 1.4)], M_WOOD)
    b.wrap((-16, 0, 0), (-4, 0, 0), (1.45, 1.6), M_LEATHER, bands=6, amp=0.1)
    b.cyl((2.5, 0, 0), (6.2, 0, 0), 1.8, M_METAL)
    R = 26.0
    rings = []
    ths = [i * 0.25 for i in range(9)]  # 0..2.0
    for th in ths:
        p = V3(5 + R * math.sin(th), R * (1 - math.cos(th)), 0)
        nn = V3(-math.sin(th), math.cos(th), 0)
        w = 3.6 * (1 - th / 2.15) + 0.4
        rings.append([p - nn * w * 0.3 + V3(0, 0, 0.32 - 0.03 * th), p + nn * w * 0.7, p - nn * w * 0.3 - V3(0, 0, 0.32 - 0.03 * th)])
    th = 2.12
    rings.append(V3(5 + R * math.sin(th), R * (1 - math.cos(th)), 0))
    b.blade(rings, M_METAL)
    return b


@weapon("SM_WPN_Hatchet", 0, 45)
def hatchet():
    b = B()
    xs = [-20 + i * (41.0 / 13) for i in range(14)]
    pts = [V3(x, 0, 1.0 * math.sin(math.pi * (x + 20) / 41.0)) for x in xs]
    rad = [(1.0 + 0.4 * max(0.0, 1 - (x + 20) / 4.0), 1.4 + 0.5 * max(0.0, 1 - (x + 20) / 4.0)) for x in xs]
    b.tube(pts, rad, M_WOOD)
    b.wrap((-14, 0, 0.45), (-3, 0, 0.95), (1.2, 1.6), M_LEATHER, bands=7, amp=0.1)
    b.box((15, -2.6, -1.7), (22, 2.6, 1.7), M_METAL)
    stations = [(14.5, 4.5), (17, 7.0), (20, 9.0), (23, 10.2), (25, 9.0)]
    b.blade([edge_ring(x, -2.6, ye, 1.0) for x, ye in stations], M_METAL)
    return b


@weapon("SM_WPN_BattleAxe", 0, 105, tol=0.12)
def battle_axe():
    b = B()
    b.tube([V3(-45, 0, 0), V3(0, 0, 0), V3(46, 0, 0)], (1.5, 1.6), M_WOOD)
    b.wrap((-12, 0, 0), (12, 0, 0), (1.5, 1.6), M_LEATHER, bands=14, amp=0.1)
    for x in (-44, -36, 30, 38):
        b.cyl((x, 0, 0), (x + 2.2, 0, 0), 1.95, M_METAL)
    for s in (-1, 1):
        b.box((33, s * 1.5 - 0.35, -0.5), (46, s * 1.5 + 0.35 + (0.15 if s > 0 else 0), 0.5), M_METAL) if False else None
    b.box((33, 1.55, -0.5), (46, 2.0, 0.5), M_METAL)
    b.box((33, -2.0, -0.5), (46, -1.55, 0.5), M_METAL)
    b.box((33, -0.5, 1.55), (46, 0.5, 2.0), M_METAL)
    b.box((33, -0.5, -2.0), (46, 0.5, -1.55), M_METAL)
    b.cone((-45, 0, 0), (-49, 0, 0), 1.6, 0.0, M_METAL)
    b.box((43.5, -2.7, -2.7), (52.5, 2.7, 2.7), M_METAL)
    st = [(2.6, 44, 52, 1.3), (7, 41.5, 54.5, 0.8), (12, 39.5, 56.5, 0.35), (15.5, 38.5, 57.5, 0.08)]
    for s in (-1, 1):
        rings = [[V3(x0, s * y, zt), V3(x1, s * y, zt), V3(x1, s * y, -zt), V3(x0, s * y, -zt)] for y, x0, x1, zt in st]
        b.blade(rings, M_METAL)
    b.cone((52.3, 0, 0), (59.5, 0, 0), 1.7, 0.0, M_METAL)
    b.cyl((42.5, 0, 0), (44, 0, 0), 2.1, M_BRONZE)
    return b


@weapon("SM_WPN_SpikedMace", 0, 75)
def spiked_mace():
    b = B()
    b.cyl((-30, 0, 0), (30, 0, 0), 1.15, M_METAL)
    b.wrap((-22, 0, 0), (-1, 0, 0), 1.45, M_LEATHER, bands=10, amp=0.12)
    b.sphere((-32, 0, 0), 1.9, M_METAL)
    b.cone((28.5, 0, 0), (31.5, 0, 0), 1.6, 2.4, M_BRONZE)
    c = V3(34, 0, 0)
    R = 5.2
    b.sphere(c, R, M_METAL, n=16, rings=10)
    dirs = [V3(1, 0, 0)]
    for k in range(8):
        a = 2 * math.pi * k / 8
        dirs.append(V3(0, math.cos(a), math.sin(a)))
    for k in range(6):
        a = 2 * math.pi * k / 6 + 0.26
        dirs.append(V3(math.cos(0.96), math.sin(0.96) * math.cos(a), math.sin(0.96) * math.sin(a)))
    for k in range(6):
        a = 2 * math.pi * k / 6 + 0.52
        dirs.append(V3(-math.cos(0.96), math.sin(0.96) * math.cos(a), math.sin(0.96) * math.sin(a)))
    dirs.append(V3(-1, 0, 0))
    for d in dirs:
        if d.x < -0.99:
            continue  # shaft side
        b.cone(c + d * (R - 0.7), c + d * (R + 4.2), 1.15, 0.0, M_METAL, n=8)
    return b


@weapon("SM_WPN_HuntingSpear", 0, 195)
def hunting_spear():
    b = B()
    b.cyl((-100, 0, 0), (58, 0, 0), 1.5, M_WOOD)
    b.wrap((-8, 0, 0), (14, 0, 0), 1.55, M_LEATHER, bands=14, amp=0.12)
    b.cone((-100, 0, 0), (-104, 0, 0), 1.6, 0.5, M_METAL)
    b.cone((54, 0, 0), (66, 0, 0), 1.6, 2.1, M_METAL)
    b.blade([diamond(64, 1.6, 0.45), diamond(70, 4.2, 0.55), diamond(78, 3.6, 0.5),
             diamond(86, 1.8, 0.3), V3(92, 0, 0)], M_METAL)
    return b


@weapon("SM_WPN_ImprovisedSpear", 0, 172)
def improvised_spear():
    b = B()
    k = 22
    pts, rad = [], []
    for i in range(k):
        x = -85 + 163.0 * i / (k - 1)
        pts.append(V3(x, 0.7 * math.sin(i * 0.9), 0.5 * math.cos(i * 0.7)))
        taper = 1.0 if i < k - 4 else max(0.0, (k - 1 - i) / 4.0)
        rad.append(max(1.55 + 0.15 * math.sin(i * 1.7), 0.01) * (0.35 + 0.65 * taper) if i < k - 1 else 0.0)
    b.tube(pts, rad, M_WOOD, n=10)
    b.wrap((-5, 0, 0.4), (10, 0, 0.3), 1.75, M_CORD, bands=9, amp=0.14, n=10)
    b.wrap((62, 0.2, 0.3), (73, 0, 0.3), 1.8, M_CORD, bands=7, amp=0.16, n=10)
    b.blade([diamond(66, 1.0, 0.4), diamond(72, 2.4, 0.5), diamond(80, 2.0, 0.45),
             diamond(86, 0.8, 0.25), V3(90, 0.1, 0)], M_METAL)  # flaked stone point (dark steel slot)
    return b


@weapon("SM_WPN_Trident", 0, 187)
def trident():
    b = B()
    b.cyl((-85, 0, 0), (70, 0, 0), 1.4, M_WOOD)
    b.cone((-85, 0, 0), (-88.5, 0, 0), 1.55, 0.5, M_METAL)
    b.wrap((-12, 0, 0), (18, 0, 0), 1.45, M_CORD, bands=16, amp=0.15)
    b.cone((67, 0, 0), (75, 0, 0), 2.0, 2.5, M_BRONZE)
    b.box((74, -2.3, -1.2), (78, 2.3, 1.2), M_BRONZE)
    prof = [1.2, 1.0, 0.85, 0.5, 0.0]
    b.tube([V3(x, 0, 0) for x in (77, 84, 91, 96, 100)], prof, M_METAL)
    for s in (-1, 1):
        pts = catmull([V3(77, s * 1.2, 0), V3(82, s * 5, 0), V3(90, s * 7.4, 0), V3(95, s * 7.6, 0), V3(99, s * 7.6, 0)], 2)
        n = len(pts)
        b.tube(pts, lambda u: max(1.1 - 1.1 * u ** 2.0, 0.0), M_METAL, n=10)
        b.cone(V3(94.2, s * 7.6, 0), V3(90, s * 10.0, 0), 0.5, 0.0, M_METAL, n=8)
        b.cone(V3(94.0, s * 0.35, 0), V3(89.8, s * 3.1, 0), 0.5, 0.0, M_METAL, n=8)
    return b


def limb_path(sign):
    zs = [6, 16, 28, 40, 50, 57, 62.5]
    xs = [0.0, -1.6, -3.6, -5.0, -4.4, -2.2, 1.0]
    return [V3(x, 0, sign * z) for x, z in zip(xs, zs)]


@weapon("SM_WPN_RecurveBow", 2, 126, bevel=0.04, near=3.0)
def recurve_bow():
    b = B()
    # riser (dark wood), limbs (dark composite, slot=Wood), grip wrap (leather)
    rz = [-15, -9, -3, 3, 9, 15]
    b.tube([V3(0, 0, z) for z in rz], [(1.0, 1.6), (1.5, 1.9), (1.8, 1.9), (1.8, 1.9), (1.5, 1.9), (1.0, 1.6)], M_WOOD, ref=(1, 0, 0))
    b.wrap((0, 0, -6), (0, 0, 6), (2.0, 1.6), M_LEATHER, bands=8, amp=0.12, ref=(1, 0, 0))
    b.box((1.0, -0.2, 6.4), (3.6, 1.4, 7.8), M_BRONZE)  # arrow shelf
    rad = [(1.0, 1.8), (0.8, 1.6), (0.65, 1.4), (0.55, 1.1), (0.5, 0.95), (0.45, 0.85), (0.4, 0.7)]
    for sgn in (1, -1):
        pts = catmull(limb_path(sgn), 4)
        k = len(pts)
        # interpolate per-point radii
        def rr(u, rad=rad):
            f = u * (len(rad) - 1)
            i = min(int(f), len(rad) - 2)
            t = f - i
            return (rad[i][0] * (1 - t) + rad[i + 1][0] * t, rad[i][1] * (1 - t) + rad[i + 1][1] * t)
        b.tube(pts, rr, M_WOOD, n=10, ref=(1, 0, 0))
        tip = limb_path(sgn)[-1]
        b.cone(tip + V3(-0.2, 0, -sgn * 1.2), tip + V3(0.7, 0, sgn * 1.4), 0.6, 0.38, M_METAL, n=10, ref=(1, 0, 0))  # nock tip
        b.sphere(tip + V3(0.75, 0, sgn * 1.55), 0.4, M_METAL, n=8, rings=4)
    return b


@weapon("SM_AMMO_Arrow", 0, 70, bevel=0.015, near=8.0)
def arrow():
    """Leather quiver packed with 6 staggered fletched broadhead arrows (oriented horizontally along X for ground pickup)."""
    b = B()
    # Leather quiver body lying horizontally along X (bottom at X=-24, mouth at X=+22)
    q_bot = V3(-24.0, 0, 0)
    q_top = V3(22.0, 0, 0)
    b.cone(q_bot, q_top, 4.4, 5.6, M_LEATHER, n=14)
    # Reinforced bottom cap & mouth collar band
    b.cyl(V3(-25.2, 0, 0), V3(-22.5, 0, 0), 4.65, M_BRONZE, n=14)
    b.cyl(V3(19.5, 0, 0), V3(22.4, 0, 0), 5.95, M_LEATHER, n=14)
    # Mid-quiver leather binding straps with metal buckles on top (+Z)
    for x_band, r_band in ((-10.0, 4.95), (6.0, 5.45)):
        b.cyl(V3(x_band - 1.1, 0, 0), V3(x_band + 1.1, 0, 0), r_band, M_CORD, n=14)
        b.box((x_band - 1.3, -1.2, r_band - 0.3), (x_band + 1.3, 1.2, r_band + 0.55), M_METAL)
    # Shoulder sling strap looped along the side (+Y) of the resting quiver
    strap_pts = [
        V3(19.0, 5.6, 0.0),
        V3(12.0, 8.5, 1.2),
        V3(0.0, 10.0, 1.8),
        V3(-12.0, 8.2, 1.2),
        V3(-19.0, 4.8, 0.0),
    ]
    b.tube(strap_pts, (0.55, 1.4), M_LEATHER, n=8)
    # 6 staggered broadhead arrows protruding horizontally (+X) out of the quiver mouth (fletching out)
    arrow_offsets = [
        (0.0, 0.0, 0.0, 0.0, 0.0),
        (1.8, 2.1, 1.2, 0.06, 0.04),
        (-1.2, -2.0, 1.4, -0.05, 0.05),
        (-0.6, 1.8, -1.8, 0.05, -0.06),
        (2.2, -1.9, -1.5, -0.06, -0.04),
        (0.8, 0.1, 2.4, 0.01, 0.07),
    ]
    for ox, oy, oz, ty, tz in arrow_offsets:
        base = V3(16.0 + ox, oy, oz)
        tip = V3(41.0 + ox, oy + ty * 24.0, oz + tz * 24.0)
        b.cyl(base, tip, 0.38, M_WOOD, n=8)
        # Nock cap at end
        axis = (tip - base).normalized()
        nock_top = tip + axis * 1.4
        b.cyl(tip, nock_top, 0.48, M_METAL, n=8)
        # 3 fletching vanes near the nock end of each shaft
        up_ref = V3(0, 0, 1) if abs(axis.z) < 0.9 else V3(0, 1, 0)
        u_vec = axis.cross(up_ref).normalized()
        v_vec = axis.cross(u_vec).normalized()
        for k in range(3):
            ang = 2.0 * math.pi * k / 3.0
            d = u_vec * math.cos(ang) + v_vec * math.sin(ang)
            p = (-u_vec * math.sin(ang) + v_vec * math.cos(ang)) * 0.10
            def vane_ring(dist_from_top, h):
                c = tip - axis * dist_from_top
                return [c + d * 0.28 + p, c + d * h + p, c + d * h - p, c + d * 0.28 - p]
            b.loft([vane_ring(1.0, 1.25), vane_ring(5.0, 1.35), vane_ring(10.5, 0.80), vane_ring(11.5, 0.52)], M_CORD)
    # One spare broadhead arrow tucked horizontally along the side so the steel broadhead is clearly visible
    b.cyl(V3(-16.0, -6.2, -1.5), V3(28.0, -6.2, -1.5), 0.38, M_WOOD, n=8)
    b.cone(V3(28.0, -6.2, -1.5), V3(34.5, -6.2, -1.5), 1.35, 0.12, M_METAL, n=4)
    return b


@weapon("SM_PROJ_Arrow", 0, 78, bevel=0.0, near=4, sharp=35, tol=0.08)
def proj_arrow():
    """Single broadhead arrow for bow projectiles (ground pickups use SM_AMMO_Arrow quiver)."""
    b = B()
    # Hardwood shaft along +X (-37 cm nock to +31 cm ferrule) with mid-ring at X=0
    b.tube([V3(-37.0, 0, 0), V3(0.0, 0, 0), V3(31.0, 0, 0)], 0.38, M_WOOD, n=10)
    # Nock cap at tail
    b.cyl(V3(-39.0, 0, 0), V3(-37.0, 0, 0), 0.46, M_METAL, n=10)
    # 3 fletching vanes near the nock
    for k in range(3):
        ang = 2.0 * math.pi * k / 3.0
        d = V3(0.0, math.cos(ang), math.sin(ang))
        p = V3(0.0, -math.sin(ang), math.cos(ang)) * 0.10
        def vane_ring(x, h):
            c = V3(x, 0, 0)
            return [c + d * 0.28 + p, c + d * h + p, c + d * h - p, c + d * 0.28 - p]
        b.loft([vane_ring(-35.5, 1.35), vane_ring(-31.0, 1.45), vane_ring(-25.0, 0.85), vane_ring(-23.5, 0.48)], M_CORD)
    # Bronze ferrule + 4-sided steel broadhead tip pointing +X
    b.cyl(V3(29.5, 0, 0), V3(31.4, 0, 0), 0.54, M_BRONZE, n=10)
    b.cone(V3(31.2, 0, 0), V3(39.0, 0, 0), 1.45, 0.10, M_METAL, n=4)
    return b


def diamond_z(x, hw, t):
    """diamond section rotated 90 degrees (wide on Z)"""
    return [V3(x, 0, hw), V3(x, t, 0), V3(x, 0, -hw), V3(x, -t, 0)]


@weapon("SM_WPN_Blowgun", 0, 121, bevel=0.03, near=3)
def blowgun():
    b = B()
    nodes = (-42, -15, 12, 39)
    xs = [-60 + 120.0 * i / 30 for i in range(31)]
    pts = [V3(x, 0, 0) for x in xs]
    rad = [1.15 + 0.1 * max(0.0, 1 - min(abs(x - nx) for nx in nodes) / 1.5) for x in xs]
    b.tube(pts, rad, M_WOOD)
    b.cone((-61.5, 0, 0), (-57.5, 0, 0), 1.0, 1.5, M_METAL)
    b.cyl((57, 0, 0), (60, 0, 0), 1.5, M_METAL)
    for nx in nodes:
        b.cyl((nx - 0.6, 0, 0), (nx + 0.6, 0, 0), 1.42, M_METAL)
    b.box((50, -0.25, 1.1), (52, 0.25, 2.0), M_METAL)
    return b


@weapon("SM_AMMO_PoisonDart", 0, 12.2, bevel=0.008, near=2.0)
def poison_dart():
    b = B()
    b.cyl((-4, 0, 0), (3.6, 0, 0), 0.28, M_WOOD, n=10)
    b.cone((3.6, 0, 0), (6.2, 0, 0), 0.2, 0.0, M_METAL, n=10)
    for x0, x1 in ((-1.4, -0.9), (0.6, 1.1)):
        b.cyl((x0, 0, 0), (x1, 0, 0), 0.33, M_POISON, n=10)
    b.tube([V3(x, 0, 0) for x in (-6, -5.2, -4.4, -3.6, -2.8)], [0.9, 0.78, 0.6, 0.42, 0.29], M_POISON, n=10)
    return b


@weapon("SM_WPN_Slingshot", 2, 23, bevel=0.03, near=3, sharp=40)
def slingshot():
    b = B()
    b.tube([V3(0, 0, z) for z in (-9, -4, 0, 2)], [1.0, 1.3, 1.3, 1.15], M_WOOD)
    b.wrap((0, 0, -8), (0, 0, -1), 1.5, M_LEATHER, bands=6, amp=0.1)
    b.sphere((0, 0, 2), 1.3, M_WOOD)
    for s in (-1, 1):
        pts = catmull([V3(0, 0, 1.5), V3(0, s * 1.8, 4), V3(0, s * 3.6, 7.5), V3(0, s * 4.8, 11), V3(0, s * 5.1, 13.5)], 3)
        b.tube(pts, lambda u: 1.1 - 0.3 * u, M_WOOD, n=10)
        b.sphere((0, s * 5.1, 13.4), 0.7, M_CORD, n=8, rings=5)
        b.tube(catmull([V3(0, s * 5.1, 13.2), V3(-1.1, s * 3.2, 11.4), V3(-2.2, s * 1.5, 9.9)], 4), 0.3, M_CORD, n=8)
    b.sphere((-2.4, 0, 9.6), 1.0, M_LEATHER, n=10, rings=6, scale=(0.4, 1.7, 1.4))
    return b


@weapon("SM_WPN_ImprovisedSling", 0, 40, bevel=0.02, near=4, sharp=45)
def improvised_sling():
    b = B()
    # Flat horizontal orientation in XY plane (long axis X) so ground pickups rest naturally.
    b.tube(circle_pts((2.3, 0, 0), 2.2, 20, "xy"), 0.4, M_CORD, n=8, closed=True, ref=lambda p, T: V3(0, 0, 1))
    b.sphere((0, 0, 0), 0.9, M_CORD, n=8, rings=5)
    for s in (-1, 1):
        pts = catmull([V3(-0.5, s * 0.5, 0), V3(-6, s * 1.5, 0), V3(-14, s * 2.2, 0), V3(-22, s * 2.6, 0),
                       V3(-28.3, s * 2.7, 0)], 6)
        k = len(pts)
        b.tube(pts, [0.34 + 0.07 * (i % 2) for i in range(k)], M_CORD, n=8)
    b.sphere((-31.2, 0, 0), 1.0, M_LEATHER, n=12, rings=8, scale=(4.2, 3.0, 0.45))
    return b


@weapon("SM_AMMO_SlingStone", 0, 5.2, bevel=0.0, near=3.0, sharp=30, tol=0.2, center=True)
def sling_stone():
    b = B()
    rng = random.Random(1337)
    geo = bmesh.ops.create_icosphere(b.bm, subdivisions=2, radius=2.5)
    m = b.mi(M_METAL)
    for v in geo["verts"]:
        v.co = Vector((v.co.x * 1.0, v.co.y * 0.82, v.co.z * 0.68)) * (1 + rng.uniform(-0.07, 0.07))
    for f in b.bm.faces:
        f.material_index = m
    return b


@weapon("SM_TRAP_Snare", 0, 45.6, bevel=0.0, near=25.0, sharp=60, tol=0.12)
def snare():
    b = B()
    R = 22.0
    N = 192
    pts = []
    for i in range(N):
        ph = 2 * math.pi * i / N
        rho = R + 0.8 * math.cos(24 * ph)
        pts.append(V3(rho * math.cos(ph), rho * math.sin(ph), 0.8 * math.sin(24 * ph)))
    b.tube(pts, 0.22, M_METAL, n=8, closed=True, ref=lambda p, T: V3(p.x, p.y, 0))
    b.cyl((R, -1.6, 0), (R, 1.6, 0), 0.85, M_METAL, n=10)  # crimp ferrule
    for s in (-1, 1):
        y = s * 28.0
        b.cyl((0, y, 12), (0, y, -2), 0.8, M_METAL, n=10)
        b.cone((0, y, -2), (0, y, -11), 0.8, 0.0, M_METAL, n=10)
        b.box((-1.4, y - 1.6, 12), (1.4, y + 1.6, 14), M_METAL)
        b.tube(catmull([V3(0, s * (R + 0.8), 0.4), V3(0, s * (R + 3.0), 3), V3(0, y, 10), V3(0, y, 12.5)], 5),
               0.3, M_CORD, n=8)
    return b


# --------------------------------------------------------------------------- build / finalize
def build_object(name, spec):
    b = spec["fn"]()
    bm = b.bm
    bmesh.ops.remove_doubles(bm, verts=bm.verts[:], dist=1e-5)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
    if spec["center"]:
        mn = Vector((min(v.co.x for v in bm.verts), min(v.co.y for v in bm.verts), min(v.co.z for v in bm.verts)))
        mx = Vector((max(v.co.x for v in bm.verts), max(v.co.y for v in bm.verts), max(v.co.z for v in bm.verts)))
        bmesh.ops.translate(bm, verts=bm.verts[:], vec=-(mn + mx) / 2)
    mesh = bpy.data.meshes.new(name)
    bm.to_mesh(mesh)
    bm.free()
    for mn_ in b.mats:
        mesh.materials.append(make_material(mn_))
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)

    # bevel (applied)
    if spec["bevel"] > 0:
        mod = obj.modifiers.new("Bevel", "BEVEL")
        mod.width = spec["bevel"]
        mod.segments = 2
        mod.limit_method = "ANGLE"
        mod.angle_limit = math.radians(35)
        mod.use_clamp_overlap = True
        with bpy.context.temp_override(object=obj, active_object=obj, selected_objects=[obj]):
            bpy.ops.object.modifier_apply(modifier="Bevel")

    # normals + smoothing by angle (sharp edge flags)
    bm = bmesh.new()
    bm.from_mesh(mesh)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
    thr = math.radians(spec["sharp"])
    for f in bm.faces:
        f.smooth = True
    for e in bm.edges:
        e.smooth = not (len(e.link_faces) == 2 and e.calc_face_angle(0.0) > thr)
    bm.to_mesh(mesh)
    bm.free()

    # UV unwrap
    if not mesh.uv_layers:
        mesh.uv_layers.new(name="UVMap")
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.uv.smart_project(angle_limit=math.radians(66), island_margin=0.004, scale_to_bounds=True)
    bpy.ops.object.mode_set(mode="OBJECT")
    mesh.update()
    return obj


def mesh_stats(obj):
    me = obj.data
    bm = bmesh.new()
    bm.from_mesh(me)
    cos = [v.co.copy() for v in bm.verts]
    mn = Vector((min(c.x for c in cos), min(c.y for c in cos), min(c.z for c in cos)))
    mx = Vector((max(c.x for c in cos), max(c.y for c in cos), max(c.z for c in cos)))
    tris = sum(len(f.verts) - 2 for f in bm.faces)
    vol = 0.0
    degen = 0
    for f in bm.faces:
        if f.calc_area() < 1e-6:
            degen += 1
        vs = [v.co for v in f.verts]
        for i in range(1, len(vs) - 1):
            vol += vs[0].dot(vs[i].cross(vs[i + 1])) / 6.0
    nearest = min(c.length for c in cos)
    finite = all(math.isfinite(c.x + c.y + c.z) for c in cos)
    bm.free()
    return dict(tris=tris, mn=mn, mx=mx, dims=mx - mn, vol=vol, degen=degen, nearest=nearest, finite=finite,
                verts=len(cos))


def verify(name, spec, obj, st):
    errs = []
    me = obj.data
    if obj.type != "MESH":
        errs.append("not mesh")
    if (obj.location.length > 1e-9 or any(abs(a) > 1e-9 for a in obj.rotation_euler)
            or any(abs(s - 1) > 1e-9 for s in obj.scale)):
        errs.append("transform not identity/applied")
    if sum(1 for o in bpy.context.scene.objects) != 1:
        errs.append("scene has != 1 object")
    if st["tris"] > 15000:
        errs.append("tris %d > 15000" % st["tris"])
    if st["degen"]:
        errs.append("%d degenerate faces" % st["degen"])
    if not st["finite"]:
        errs.append("non-finite verts")
    if st["vol"] <= 0:
        errs.append("signed volume <= 0 (inward normals) %.3f" % st["vol"])
    ax = spec["axis"]
    L = st["dims"][ax]
    if abs(L - spec["length"]) > spec["tol"] * spec["length"]:
        errs.append("long-axis dim %.2f != expected %.1f (+-%d%%)" % (L, spec["length"], spec["tol"] * 100))
    for a in range(3):
        if not (st["mn"][a] - 1.0 <= 0 <= st["mx"][a] + 1.0):
            errs.append("origin outside bbox on axis %d" % a)
    if st["nearest"] > spec["near"]:
        errs.append("origin %.2f cm from geometry (> %.1f)" % (st["nearest"], spec["near"]))
    names = [m.name for m in me.materials]
    used = {p.material_index for p in me.polygons}
    if used != set(range(len(names))):
        errs.append("unused/missing material slots %s used=%s" % (names, used))
    if not all(n in MAT_DEFS for n in names):
        errs.append("bad material names")
    if not me.uv_layers:
        errs.append("no UV layer")
    else:
        uv = [0.0] * (len(me.loops) * 2)
        me.uv_layers.active.data.foreach_get("uv", uv)
        if not all(math.isfinite(u) for u in uv) or min(uv) < -1e-3 or max(uv) > 1 + 1e-3 or max(uv) - min(uv) < 0.1:
            errs.append("bad UVs range [%.3f,%.3f]" % (min(uv), max(uv)))
    return errs


def reset_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    sc = bpy.context.scene
    sc.unit_settings.system = "METRIC"
    sc.unit_settings.scale_length = 0.01
    sc.unit_settings.length_unit = "CENTIMETERS"


def export_fbx(path):
    bpy.ops.export_scene.fbx(
        filepath=str(path), use_selection=True, object_types={"MESH"},
        apply_scale_options="FBX_SCALE_ALL", global_scale=1.0, apply_unit_scale=True,
        axis_forward="Y", axis_up="Z", use_space_transform=True, bake_space_transform=False,
        use_mesh_modifiers=True, mesh_smooth_type="EDGE", add_leaf_bones=False, bake_anim=False,
        use_custom_props=False, path_mode="AUTO", embed_textures=False, use_tspace=False)


def roundtrip(path, src):
    reset_scene()
    bpy.ops.import_scene.fbx(filepath=str(path), axis_forward="Y", axis_up="Z")
    objs = [o for o in bpy.context.scene.objects if o.type == "MESH"]
    errs = []
    if len(objs) != 1 or len(bpy.context.scene.objects) != 1:
        errs.append("roundtrip: expected exactly 1 mesh object, got %s" % [o.name for o in bpy.context.scene.objects])
        return errs, None
    o = objs[0]
    mw = o.matrix_world
    cos = [mw @ v.co for v in o.data.vertices]
    mn = Vector((min(c.x for c in cos), min(c.y for c in cos), min(c.z for c in cos)))
    mx = Vector((max(c.x for c in cos), max(c.y for c in cos), max(c.z for c in cos)))
    # importer may keep unit scale in object scale; world bbox is what UE sees (cm == BU here)
    d = (mx - mn)
    for a in range(3):
        if abs(d[a] - src["dims"][a]) > 0.05 + 0.002 * src["dims"][a] or abs(mn[a] - src["mn"][a]) > 0.1:
            errs.append("roundtrip bbox mismatch axis %d: %.3f/%.3f vs %.3f/%.3f" % (a, mn[a], d[a], src["mn"][a], src["dims"][a]))
    mats = sorted(m.name.split(".")[0] for m in o.data.materials)
    if mats != sorted(src["mats"]):
        errs.append("roundtrip materials %s != %s" % (mats, src["mats"]))
    return errs, (mn, mx)


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    only, skip_rt = [], False
    i = 0
    while i < len(argv):
        if argv[i] == "--only" and i + 1 < len(argv):
            only.append(argv[i + 1])
            i += 1
        elif argv[i] == "--skip-roundtrip":
            skip_rt = True
        i += 1
    names = [n for n in REG if (not only or n in only)]
    unknown = [n for n in only if n not in REG]
    if unknown:
        print("Unknown --only names:", unknown)
        sys.exit(1)
    BLEND_DIR.mkdir(parents=True, exist_ok=True)
    FBX_DIR.mkdir(parents=True, exist_ok=True)
    failures = []
    rows = []
    for name in names:
        spec = REG[name]
        reset_scene()
        obj = build_object(name, spec)
        st = mesh_stats(obj)
        st["mats"] = [m.name for m in obj.data.materials]
        errs = verify(name, spec, obj, st)
        bpy.ops.wm.save_as_mainfile(filepath=str(BLEND_DIR / (name + ".blend")), compress=False)
        bpy.ops.object.select_all(action="DESELECT")
        obj.select_set(True)
        bpy.context.view_layer.objects.active = obj
        export_fbx(FBX_DIR / (name + ".fbx"))
        if not skip_rt:
            rerrs, _ = roundtrip(FBX_DIR / (name + ".fbx"), st)
            errs += rerrs
        d, mn, mx = st["dims"], st["mn"], st["mx"]
        print("[%s] tris=%d dims_cm=(%.1f, %.1f, %.1f) bbox_min=(%.1f, %.1f, %.1f) bbox_max=(%.1f, %.1f, %.1f) "
              "origin_dist=%.2f mats=%s %s" % (name, st["tris"], d.x, d.y, d.z, mn.x, mn.y, mn.z, mx.x, mx.y, mx.z,
                                               st["nearest"], st["mats"], "OK" if not errs else "FAIL"))
        for e in errs:
            print("   !!", e)
            failures.append((name, e))
        rows.append(name)
    for name in names:
        for p in (BLEND_DIR / (name + ".blend"), FBX_DIR / (name + ".fbx")):
            if not p.exists() or p.stat().st_size == 0:
                failures.append((name, "missing output " + str(p)))
    print("Generated %d meshes, %d failures" % (len(rows), len(failures)))
    if failures:
        sys.exit(1)


main()
