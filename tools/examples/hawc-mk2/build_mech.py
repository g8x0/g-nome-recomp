import bpy, bmesh, math, os
# Run in Blender 5.x (Scripting tab) with work\2583.glb imported. WORK = the folder with the textures.
WORK = r"C:\path\to\work"
from mathutils import Matrix, Vector

R = math.radians
TEX = os.path.join(WORK, "tex")
SOLID = {"MK_JOINT": (0.07, 0.075, 0.085), "MK_CHROME": (0.78, 0.80, 0.82), "MK_ORANGE": (1.0, 0.40, 0.0),
         "MK_CYAN": (0.05, 0.9, 1.0), "MK_BLACK": (0.02, 0.02, 0.025), "MK_RED": (1.0, 0.06, 0.03)}
TEXTURED = ["mk_armor", "mk_plate", "mk_dark", "mk_hazard", "mk_diamond", "mk_decal", "mk_vent"]

def mat(name):
    m = bpy.data.materials.get(name)
    if m: return m
    m = bpy.data.materials.new(name); m.use_nodes = True
    nt = m.node_tree; b = nt.nodes.get("Principled BSDF")
    if name in SOLID:
        rgb = SOLID[name]; b.inputs["Base Color"].default_value = (*rgb, 1); m.diffuse_color = (*rgb, 1)
        b.inputs["Metallic"].default_value = 0.9 if name in ("MK_CHROME", "MK_JOINT") else 0.0
        b.inputs["Roughness"].default_value = 0.25 if name == "MK_CHROME" else 0.45
        if name in ("MK_CYAN", "MK_ORANGE", "MK_RED"):
            b.inputs["Emission Color"].default_value = (*rgb, 1)
            b.inputs["Emission Strength"].default_value = 3.0 if name != "MK_ORANGE" else 0.5
    else:
        img = bpy.data.images.load(os.path.join(TEX, name + ".png"), check_existing=True)
        t = nt.nodes.new("ShaderNodeTexImage"); t.image = img; t.interpolation = "Linear"
        nt.links.new(t.outputs["Color"], b.inputs["Base Color"])
        b.inputs["Metallic"].default_value = 0.55; b.inputs["Roughness"].default_value = 0.5
    return m

class Part:
    def __init__(self):
        self.bm = bmesh.new(); self.mats = []; self.uv = self.bm.loops.layers.uv.verify()
    def _new(self, before, m):
        if m not in self.mats: self.mats.append(m)
        i = self.mats.index(m)
        self.bm.normal_update()
        for f in self.bm.faces:
            if f in before: continue
            f.material_index = i
            n = f.normal; ax = max(range(3), key=lambda k: abs(n[k]))
            sg = 1 if n[ax] >= 0 else -1
            if ax == 0: uv = [(l.vert.co.y * sg, l.vert.co.z) for l in f.loops]
            elif ax == 1: uv = [(-l.vert.co.x * sg, l.vert.co.z) for l in f.loops]
            else: uv = [(l.vert.co.x, l.vert.co.y * sg) for l in f.loops]
            us = [u for u, _ in uv]; vs = [v for _, v in uv]
            du = (max(us) - min(us)) or 1; dv = (max(vs) - min(vs)) or 1
            for l, (u, v) in zip(f.loops, uv):
                l[self.uv].uv = ((u - min(us)) / du, (v - min(vs)) / dv)
    def box(self, c, size, m, rot=(0, 0, 0), bevel=0.0, off=(0, 0, 0), seg=1):
        before = set(self.bm.faces)
        M = Matrix.Translation(Vector(c)) @ Matrix.Rotation(R(rot[2]), 4, 'Z') @ Matrix.Rotation(R(rot[1]), 4, 'Y') \
            @ Matrix.Rotation(R(rot[0]), 4, 'X') @ Matrix.Translation(Vector(off)) @ Matrix.Diagonal((*size, 1))
        r = bmesh.ops.create_cube(self.bm, size=1.0, matrix=M)
        if bevel:
            vs = set(r["verts"]); es = list({e for v in vs for e in v.link_edges})
            bmesh.ops.bevel(self.bm, geom=list(vs) + es, offset=bevel, segments=seg, affect='EDGES', profile=0.5)
        self._new(before, m)
    def cyl(self, c, r, depth, m, axis='Z', seg=12, r2=None):
        before = set(self.bm.faces)
        A = {'Z': Matrix.Identity(4), 'X': Matrix.Rotation(R(90), 4, 'Y'), 'Y': Matrix.Rotation(R(90), 4, 'X')}[axis]
        bmesh.ops.create_cone(self.bm, cap_ends=True, segments=seg, radius1=r, radius2=r if r2 is None else r2,
                              depth=depth, matrix=Matrix.Translation(Vector(c)) @ A)
        self._new(before, m)
    def rod(self, a, b, r, m, seg=8):
        a, b = Vector(a), Vector(b); d = b - a
        q = Vector((0, 0, 1)).rotation_difference(d.normalized())
        before = set(self.bm.faces)
        bmesh.ops.create_cone(self.bm, cap_ends=True, segments=seg, radius1=r, radius2=r, depth=d.length,
                              matrix=Matrix.Translation((a + b) / 2) @ q.to_matrix().to_4x4())
        self._new(before, m)
    def piston(self, a, b, r, m_body, m_rod):
        a, b = Vector(a), Vector(b); mid = a + (b - a) * 0.55
        self.rod(a, mid, r, m_body, 10); self.rod(mid, b, r * 0.55, m_rod, 8)
        self.rod(mid - (b - a).normalized() * 0.004, mid + (b - a).normalized() * 0.004, r * 1.25, m_body, 10)

def tilt(top, bot):
    dy, dz = top[0] - bot[0], top[1] - bot[1]
    return math.degrees(math.atan2(-dy, dz))

ARM, PL, DK, HZ, DIA, DEC, VEN = (mat(n) for n in TEXTURED)
J, CH, OR, CY, BL, RD = (mat(n) for n in SOLID)
parts = {}

# ======================= torso (part11)
t = Part()
t.box((0, -0.005, 0.335), (0.20, 0.23, 0.15), ARM, bevel=0.022, seg=2)
t.box((0, 0.0, 0.418), (0.17, 0.20, 0.022), PL, bevel=0.006)
t.box((0, -0.145, 0.355), (0.155, 0.085, 0.108), PL, rot=(-22, 0, 0), bevel=0.016, seg=2)
t.box((0, -0.192, 0.374), (0.132, 0.014, 0.036), BL, rot=(-22, 0, 0), bevel=0.003)
t.box((0, -0.199, 0.374), (0.118, 0.006, 0.024), CY, rot=(-22, 0, 0))
for x in (-0.03, 0.03): t.box((x, -0.203, 0.374), (0.006, 0.006, 0.026), BL, rot=(-22, 0, 0))
t.box((0, -0.152, 0.298), (0.13, 0.05, 0.035), DK, rot=(25, 0, 0), bevel=0.006)
for s in (-1, 1):
    t.cyl((s * 0.055, -0.175, 0.300), 0.011, 0.014, J, axis='Y', seg=10)          # searchlights
    t.cyl((s * 0.055, -0.183, 0.300), 0.008, 0.004, CY, axis='Y', seg=10)
    t.box((s * 0.106, 0.0, 0.33), (0.022, 0.16, 0.11), DEC, bevel=0.005)        # number plates
    t.box((s * 0.118, 0.0, 0.268), (0.006, 0.15, 0.016), HZ)
    t.box((s * 0.108, 0.095, 0.33), (0.02, 0.03, 0.12), DK, bevel=0.004)
    # shoulder weapon block: missile pod over a twin autocannon
    t.box((s * 0.152, -0.01, 0.485), (0.092, 0.135, 0.072), ARM, bevel=0.012, seg=2)
    t.box((s * 0.152, 0.005, 0.523), (0.075, 0.105, 0.008), PL, bevel=0.002)
    t.box((s * 0.199, -0.01, 0.485), (0.004, 0.11, 0.014), HZ)
    t.box((s * 0.152, -0.079, 0.485), (0.08, 0.006, 0.058), DK)
    for ix in (-1, 0, 1):
        for iz in (-1, 1):
            p = (s * 0.152 + ix * 0.024, -0.083, 0.485 + iz * 0.0135)
            t.cyl(p, 0.0095, 0.006, OR, axis='Y', seg=10)
            t.cyl((p[0], p[1] - 0.003, p[2]), 0.0065, 0.004, BL, axis='Y', seg=10)
    t.box((s * 0.15, -0.06, 0.437), (0.05, 0.09, 0.038), DK, bevel=0.006)
    for dx in (-0.012, 0.012):
        t.rod((s * 0.15 + dx, -0.10, 0.437), (s * 0.15 + dx, -0.255, 0.437), 0.0065, J, 10)
        t.box((s * 0.15 + dx, -0.255, 0.437), (0.016, 0.018, 0.016), DK, bevel=0.002)
        t.cyl((s * 0.15 + dx, -0.266, 0.437), 0.004, 0.006, BL, axis='Y', seg=8)
    t.rod((s * 0.15, -0.10, 0.437), (s * 0.15, -0.20, 0.437), 0.012, J, 12)
    t.box((s * 0.12, -0.01, 0.438), (0.045, 0.06, 0.03), DK)
    # exhaust stacks
    t.cyl((s * 0.06, 0.115, 0.455), 0.016, 0.075, J, seg=12)
    t.cyl((s * 0.06, 0.115, 0.494), 0.012, 0.004, BL, seg=12)
    t.box((s * 0.06, 0.098, 0.44), (0.03, 0.01, 0.04), HZ)
t.box((0, 0.065, 0.431), (0.10, 0.07, 0.01), VEN)
t.cyl((0, 0.125, 0.335), 0.058, 0.04, J, axis='Y', seg=20)
t.cyl((0, 0.146, 0.335), 0.04, 0.006, OR, axis='Y', seg=20)
t.cyl((0, 0.150, 0.335), 0.024, 0.006, J, axis='Y', seg=12)
for i in range(-4, 5):
    t.box((i * 0.018, 0.138, 0.395), (0.005, 0.045, 0.05), DK)
t.box((0, 0.118, 0.27), (0.12, 0.012, 0.03), VEN)
t.rod((0.075, 0.06, 0.43), (0.08, 0.07, 0.56), 0.0028, BL, 6)
t.box((0.08, 0.07, 0.562), (0.008, 0.008, 0.008), RD)
t.rod((-0.065, 0.08, 0.43), (-0.067, 0.085, 0.50), 0.002, BL, 6)
t.cyl((-0.067, 0.085, 0.50), 0.012, 0.003, J, seg=10)
# brow, cheek armour, sensor head
t.box((0, -0.172, 0.408), (0.175, 0.065, 0.022), PL, rot=(-12, 0, 0), bevel=0.006)
t.box((0, -0.205, 0.402), (0.15, 0.01, 0.012), HZ, rot=(-12, 0, 0))
for s in (-1, 1):
    t.box((s * 0.088, -0.165, 0.345), (0.032, 0.095, 0.105), ARM, rot=(-22, 0, s * 14), bevel=0.008)
    t.box((s * 0.098, -0.2, 0.33), (0.012, 0.012, 0.05), OR, rot=(-22, 0, s * 14))
t.box((0, -0.05, 0.442), (0.05, 0.05, 0.03), DK, bevel=0.006)
t.cyl((0, -0.078, 0.445), 0.01, 0.008, CY, axis='Y', seg=10)
t.box((0, -0.05, 0.459), (0.035, 0.035, 0.006), VEN)
parts["part11"] = t

# ======================= chin cannon
g = Part()
g.cyl((0, -0.05, 0.222), 0.046, 0.03, J, seg=20)
g.box((0, -0.05, 0.214), (0.105, 0.065, 0.02), ARM, bevel=0.005)
g.box((0, -0.05, 0.226), (0.07, 0.04, 0.012), HZ)
parts["part16"] = g
c = Part()
c.cyl((0, -0.085, 0.21), 0.025, 0.075, DK, axis='Y', seg=14)
c.cyl((0, -0.124, 0.21), 0.02, 0.008, OR, axis='Y', seg=14)
c.box((0, -0.07, 0.235), (0.02, 0.05, 0.015), DK)
for k in range(6):
    a = R(60 * k); x, z = 0.0115 * math.cos(a), 0.21 + 0.0115 * math.sin(a)
    c.rod((x, -0.12, z), (x, -0.20, z), 0.0042, J, 6)
for y in (-0.15, -0.195):
    c.cyl((0, y, 0.21), 0.0195, 0.006, DK, axis='Y', seg=14)
parts["part17"] = c

# ======================= legs
for s, (hip, thigh, knee, shin, ankle, foot, toes) in ((-1, ("part9", "part4", "part3", "part2", "part1", "part14", "part12")),
                                                        (1, ("part10", "part8", "part7", "part6", "part5", "part15", "part13"))):
    x = s * 0.238
    h = Part()
    h.cyl((s * 0.125, 0.05, 0.44), 0.05, 0.10, J, axis='X', seg=20)
    h.cyl((s * 0.125, 0.05, 0.44), 0.034, 0.112, OR, axis='X', seg=16)
    h.cyl((s * 0.125, 0.05, 0.44), 0.02, 0.118, J, axis='X', seg=10)
    h.box((s * 0.125, 0.05, 0.488), (0.075, 0.07, 0.02), ARM, bevel=0.005)
    h.box((s * 0.125, 0.05, 0.499), (0.05, 0.05, 0.004), VEN)
    parts[hip] = h

    th = Part()
    a = tilt((0.04, 0.50), (0.12, 0.34))
    th.cyl((s * 0.205, 0.05, 0.488), 0.037, 0.09, J, axis='X', seg=16)
    th.box((x, 0.08, 0.42), (0.072, 0.088, 0.175), ARM, rot=(a, 0, 0), bevel=0.014, seg=2)
    th.box((x + s * 0.043, 0.08, 0.42), (0.014, 0.10, 0.155), PL, rot=(a, 0, 0), bevel=0.005)
    th.box((x + s * 0.051, 0.08, 0.42), (0.004, 0.03, 0.12), HZ, rot=(a, 0, 0))
    th.box((x, 0.08, 0.42), (0.05, 0.012, 0.10), VEN, rot=(a, 0, 0), off=(0, 0.047, 0))
    th.piston((x - s * 0.022, 0.005, 0.495), (x - s * 0.022, 0.092, 0.352), 0.012, J, CH)
    th.piston((x + s * 0.018, 0.000, 0.49), (x + s * 0.018, 0.085, 0.356), 0.009, J, CH)
    parts[thigh] = th

    kn = Part()
    a = tilt((0.119, 0.337), (0.03, 0.28))
    kn.cyl((x, 0.118, 0.337), 0.038, 0.09, J, axis='X', seg=20)
    kn.cyl((x, 0.118, 0.337), 0.024, 0.098, OR, axis='X', seg=14)
    kn.box((x, 0.075, 0.31), (0.058, 0.048, 0.12), ARM, rot=(a, 0, 0), bevel=0.008)
    kn.box((x, 0.152, 0.345), (0.064, 0.024, 0.08), PL, bevel=0.007, seg=2)
    kn.box((x, 0.166, 0.36), (0.02, 0.03, 0.03), DK, rot=(35, 0, 0), bevel=0.003)
    parts[knee] = kn

    sh = Part()
    a = tilt((0.03, 0.28), (0.079, 0.164))
    sh.cyl((x, 0.032, 0.281), 0.031, 0.085, J, axis='X', seg=16)
    sh.box((x, 0.058, 0.22), (0.078, 0.072, 0.155), ARM, rot=(a, 0, 0), bevel=0.012, seg=2)
    sh.box((x, 0.058, 0.22), (0.064, 0.018, 0.135), PL, rot=(a, 0, 0), off=(0, -0.041, 0), bevel=0.005)
    sh.box((x, 0.058, 0.22), (0.014, 0.006, 0.10), HZ, rot=(a, 0, 0), off=(0, -0.051, 0))
    sh.box((x, 0.058, 0.22), (0.05, 0.01, 0.07), VEN, rot=(a, 0, 0), off=(0, 0.037, 0.02))
    sh.piston((x + s * 0.032, 0.09, 0.275), (x + s * 0.032, 0.10, 0.168), 0.009, J, CH)
    sh.piston((x - s * 0.032, 0.09, 0.275), (x - s * 0.032, 0.10, 0.168), 0.009, J, CH)
    parts[shin] = sh

    an = Part()
    an.cyl((x, 0.079, 0.164), 0.031, 0.08, J, axis='X', seg=16)
    an.cyl((x, 0.079, 0.164), 0.019, 0.088, OR, axis='X', seg=12)
    an.box((x, 0.068, 0.11), (0.048, 0.042, 0.10), DK, rot=(tilt((0.079, 0.164), (0.056, 0.062)), 0, 0), bevel=0.006)
    an.piston((x + s * 0.02, 0.04, 0.16), (x + s * 0.02, 0.02, 0.07), 0.006, J, CH)
    parts[ankle] = an

    ft = Part()
    ft.box((x - s * 0.01, 0.0, 0.019), (0.152, 0.104, 0.034), DK, bevel=0.008, seg=2)
    ft.box((x - s * 0.01, 0.005, 0.046), (0.112, 0.082, 0.022), DIA, bevel=0.005)
    ft.box((x - s * 0.01, -0.036, 0.05), (0.104, 0.014, 0.02), HZ, rot=(-30, 0, 0))
    ft.box((x - s * 0.01, 0.066, 0.022), (0.055, 0.045, 0.034), ARM, bevel=0.007)
    ft.box((x - s * 0.01, 0.09, 0.012), (0.03, 0.03, 0.02), DK, rot=(-30, 0, 0))
    ft.cyl((x, 0.056, 0.062), 0.023, 0.07, J, axis='X', seg=14)
    for sx in (-1, 1):
        ft.box((x - s * 0.01 + sx * 0.077, 0.0, 0.022), (0.006, 0.08, 0.012), PL)
    parts[foot] = ft

    to = Part()
    for dx in (-0.031, 0.0, 0.031):
        to.box((x + dx, -0.066, 0.017), (0.023, 0.05, 0.027), PL, rot=(8, 0, 0), bevel=0.005)
        to.box((x + dx, -0.098, 0.011), (0.018, 0.022, 0.016), BL, rot=(22, 0, 0), bevel=0.002)
        to.cyl((x + dx, -0.045, 0.018), 0.009, 0.026, J, axis='X', seg=10)
    parts[toes] = to

total = 0
for name, p in parts.items():
    o = bpy.data.objects[name]
    me = bpy.data.meshes.new(name + "_mk2")
    p.bm.transform(o.matrix_world.inverted())
    p.bm.to_mesh(me); p.bm.free()
    for m in p.mats: me.materials.append(m)
    o.data = me
    total += len(me.polygons)
print("parts", len(parts), "faces", total, "verts", sum(len(bpy.data.objects[n].data.vertices) for n in parts))
