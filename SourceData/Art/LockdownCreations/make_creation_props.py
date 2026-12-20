"""Original creation props for Lockdown (player-made wall, trap, board, tape and stake), authored in headless Blender.

Everything here is made from scratch by this script: geometry from primitives, base-colour images baked from
procedural shader graphs (ambient occlusion, dirt, scuffs, edge wear) and small numpy tiles. No external asset is read.

  blender -b --factory-startup -P SourceData/Art/LockdownCreations/make_creation_props.py -- [--only ID,...] [--work DIR]

Outputs, per prop id, next to this script: <id>.gltf + <id>.bin + <id>_<Slot>.png (one base-colour image per material
slot), the same layout SketchfabP5A uses. Units: metres (Unreal imports centimetres). Blender +X becomes Unreal +X,
Blender -Y Unreal +Y, +Z stays up. Ground props stand with their bottom centre on the origin and face +X; the strip
props (tape, rope) start at the origin and run 1 m along +X so they can be scaled or repeated along a line.
The wall-slam stone chips (creation_chip_*) are the exception: loose debris a few centimetres across, centred on their
bounding box so the runtime can spin them about the origin.
Material slots named Accent or BannerCloth are near-white on purpose: the runtime multiplies them by a team tint.
"""

import bmesh
import bpy
import math
import os
import sys

import numpy as np
from mathutils import Matrix, Vector

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))
WORK = os.path.join(ROOT, "Artifacts", "overnight", "creation-props", "work")


def srgb(h):
    """Hex sRGB to linear RGB."""
    c = [((h >> s) & 255) / 255.0 for s in (16, 8, 0)]
    return tuple(x / 12.92 if x <= 0.04045 else ((x + 0.055) / 1.055) ** 2.4 for x in c)


# ---------------------------------------------------------------- numpy tiles (tileable, deterministic)

def tnoise(h, w, sy, sx, seed):
    """Tileable smooth noise in [0, 1]: white noise low-passed with a Gaussian in the frequency domain."""
    rng = np.random.default_rng(seed)
    n = rng.standard_normal((h, w))
    fy = np.fft.fftfreq(h)[:, None]
    fx = np.fft.fftfreq(w)[None, :]
    g = np.exp(-((fy * sy) ** 2 + (fx * sx) ** 2) * 2 * math.pi ** 2)
    r = np.real(np.fft.ifft2(np.fft.fft2(n) * g))
    r -= r.min()
    return r / max(r.max(), 1e-9)


def save_tile(name, rgb):
    os.makedirs(os.path.join(WORK, "tiles"), exist_ok=True)
    h, w = rgb.shape[:2]
    img = bpy.data.images.new(name, w, h, alpha=False, float_buffer=True)
    img.colorspace_settings.name = "Non-Color"  # before the pixels: changing it regenerates a generated image
    px = np.ones((h, w, 4), np.float32)
    px[..., :3] = np.clip(rgb, 0, None)
    img.pixels.foreach_set(px[::-1].ravel())  # Blender rows start at the bottom
    # Cycles reads images from disk or a packed copy, not from edited pixels: keep a working copy and load that.
    path = os.path.join(WORK, "tiles", name + ".exr")
    img.filepath_raw = path
    img.file_format = "OPEN_EXR"
    img.save()
    bpy.data.images.remove(img)
    img = bpy.data.images.load(path, check_existing=False)
    img.colorspace_settings.name = "Non-Color"
    return img


def tile_diamond():
    """Diamond tread plate height map (one tile = 12 cm)."""
    n = 256
    y, x = np.mgrid[0:n, 0:n] / n
    cell = 4
    u, v = x * cell, y * cell
    iu, iv = np.floor(u), np.floor(v)
    fu, fv = u - iu - 0.5, v - iv - 0.5
    flip = ((iu + iv) % 2) * 2 - 1
    a = (fu + flip * fv) / math.sqrt(2)
    b = (fu - flip * fv) / math.sqrt(2)
    lozenge = np.clip(1.0 - (np.abs(a) / 0.36) ** 2 - (np.abs(b) / 0.07) ** 2, 0, 1)
    hgt = np.sqrt(lozenge)
    grime = tnoise(n, n, 6, 6, 11)
    out = np.stack([hgt, grime, tnoise(n, n, 2, 2, 12)], -1)
    return save_tile("tile_diamond", out)


def tile_plywood():
    """Plywood face: grain along the first image axis (one tile = 1.25 m)."""
    n = 1024
    warp = tnoise(n, n, 60, 6, 21) * 160.0
    y, x = np.mgrid[0:n, 0:n].astype(np.float64)
    rings = 0.5 + 0.5 * np.sin((y + warp) * (2 * math.pi / 95.0))
    fine = tnoise(n, n, 1.2, 60, 22)
    knots = (tnoise(n, n, 18, 18, 23) > 0.82).astype(np.float64)
    out = np.stack([rings, fine, knots], -1)
    return save_tile("tile_plywood", out)


def tile_weave():
    """Woven polypropylene / cloth (one tile = 6 cm)."""
    n = 128
    y, x = np.mgrid[0:n, 0:n] / n
    k = 16
    over = ((np.floor(x * k) + np.floor(y * k)) % 2)
    tx = np.abs(np.sin(x * k * math.pi))
    ty = np.abs(np.sin(y * k * math.pi))
    thread = np.where(over > 0, tx, ty) ** 0.5
    out = np.stack([thread, tnoise(n, n, 3, 3, 31), over], -1)
    return save_tile("tile_weave", out)


# ---------------------------------------------------------------- scene and geometry helpers

def reset():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    sc = bpy.context.scene
    sc.render.engine = "CYCLES"
    sc.cycles.device = "CPU"
    sc.cycles.samples = 48
    sc.unit_settings.system = "METRIC"


def link(obj):
    bpy.context.scene.collection.objects.link(obj)
    return obj


def obj_from_bm(name, bm, pid=0):
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    a = me.attributes.new("pid", "FLOAT", "FACE")
    a.data.foreach_set("value", [float(pid)] * len(me.polygons))
    return link(bpy.data.objects.new(name, me))


def box(name, size, loc=(0, 0, 0), pid=0, rot=None):
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=1.0)
    bmesh.ops.scale(bm, vec=Vector(size), verts=bm.verts)
    if rot:
        bmesh.ops.rotate(bm, cent=(0, 0, 0), matrix=rot, verts=bm.verts)
    bmesh.ops.translate(bm, vec=Vector(loc), verts=bm.verts)
    return obj_from_bm(name, bm, pid)


def cyl(name, r1, r2, h, segs, loc=(0, 0, 0), pid=0, rot=None, caps=True):
    """Cylinder/cone standing on loc (bottom centre) along +Z, then rotated by rot about loc."""
    bm = bmesh.new()
    bmesh.ops.create_cone(bm, cap_ends=caps, cap_tris=False, segments=segs, radius1=r1, radius2=r2, depth=h)
    bmesh.ops.translate(bm, vec=Vector((0, 0, h / 2)), verts=bm.verts)
    if rot:
        bmesh.ops.rotate(bm, cent=(0, 0, 0), matrix=rot, verts=bm.verts)
    bmesh.ops.translate(bm, vec=Vector(loc), verts=bm.verts)
    return obj_from_bm(name, bm, pid)


def torus(name, R, r, segs, ring, loc=(0, 0, 0), pid=0, rot=None, squash=1.0):
    bm = bmesh.new()
    verts = []
    for i in range(segs):
        a = 2 * math.pi * i / segs
        row = []
        for j in range(ring):
            b = 2 * math.pi * j / ring
            rr = R + r * math.cos(b)
            row.append(bm.verts.new((rr * math.cos(a), rr * math.sin(a), r * squash * math.sin(b))))
        verts.append(row)
    for i in range(segs):
        for j in range(ring):
            bm.faces.new((verts[i][j], verts[(i + 1) % segs][j], verts[(i + 1) % segs][(j + 1) % ring], verts[i][(j + 1) % ring]))
    if rot:
        bmesh.ops.rotate(bm, cent=(0, 0, 0), matrix=rot, verts=bm.verts)
    bmesh.ops.translate(bm, vec=Vector(loc), verts=bm.verts)
    return obj_from_bm(name, bm, pid)


def tube_path(name, pts, radius, sides, pid=0, closed=False):
    """A tube swept along a polyline (parallel-transport frames)."""
    bm = bmesh.new()
    pts = [Vector(p) for p in pts]
    rings = []
    prev_n = None
    for i, p in enumerate(pts):
        t = (pts[min(i + 1, len(pts) - 1)] - pts[max(i - 1, 0)]).normalized()
        if prev_n is None:
            ref = Vector((0, 0, 1)) if abs(t.z) < 0.9 else Vector((1, 0, 0))
            prev_n = t.cross(ref).normalized()
        n = (prev_n - t * prev_n.dot(t)).normalized()
        prev_n = n
        b = t.cross(n)
        ring = []
        for j in range(sides):
            a = 2 * math.pi * j / sides
            ring.append(bm.verts.new(p + (n * math.cos(a) + b * math.sin(a)) * radius))
        rings.append(ring)
    for i in range(len(rings) - 1):
        for j in range(sides):
            bm.faces.new((rings[i][j], rings[i + 1][j], rings[i + 1][(j + 1) % sides], rings[i][(j + 1) % sides]))
    if not closed:
        bm.faces.new(list(reversed(rings[0])))
        bm.faces.new(rings[-1])
    return obj_from_bm(name, bm, pid)


def helix(radius, turns, height, steps_per_turn, start=(0, 0, 0)):
    n = int(turns * steps_per_turn)
    return [(start[0] + radius * math.cos(2 * math.pi * i / steps_per_turn), start[1] + radius * math.sin(2 * math.pi * i / steps_per_turn),
             start[2] + height * i / n) for i in range(n + 1)]


def extrude_profile_x(name, prof, x0, x1, pid=0):
    """Extrudes a closed YZ profile (list of (y, z)) from x0 to x1."""
    bm = bmesh.new()
    a = [bm.verts.new((x0, y, z)) for y, z in prof]
    b = [bm.verts.new((x1, y, z)) for y, z in prof]
    n = len(prof)
    for i in range(n):
        bm.faces.new((a[i], a[(i + 1) % n], b[(i + 1) % n], b[i]))
    bm.faces.new(list(reversed(a)))
    bm.faces.new(b)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    return obj_from_bm(name, bm, pid)


def bevel(obj, width, segs=2, angle=35.0, clamp=True):
    m = obj.modifiers.new("Bevel", "BEVEL")
    m.width = width
    m.segments = segs
    m.limit_method = "ANGLE"
    m.angle_limit = math.radians(angle)
    m.use_clamp_overlap = clamp
    m.miter_outer = "MITER_ARC"
    return obj


def boolean(obj, cutter, op="DIFFERENCE"):
    m = obj.modifiers.new("Bool", "BOOLEAN")
    m.operation = op
    m.solver = "EXACT"
    m.object = cutter
    apply_mods(obj)
    bpy.data.objects.remove(cutter, do_unlink=True)


def apply_mods(obj):
    dg = bpy.context.evaluated_depsgraph_get()
    me = bpy.data.meshes.new_from_object(obj.evaluated_get(dg), preserve_all_data_layers=True, depsgraph=dg)
    old = obj.data
    obj.modifiers.clear()
    obj.data = me
    bpy.data.meshes.remove(old)


def displace_noise(obj, amount, scale, seed=0, axis_mask=(1, 1, 1)):
    """Small deterministic vertex jitter (for soft goods)."""
    rng = np.random.default_rng(seed)
    for v in obj.data.vertices:
        p = v.co
        d = math.sin(p.x * scale + seed) * math.cos(p.y * scale * 1.3 + 2 * seed) * math.sin(p.z * scale * 0.7 + seed)
        d += rng.uniform(-0.3, 0.3)
        v.co = p + Vector((v.normal.x * axis_mask[0], v.normal.y * axis_mask[1], v.normal.z * axis_mask[2])) * d * amount


def join(objs, name):
    for o in objs:
        apply_mods(o)
    ctx = bpy.context
    for o in ctx.scene.objects:
        o.select_set(False)
    for o in objs:
        o.select_set(True)
    ctx.view_layer.objects.active = objs[0]
    bpy.ops.object.join()
    o = ctx.view_layer.objects.active
    o.name = name
    o.data.name = name
    return o


def assign_by_pid(obj, threshold=7.5, slot=1):
    pid = obj.data.attributes["pid"].data
    for p in obj.data.polygons:
        if pid[p.index].value > threshold:
            p.material_index = slot


def set_material_by(obj, slot_index, predicate):
    me = obj.data
    for p in me.polygons:
        if predicate(p, obj):
            p.material_index = slot_index


def shade(obj, angle=35.0):
    me = obj.data
    for p in me.polygons:
        p.use_smooth = True
    me.set_sharp_from_angle(angle=math.radians(angle))


def uv_per_slot(obj, margin=0.01, angle=55.0, skip=()):
    """Smart-projects each material slot's faces on their own, packed in 0..1 for that slot's own image."""
    ctx = bpy.context
    for o in ctx.scene.objects:
        o.select_set(False)
    obj.select_set(True)
    ctx.view_layer.objects.active = obj
    if not obj.data.uv_layers:
        obj.data.uv_layers.new(name="UVMap")
    bpy.ops.object.mode_set(mode="EDIT")
    for i in range(len(obj.material_slots)):
        if i in skip:
            continue
        bpy.ops.mesh.select_all(action="DESELECT")
        obj.active_material_index = i
        bpy.ops.object.material_slot_select()
        bpy.ops.uv.smart_project(angle_limit=math.radians(angle), island_margin=margin, area_weight=0.0, scale_to_bounds=False)
        bpy.ops.uv.pack_islands(margin=margin, rotate=True)
    bpy.ops.object.mode_set(mode="OBJECT")


def tri_count(obj):
    obj.data.calc_loop_triangles()
    return len(obj.data.loop_triangles)


def origin_bottom_centre(obj):
    """Moves the mesh so its bounding-box bottom centre sits on the origin (x/y centred)."""
    co = np.array([v.co[:] for v in obj.data.vertices])
    lo, hi = co.min(0), co.max(0)
    off = Vector((-(lo[0] + hi[0]) / 2, -(lo[1] + hi[1]) / 2, -lo[2]))
    obj.data.transform(Matrix.Translation(off))
    return hi - lo


# ---------------------------------------------------------------- bake graph DSL

class NB:
    def __init__(self, mat):
        mat.use_nodes = True
        self.nt = mat.node_tree
        self.nt.nodes.clear()
        self.out = self.nt.nodes.new("ShaderNodeOutputMaterial")
        self._co = None

    def n(self, t, **kw):
        node = self.nt.nodes.new(t)
        for k, v in kw.items():
            setattr(node, k, v)
        return node

    def put(self, sock, v):
        if hasattr(v, "is_output"):
            self.nt.links.new(v, sock)
        elif isinstance(v, tuple) and sock.type == "RGBA":
            sock.default_value = tuple(v) + (1.0,) * (4 - len(v))
        else:
            sock.default_value = v

    @staticmethod
    def sock(node, ident, out=False):
        for s in (node.outputs if out else node.inputs):
            if s.identifier == ident or s.name == ident:
                if out or s.enabled:
                    return s
        raise KeyError(ident)

    def co(self):
        if self._co is None:
            self._co = self.n("ShaderNodeTexCoord").outputs["Object"]
        return self._co

    def xyz(self, v=None):
        s = self.n("ShaderNodeSeparateXYZ")
        self.put(s.inputs[0], v if v is not None else self.co())
        return s.outputs[0], s.outputs[1], s.outputs[2]

    def vec(self, x, y, z):
        c = self.n("ShaderNodeCombineXYZ")
        for i, v in enumerate((x, y, z)):
            self.put(c.inputs[i], v)
        return c.outputs[0]

    def vmath(self, op, a, b=None, scale=None):
        m = self.n("ShaderNodeVectorMath", operation=op)
        self.put(m.inputs[0], a)
        if b is not None:
            self.put(m.inputs[1], b)
        if scale is not None:
            self.put(m.inputs[3], scale)
        return m.outputs["Value"] if op in ("DOT_PRODUCT", "LENGTH", "DISTANCE") else m.outputs["Vector"]

    def math(self, op, a, b=0.0, clamp=False):
        m = self.n("ShaderNodeMath", operation=op, use_clamp=clamp)
        self.put(m.inputs[0], a)
        self.put(m.inputs[1], b)
        return m.outputs[0]

    def mr(self, v, a, b, c=0.0, d=1.0, clamp=True, interp="LINEAR"):
        m = self.n("ShaderNodeMapRange", clamp=clamp, interpolation_type=interp)
        self.put(m.inputs["Value"], v)
        self.put(m.inputs["From Min"], a)
        self.put(m.inputs["From Max"], b)
        self.put(m.inputs["To Min"], c)
        self.put(m.inputs["To Max"], d)
        return m.outputs["Result"]

    def mix(self, fac, a, b, blend="MIX"):
        m = self.n("ShaderNodeMix", data_type="RGBA", blend_type=blend, clamp_result=True)
        self.put(self.sock(m, "Factor_Float"), fac)
        self.put(self.sock(m, "A_Color"), a)
        self.put(self.sock(m, "B_Color"), b)
        return self.sock(m, "Result_Color", out=True)

    def noise(self, scale, detail=4.0, rough=0.55, vec=None, distortion=0.0, w=None):
        m = self.n("ShaderNodeTexNoise")
        if w is not None:
            m.noise_dimensions = "4D"
            self.put(m.inputs["W"], w)
        self.put(m.inputs["Vector"], vec if vec is not None else self.co())
        self.put(m.inputs["Scale"], scale)
        self.put(m.inputs["Detail"], detail)
        self.put(m.inputs["Roughness"], rough)
        self.put(m.inputs["Distortion"], distortion)
        return m.outputs["Fac"]

    def voronoi_edge(self, scale, vec=None):
        m = self.n("ShaderNodeTexVoronoi", feature="DISTANCE_TO_EDGE")
        self.put(m.inputs["Vector"], vec if vec is not None else self.co())
        self.put(m.inputs["Scale"], scale)
        return m.outputs["Distance"]

    def stretch(self, sx, sy, sz, v=None):
        return self.vmath("MULTIPLY", v if v is not None else self.co(), (sx, sy, sz))

    def ao(self, dist=0.25, local=False):
        m = self.n("ShaderNodeAmbientOcclusion", samples=16, only_local=local)
        self.put(m.inputs["Distance"], dist)
        return m.outputs["AO"]

    def edge(self, radius=0.006, lo=0.02, hi=0.25):
        bev = self.n("ShaderNodeBevel", samples=8)
        self.put(bev.inputs["Radius"], radius)
        geo = self.n("ShaderNodeNewGeometry")
        d = self.vmath("DOT_PRODUCT", bev.outputs["Normal"], geo.outputs["Normal"])
        return self.mr(self.math("SUBTRACT", 1.0, d), lo, hi)

    def normal_z(self):
        geo = self.n("ShaderNodeNewGeometry")
        return self.xyz(geo.outputs["Normal"])[2]

    def pid(self):
        a = self.n("ShaderNodeAttribute", attribute_name="pid", attribute_type="GEOMETRY")
        return a.outputs["Fac"]

    def is_pid(self, k):
        return self.math("COMPARE", self.pid(), float(k)) if False else self._cmp(k)

    def _cmp(self, k):
        m = self.n("ShaderNodeMath", operation="COMPARE")
        self.put(m.inputs[0], self.pid())
        self.put(m.inputs[1], float(k))
        m.inputs[2].default_value = 0.1
        return m.outputs[0]

    def tile(self, img, scale, vec=None, blend=0.25, chan=0):
        """A numpy tile box-projected in object space; returns one channel (0..2)."""
        t = self.n("ShaderNodeTexImage", image=img, projection="BOX", projection_blend=blend, interpolation="Linear")
        self.put(t.inputs["Vector"], self.vmath("SCALE", vec if vec is not None else self.co(), scale=scale))
        s = self.n("ShaderNodeSeparateColor")
        self.nt.links.new(t.outputs["Color"], s.inputs[0])
        return s.outputs[chan]

    def tile_uv(self, img, chan=0, su=1.0, sv=1.0):
        uv = self.n("ShaderNodeUVMap").outputs[0]
        t = self.n("ShaderNodeTexImage", image=img, interpolation="Linear")
        self.put(t.inputs["Vector"], self.vmath("MULTIPLY", uv, (su, sv, 1.0)))
        s = self.n("ShaderNodeSeparateColor")
        self.nt.links.new(t.outputs["Color"], s.inputs[0])
        return s.outputs[chan]

    def emit(self, col):
        e = self.n("ShaderNodeEmission")
        self.put(e.inputs["Color"], col)
        e.inputs["Strength"].default_value = 1.0
        self.nt.links.new(e.outputs[0], self.out.inputs["Surface"])

    # common layers -------------------------------------------------------
    def grime_base(self, col, height=0.3, tone=0x4F473B, strength=0.75, seed=0.0):
        z = self.xyz()[2]
        n = self.noise(9.0, 6, 0.6, w=seed) if seed else self.noise(9.0, 6, 0.6)
        up = self.math("ADD", z, self.math("MULTIPLY", n, height * 0.5))
        f = self.mr(up, height * 0.2, height, strength, 0.0)
        return self.mix(f, col, srgb(tone))

    def streaks(self, col, tone=0x6B6152, amount=0.25, scale=14.0):
        v = self.stretch(scale, scale, 0.6)
        n = self.noise(1.0, 3, 0.5, vec=v)
        f = self.mr(n, 0.55, 0.8, 0.0, amount)
        return self.mix(f, col, srgb(tone))

    def mottle(self, col, a=0.07, scale=3.0, tone=None):
        n = self.noise(scale, 5, 0.6)
        if tone is None:
            return self.mix(self.mr(n, 0.3, 0.7, 0.0, 1.0), self.mix(a, col, (0, 0, 0), "MULTIPLY"), self.mix(a, col, (1, 1, 1), "SCREEN"))
        return self.mix(self.mr(n, 0.35, 0.75, 0.0, a), col, srgb(tone))

    def ao_mul(self, col, dist=0.25, low=0.45):
        return self.mix(1.0, col, self.mr(self.ao(dist), 0.0, 1.0, low, 1.0), "MULTIPLY")

    def specks(self, col, tone, scale=60.0, thresh=0.72, amount=0.8):
        n = self.noise(scale, 2, 0.5)
        return self.mix(self.mr(n, thresh, thresh + 0.04, 0.0, amount), col, srgb(tone))


# ---------------------------------------------------------------- bake and export

def make_slots(obj, names):
    obj.data.materials.clear()
    for p in obj.data.polygons:
        p.material_index = 0
    for nm in names:
        m = bpy.data.materials.get(nm) or bpy.data.materials.new(nm)
        obj.data.materials.append(m)


def bake(obj, prop_id, sizes):
    """Bakes every slot's emission graph into <prop_id>_<Slot>.png at sizes[slot] (w, h)."""
    sc = bpy.context.scene
    ground = box("bake_ground", (30, 30, 0.02), (0, 0, -0.01))
    ground.hide_render = False
    images = {}
    for slot in obj.material_slots:
        m = slot.material
        w, h = sizes[m.name]
        img = bpy.data.images.new(f"{prop_id}_{m.name}", w, h, alpha=False)
        img.colorspace_settings.name = "sRGB"
        node = m.node_tree.nodes.new("ShaderNodeTexImage")
        node.image = img
        m.node_tree.nodes.active = node
        images[m.name] = img
    for o in sc.objects:
        o.select_set(False)
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    sc.render.bake.margin = 6
    sc.render.bake.use_clear = True
    sc.cycles.samples = 64
    bpy.ops.object.bake(type="EMIT")
    bpy.data.objects.remove(ground, do_unlink=True)
    paths = {}
    for name, img in images.items():
        p = os.path.join(HERE, f"{prop_id}_{name}.png")
        img.filepath_raw = p
        img.file_format = "PNG"
        img.save()
        paths[name] = p
    return paths


def export_prop(obj, prop_id, paths, metallic=None):
    """Rebuilds each slot as a plain glTF material (base-colour image) and writes <prop_id>.gltf next to the script."""
    metallic = metallic or {}
    for slot in obj.material_slots:
        m = slot.material
        nt = m.node_tree
        nt.nodes.clear()
        out = nt.nodes.new("ShaderNodeOutputMaterial")
        bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
        img = bpy.data.images.load(paths[m.name], check_existing=False)
        img.name = f"{prop_id}_{m.name}"
        tex = nt.nodes.new("ShaderNodeTexImage")
        tex.image = img
        nt.links.new(tex.outputs["Color"], bsdf.inputs["Base Color"])
        bsdf.inputs["Roughness"].default_value = 0.85
        bsdf.inputs["Metallic"].default_value = metallic.get(m.name, 0.0)
        nt.links.new(bsdf.outputs[0], out.inputs["Surface"])
    # Only the prop goes in the file.
    for o in list(bpy.context.scene.objects):
        if o != obj:
            bpy.data.objects.remove(o, do_unlink=True)
    if "pid" in obj.data.attributes:
        obj.data.attributes.remove(obj.data.attributes["pid"])
    path = os.path.join(HERE, prop_id + ".gltf")
    bpy.ops.export_scene.gltf(
        filepath=path, check_existing=False, export_format="GLTF_SEPARATE", export_image_format="AUTO",
        export_texture_dir="", export_texcoords=True, export_normals=True, export_tangents=False,
        export_materials="EXPORT", export_vertex_color="NONE", export_cameras=False, export_lights=False,
        export_extras=False, export_yup=True, export_apply=True, export_animations=False, export_skins=False,
        export_morph=False, use_selection=False)
    return path


def finish(obj, prop_id, sizes, report, metallic=None, uv=True, uv_skip=()):
    shade(obj)
    if uv:
        uv_per_slot(obj, skip=uv_skip)
    paths = bake(obj, prop_id, sizes)
    co = np.array([v.co[:] for v in obj.data.vertices])
    lo, hi = co.min(0), co.max(0)
    tris = tri_count(obj)
    export_prop(obj, prop_id, paths, metallic)
    report.append({"id": prop_id, "tris": tris, "min_cm": [round(x * 100, 1) for x in lo], "max_cm": [round(x * 100, 1) for x in hi],
                   "slots": {k: list(v) for k, v in sizes.items()}})


# ---------------------------------------------------------------- the props

def prop_barrier(report):
    """Wall module: a water-filled HDPE road barrier, 100 cm long (X), 60 cm thick (Y), 120 cm tall.

    Modules are laid nose to tail every 100 cm along +X (hinge lugs interleave with the neighbour's). The 20 cm band
    round the upper body is the Accent slot (white reflective sheeting) that the game tints per owner.
    """
    reset()
    half = [(0.300, 0.000), (0.300, 0.060), (0.282, 0.085), (0.255, 0.150), (0.215, 0.360), (0.185, 0.560),
            (0.172, 0.700), (0.160, 0.900), (0.150, 1.020), (0.135, 1.120), (0.100, 1.180), (0.055, 1.200)]
    prof = half + [(-y, z) for y, z in reversed(half)]
    body = extrude_profile_x("body", prof, -0.5, 0.5, pid=0)
    bevel(body, 0.018, 3, 25)
    apply_mods(body)
    # Hand hole through the top, forklift tunnels through the foot.
    hole = box("hole", (0.34, 1.0, 0.11), (0, 0, 1.035))
    bevel(hole, 0.045, 4, 30)
    apply_mods(hole)
    boolean(body, hole)
    for x in (-0.24, 0.24):
        t = box("tunnel", (0.20, 1.0, 0.10), (x, 0, 0.035))
        bevel(t, 0.025, 3, 30)
        apply_mods(t)
        boolean(body, t)
    # Vertical moulded grooves on both lower faces (follow the face's slope).
    for side in (-1, 1):
        for x in (-0.30, 0.0, 0.30):
            g = box("groove", (0.035, 0.03, 0.42), (x, side * 0.218, 0.43), rot=Matrix.Rotation(math.radians(8.6 * side), 3, "X"))
            bevel(g, 0.012, 2, 30)
            apply_mods(g)
            boolean(body, g)
    # Moulded horizontal ribs above and below the band.
    parts = [body]
    for z, w in ((0.69, 0.176), (0.915, 0.161)):
        r = extrude_profile_x("rib", [(w + 0.008, z - 0.012), (w + 0.008, z + 0.012), (-w - 0.008, z + 0.012), (-w - 0.008, z - 0.012)], -0.47, 0.47, pid=0)
        bevel(r, 0.005, 2, 30)
        parts.append(r)
    # Hinge lugs (interleave with the neighbour's at x = +-0.5) with a steel pin, the fill cap and the drain plug.
    for x, y, pz in ((0.5, 0.105, (0.22, 0.86)), (-0.5, -0.105, (0.22, 0.86))):
        for z in pz:
            l = cyl("lug", 0.05, 0.05, 0.13, 14, (x, y, z), pid=0)
            bevel(l, 0.01, 2, 30)
            parts.append(l)
        if x > 0:
            parts.append(cyl("pin", 0.012, 0.012, 0.84, 8, (x, y, 0.18), pid=2))
    cap = cyl("cap", 0.06, 0.055, 0.03, 20, (-0.26, 0, 1.19), pid=1)
    bevel(cap, 0.006, 2, 30)
    parts.append(cap)
    for k in range(8):
        a = 2 * math.pi * k / 8
        parts.append(box("grip", (0.012, 0.012, 0.02), (-0.26 + 0.058 * math.cos(a), 0.058 * math.sin(a), 1.215), pid=1))
    plug = cyl("plug", 0.035, 0.035, 0.03, 14, (0.36, -0.245, 0.11), pid=1, rot=Matrix.Rotation(math.radians(-80), 3, "X"))
    parts.append(plug)
    obj = join(parts, "creation_barrier")
    make_slots(obj, ["Barrier", "Accent"])
    # The band: faces of the body between the ribs.
    set_material_by(obj, 1, lambda p, o: (0.70 < p.center.z < 0.905 and abs(p.normal.z) < 0.6 and abs(p.center.y) > 0.12))
    origin_bottom_centre(obj)
    # Barrier: weathered off-white HDPE, yellowed by sun, black rubber scuffs, mud at the foot, grey streaks.
    nb = NB(bpy.data.materials["Barrier"])
    col = srgb(0xD9D3C4)
    col = nb.mix(nb.mr(nb.noise(1.6, 3, 0.5), 0.35, 0.75, 0, 0.55), col, srgb(0xCDBE94))
    col = nb.mottle(col, 0.06, 18.0)
    col = nb.streaks(col, 0x7A705F, 0.35, 16.0)
    col = nb.grime_base(col, 0.42, 0x5A4E3E, 0.85)
    # Rubber scuffs from tyres and shoes, mostly low.
    z = nb.xyz()[2]
    sc = nb.mr(nb.noise(5.0, 8, 0.7, vec=nb.stretch(1.0, 1.0, 3.0)), 0.68, 0.74, 0, 0.75)
    sc = nb.math("MULTIPLY", sc, nb.mr(z, 0.75, 0.2))
    col = nb.mix(sc, col, srgb(0x2B2A28))
    # Scratches: thin long marks along X.
    scr = nb.mr(nb.noise(1.0, 2, 0.5, vec=nb.stretch(2.0, 90.0, 60.0)), 0.74, 0.76, 0, 0.5)
    col = nb.mix(scr, col, srgb(0xF2EFE8))
    e = nb.edge(0.008, 0.03, 0.3)
    col = nb.mix(nb.math("MULTIPLY", e, 0.6), col, srgb(0xF3F1EA))
    # Cap / plug: faded orange; pin: rusty steel.
    capc = nb.mottle(srgb(0xC4561E), 0.1, 30.0)
    col = nb.mix(nb.is_pid(1), col, nb.grime_base(capc, 0.2, 0x3A3026, 0.4))
    col = nb.mix(nb.is_pid(2), col, nb.mix(nb.mr(nb.noise(25.0, 6, 0.7), 0.45, 0.6), srgb(0x5E5A55), srgb(0x6E3B1E)))
    nb.emit(nb.ao_mul(col, 0.22, 0.42))
    # Accent: white retro-reflective sheeting, slightly dirty, chipped at the corners (left white for the tint).
    nb = NB(bpy.data.materials["Accent"])
    col = srgb(0xF4F4F0)
    hexes = nb.mr(nb.voronoi_edge(260.0), 0.0, 0.08, 0.88, 1.0)
    col = nb.mix(1.0, col, nb.vec(hexes, hexes, hexes), "MULTIPLY")
    col = nb.streaks(col, 0x9C9688, 0.25, 22.0)
    col = nb.mottle(col, 0.05, 10.0)
    chip = nb.math("MULTIPLY", nb.edge(0.01, 0.05, 0.3), nb.mr(nb.noise(30.0, 4, 0.6), 0.45, 0.6))
    col = nb.mix(chip, col, srgb(0xB9B3A4))
    scr = nb.mr(nb.noise(1.0, 2, 0.5, vec=nb.stretch(2.0, 120.0, 80.0)), 0.75, 0.77, 0, 0.45)
    col = nb.mix(scr, col, srgb(0x8F897C))
    nb.emit(nb.ao_mul(col, 0.15, 0.55))
    finish(obj, "creation_barrier", {"Barrier": (1024, 1024), "Accent": (512, 512)}, report)


def trap_parts(sprung):
    parts = []
    # Base tray and the angle-iron frame (70 x 70 cm, 9 cm tall).
    tray = box("tray", (0.66, 0.66, 0.015), (0, 0, 0.0075), pid=1)
    parts.append(tray)
    for i, (sx, sy, x, y) in enumerate(((0.70, 0.06, 0, 0.32), (0.70, 0.06, 0, -0.32), (0.06, 0.58, 0.32, 0), (0.06, 0.58, -0.32, 0))):
        b = box("rail", (sx, sy, 0.09), (x, y, 0.045), pid=0)
        bevel(b, 0.006, 2, 30)
        parts.append(b)
    # Corner gussets and bolts (ground anchors).
    for sx in (-1, 1):
        for sy in (-1, 1):
            g = box("gusset", (0.09, 0.09, 0.012), (sx * 0.3, sy * 0.3, 0.096), pid=0)
            bevel(g, 0.004, 1, 30)
            parts.append(g)
            parts.append(cyl("bolt", 0.014, 0.014, 0.012, 6, (sx * 0.31, sy * 0.31, 0.102), pid=4))
    # Hinge on -X: barrel along Y and two knuckle brackets.
    hz = 0.085
    parts.append(cyl("hinge", 0.016, 0.016, 0.50, 12, (-0.27, -0.25, hz), pid=4, rot=Matrix.Rotation(math.radians(-90), 3, "X")))
    for y in (-0.22, 0.0, 0.22):
        k = box("knuckle", (0.05, 0.05, 0.07), (-0.275, y, 0.05), pid=4)
        bevel(k, 0.006, 1, 30)
        parts.append(k)
    # Trigger latch on +X.
    latch = box("latch", (0.06, 0.12, 0.05), (0.27, 0, 0.065), pid=4)
    bevel(latch, 0.006, 1, 30)
    parts.append(latch)
    parts.append(cyl("latchpin", 0.01, 0.01, 0.16, 8, (0.25, -0.08, 0.08), pid=4, rot=Matrix.Rotation(math.radians(-90), 3, "X")))
    # Plate: 54 x 54 cm tread plate with a turned-down lip, hinged at x = -0.27.
    plate = box("plate", (0.54, 0.54, 0.022), (0, 0, 0), pid=2)
    bevel(plate, 0.008, 2, 30)
    apply_mods(plate)
    # The underside (red-oxide primer, rust) is its own part, so the sprung plate does not show tread below.
    under = plate.data.attributes["pid"].data
    for poly in plate.data.polygons:
        if poly.normal.z < -0.5:
            under[poly.index].value = 6.0
    lip = []
    for sx, sy, x, y in ((0.54, 0.02, 0, 0.26), (0.54, 0.02, 0, -0.26), (0.02, 0.50, 0.26, 0), (0.02, 0.50, -0.26, 0)):
        lb = box("lip", (sx, sy, 0.03), (x, y, -0.02), pid=2)
        bevel(lb, 0.004, 1, 30)
        apply_mods(lb)
        lip.append(lb)
    # Warning disc in the middle of the plate (painted ring).
    disc = cyl("disc", 0.12, 0.12, 0.004, 32, (0, 0, 0.011), pid=3)
    ribs = []
    for y in (-0.12, 0.12):
        rb = box("rib", (0.50, 0.025, 0.03), (0, y, -0.025), pid=4)
        bevel(rb, 0.004, 1, 30)
        apply_mods(rb)
        ribs.append(rb)
    # Spring mount: a cup welded under the plate's centre, with a gusset each side.
    mount = cyl("mount", 0.098, 0.092, 0.016, 24, (0, 0, -0.027), pid=4)
    bevel(mount, 0.003, 1, 30)
    apply_mods(mount)
    for a in (0.0, math.pi / 2):
        gu = box("mgusset", (0.24, 0.012, 0.02), (0, 0, -0.021), pid=6, rot=Matrix.Rotation(a, 3, "Z"))
        apply_mods(gu)
        ribs.append(gu)
    ribs.append(mount)
    plate_group = [plate] + lip + [disc] + ribs
    hinge_axis = Vector((-0.27, 0, hz))
    angle = math.radians(58) if sprung else 0.0
    rest_z = 0.080
    for p in plate_group:
        p.data.transform(Matrix.Translation((0, 0, rest_z)))
        # Rotate about the hinge (Y axis): +X edge flips up.
        m = Matrix.Translation(hinge_axis) @ Matrix.Rotation(-angle, 4, "Y") @ Matrix.Translation(-hinge_axis)
        p.data.transform(m)
    parts += plate_group
    # Coil spring from the tray to the plate's underside centre.
    top = Matrix.Translation(hinge_axis) @ Matrix.Rotation(-angle, 4, "Y") @ Matrix.Translation(-hinge_axis) @ Vector((0.0, 0, rest_z - 0.027))
    bottom = Vector((0.0, 0, 0.018))
    axis = top - bottom
    length = axis.length
    turns = 5.0 if sprung else 2.8
    wire = 0.006
    pts = helix(0.085, turns, length, 22)
    rot = axis.normalized().to_track_quat("Z", "X").to_matrix().to_4x4()
    pts = [(Matrix.Translation(bottom) @ rot @ Vector(p))[:] for p in pts]
    parts.append(tube_path("spring", pts, wire, 7, pid=5))
    # Spring seat cups.
    parts.append(cyl("seat", 0.10, 0.095, 0.012, 24, bottom[:], pid=4))
    return parts


def trap_paint(obj, diamond):
    nb = NB(bpy.data.materials["Trap"])
    x, y, z = nb.xyz()
    # Frame: hazard stripes (yellow / black) at 45 degrees in object space, chipped to steel and rust.
    s = nb.math("FRACT", nb.math("MULTIPLY", nb.math("ADD", x, y), 1.0 / 0.07))
    stripes = nb.mr(s, 0.48, 0.52)
    paint = nb.mix(stripes, srgb(0xE3A713), srgb(0x1C1B19))
    paint = nb.mottle(paint, 0.08, 20.0)
    chip = nb.math("ADD", nb.math("MULTIPLY", nb.edge(0.006, 0.03, 0.25), 0.9), nb.mr(nb.noise(18.0, 8, 0.7), 0.62, 0.7, 0, 0.8))
    steel = nb.mix(nb.mr(nb.noise(40.0, 6, 0.7), 0.4, 0.65), srgb(0x6D6A64), srgb(0x7B4120))
    frame = nb.mix(nb.math("MINIMUM", chip, 1.0), paint, steel)
    frame = nb.grime_base(frame, 0.08, 0x3E352A, 0.6)
    # Tray: dark, muddy, leaves of rust.
    tray = nb.mix(nb.mr(nb.noise(10.0, 6, 0.7), 0.35, 0.7), srgb(0x2A2723), srgb(0x5A3A22))
    # Plate: diamond tread, worn bright on the lozenge tops, grime and rust in the valleys.
    h = nb.tile(diamond, 1.0 / 0.12, chan=0)
    g = nb.tile(diamond, 1.0 / 0.12, chan=1)
    plate = nb.mix(nb.mr(h, 0.05, 0.6), srgb(0x34332F), srgb(0xA7A49C))
    plate = nb.mix(nb.mr(g, 0.55, 0.85, 0, 0.6), plate, srgb(0x6B3A1E))
    plate = nb.mix(nb.math("MULTIPLY", nb.edge(0.008, 0.03, 0.3), 0.7), plate, srgb(0xB4B1AA))
    plate = nb.mottle(plate, 0.1, 6.0)
    # Disc: red warning paint, scuffed in the middle by feet.
    disc = nb.mix(nb.mr(nb.noise(25.0, 6, 0.6), 0.55, 0.7, 0, 0.7), srgb(0xA8261C), srgb(0x7E7B75))
    # Hardware: dark oily steel. Spring: zinc plate gone dull with rust spots.
    hard = nb.mix(nb.mr(nb.noise(30.0, 4, 0.6), 0.5, 0.7), srgb(0x2F2E2C), srgb(0x5C3420))
    spring = nb.mix(nb.mr(nb.noise(35.0, 6, 0.7), 0.55, 0.72), srgb(0xA9A69D), srgb(0x7A4423))
    col = frame
    # Plate underside: red-oxide primer gone to rust, grime in the corners, bright where the spring rubbed.
    under = nb.mix(nb.mr(nb.noise(9.0, 8, 0.7), 0.4, 0.68), srgb(0x7A3626), srgb(0x4E2A18))
    under = nb.mix(nb.mr(nb.noise(30.0, 6, 0.7), 0.6, 0.72, 0, 0.8), under, srgb(0x8A4A22))
    under = nb.mix(nb.math("MULTIPLY", nb.edge(0.006, 0.03, 0.25), 0.7), under, srgb(0x6E6A62))
    under = nb.mottle(under, 0.12, 4.0)
    for k, c in ((1, tray), (2, plate), (3, disc), (4, hard), (5, spring), (6, under)):
        col = nb.mix(nb.is_pid(k), col, c)
    nb.emit(nb.ao_mul(col, 0.12, 0.35))


def prop_trap(report, sprung):
    reset()
    diamond = tile_diamond()
    obj = join(trap_parts(sprung), "creation_trap_" + ("sprung" if sprung else "armed"))
    make_slots(obj, ["Trap"])
    trap_paint(obj, diamond)
    finish(obj, "creation_trap_" + ("sprung" if sprung else "armed"), {"Trap": (1024, 1024)}, report, metallic={"Trap": 0.0})


def prop_board(report):
    """Deflector board: a plywood sheet on a welded steel stand, face toward +X, 120 cm wide (= the board's 60 cm radius x 2)."""
    reset()
    ply = tile_plywood()
    weave = tile_weave()
    lean = math.radians(-9)  # top leans back (toward -X)
    W, H, T, Z0 = 1.20, 1.00, 0.028, 0.20
    tilt = Matrix.Rotation(lean, 4, "Y")
    pivot = Vector((0.0, 0, Z0))
    M = Matrix.Translation(pivot) @ tilt @ Matrix.Translation(-pivot)
    parts = []
    panel = box("panel", (T, W, H), (0, 0, Z0 + H / 2), pid=0)
    bevel(panel, 0.004, 1, 30)
    apply_mods(panel)
    panel.data.transform(M)
    parts.append(panel)
    # Steel angle frame round the sheet (back side) and two uprights.
    fr = []
    for sz, z in ((W + 0.04, Z0 - 0.01), (W + 0.04, Z0 + H + 0.01)):
        fr.append(box("frameh", (0.035, sz, 0.035), (-T / 2 - 0.016, 0, z), pid=1))
    for y in (-W / 2 - 0.0, W / 2 + 0.0):
        fr.append(box("framev", (0.035, 0.035, H + 0.05), (-T / 2 - 0.016, y, Z0 + H / 2), pid=1))
    for y in (-0.42, 0.42):
        fr.append(box("upright", (0.04, 0.04, Z0 + H * 0.92), (-T / 2 - 0.02, y, (Z0 + H * 0.92) / 2), pid=1))
    for f in fr:
        bevel(f, 0.004, 1, 30)
        apply_mods(f)
        f.data.transform(M)
    parts += fr
    # Feet: square tube runners along X under each upright, rubber pads, rear braces.
    for y in (-0.42, 0.42):
        foot = box("foot", (0.72, 0.045, 0.045), (-0.12, y, 0.0225), pid=1)
        bevel(foot, 0.005, 1, 30)
        parts.append(foot)
        for x in (-0.44, 0.20):
            parts.append(box("pad", (0.07, 0.06, 0.012), (x, y, 0.006), pid=3))
        top = M @ Vector((-T / 2 - 0.02, y, Z0 + H * 0.7))
        parts.append(tube_path("brace", [(-0.44, y, 0.045), top[:]], 0.014, 6, pid=1))
        # End caps.
        for x in (-0.48, 0.24):
            parts.append(box("cap", (0.01, 0.05, 0.05), (x, y, 0.0225), pid=3))
    # One sandbag weighing the rear of each foot.
    for i, y in enumerate((-0.42, 0.42)):
        sb = box("sandbag", (0.24, 0.40, 0.11), (-0.30, y * 0.98, 0.095), pid=2, rot=Matrix.Rotation(math.radians(84 + 10 * i), 3, "Z"))
        sbm = sb.modifiers.new("sub", "SUBSURF")
        sbm.levels = 2
        apply_mods(sb)
        displace_noise(sb, 0.010, 24.0, seed=3 + i)
        parts.append(sb)
    # A third sandbag over the front of one foot, so the stand reads as weighted from the game camera.
    sb = box("sandbag", (0.20, 0.34, 0.10), (0.12, -0.42, 0.093), pid=2, rot=Matrix.Rotation(math.radians(6), 3, "Z"))
    sbm = sb.modifiers.new("sub", "SUBSURF")
    sbm.levels = 2
    apply_mods(sb)
    displace_noise(sb, 0.010, 24.0, seed=9)
    parts.append(sb)
    # Accent sign film on the face, 1 mm proud, inset from the edges.
    film = box("film", (0.002, W - 0.12, H - 0.14), (T / 2 + 0.001, 0, Z0 + H / 2), pid=8)
    film.data.transform(M)
    parts.append(film)
    # Screw heads through the sheet into the frame.
    for y in (-W / 2 + 0.03, -0.42, 0.0, 0.42, W / 2 - 0.03):
        for z in (Z0 + 0.03, Z0 + H - 0.03):
            sc = cyl("screw", 0.008, 0.007, 0.004, 8, (T / 2, y, z), pid=1, rot=Matrix.Rotation(math.radians(90), 3, "Y"))
            sc.data.transform(M)
            parts.append(sc)
    obj = join(parts, "creation_board")
    for v in obj.data.vertices:
        v.co.z = max(v.co.z, 0.0)
    make_slots(obj, ["Board", "Accent"])
    assign_by_pid(obj)
    # Origin: on the ground under the centre of the board's face (the face is the bouncing plane, normal +X).

    nb = NB(bpy.data.materials["Board"])
    x, y, z = nb.xyz()
    # Plywood: grain along Y, greyed by weather, water stains and dark end grain at the edges.
    rings = nb.tile(ply, 1.0 / 1.25, chan=0)
    fine = nb.tile(ply, 1.0 / 1.25, chan=1)
    wood = nb.mix(nb.mr(rings, 0.3, 0.95, 0, 0.35), srgb(0xA9865A), srgb(0x6E5236))
    wood = nb.mix(nb.mr(fine, 0.3, 0.7, 0, 0.4), wood, srgb(0x8C6E4A))
    wood = nb.mix(nb.mr(nb.noise(2.5, 5, 0.6), 0.4, 0.75, 0.15, 0.7), wood, srgb(0x857C6E))
    # Layered end grain on the sheet's edges (plies every ~3.5 mm across the thickness).
    plies = nb.mr(nb.math("SINE", nb.math("MULTIPLY", x, 2 * math.pi / 0.0035)), -0.2, 1.0, 0, 0.5)
    wood = nb.mix(nb.math("MULTIPLY", plies, nb.mr(nb.math("ABSOLUTE", nb.normal_z()), 0.5, 0.9)), wood, srgb(0x3E2F20))
    stain = nb.mr(nb.noise(3.5, 6, 0.65, vec=nb.stretch(1.0, 1.0, 0.45)), 0.6, 0.66, 0, 0.45)
    wood = nb.mix(stain, wood, srgb(0x5D4A35))
    wood = nb.mix(nb.math("MULTIPLY", nb.edge(0.01, 0.04, 0.3), 0.7), wood, srgb(0x4A3A2A))
    wood = nb.grime_base(wood, 0.45, 0x4C4234, 0.7)
    # Steel: dark green-grey paint, chipped to rust.
    chip = nb.math("ADD", nb.math("MULTIPLY", nb.edge(0.005, 0.03, 0.25), 0.8), nb.mr(nb.noise(16.0, 8, 0.7), 0.64, 0.7, 0, 0.8))
    steel = nb.mix(nb.math("MINIMUM", chip, 1.0), nb.mottle(srgb(0x3B4440), 0.1, 14.0), nb.mix(nb.mr(nb.noise(40.0, 5, 0.6), 0.4, 0.6), srgb(0x5B5853), srgb(0x7A3F1E)))
    steel = nb.grime_base(steel, 0.18, 0x3A3024, 0.6)
    # Rusted weld spots where the tubes meet (distance in the board plane to each joint).
    weld = None
    for jy in (-0.6, -0.42, 0.42, 0.6):
        for jz in (0.05, Z0, Z0 + H * 0.7, Z0 + H):
            d = nb.math("SQRT", nb.math("ADD", nb.math("POWER", nb.math("SUBTRACT", y, jy), 2.0), nb.math("POWER", nb.math("SUBTRACT", z, jz), 2.0)))
            w = nb.mr(d, 0.06, 0.012)
            weld = w if weld is None else nb.math("MAXIMUM", weld, w)
    weld = nb.math("MULTIPLY", weld, nb.mr(nb.noise(28.0, 6, 0.7), 0.35, 0.6))
    steel = nb.mix(weld, steel, nb.mix(nb.mr(nb.noise(60.0, 4, 0.6), 0.4, 0.7), srgb(0x6B2E12), srgb(0x8F4A1C)))
    # Back of the sheet: bare ply with a faded sprayed setting-out grid and pencil marks (no text).
    gx = nb.math("FRACT", nb.math("MULTIPLY", y, 5.0))
    gz = nb.math("FRACT", nb.math("MULTIPLY", z, 5.0))
    grid = nb.math("MAXIMUM", nb.mr(nb.math("MINIMUM", gx, nb.math("SUBTRACT", 1.0, gx)), 0.022, 0.008),
                   nb.mr(nb.math("MINIMUM", gz, nb.math("SUBTRACT", 1.0, gz)), 0.022, 0.008))
    grid = nb.math("MULTIPLY", grid, nb.mr(nb.noise(6.0, 6, 0.7), 0.3, 0.6, 0.25, 0.75))
    pencil = nb.math("MAXIMUM", nb.mr(nb.noise(1.0, 2, 0.4, vec=nb.stretch(1.0, 3.0, 160.0)), 0.745, 0.75),
                     nb.mr(nb.noise(1.0, 2, 0.4, vec=nb.stretch(1.0, 140.0, 4.0), w=3.0), 0.745, 0.75))
    pencil = nb.math("MULTIPLY", pencil, nb.mr(nb.noise(2.0, 2, 0.5), 0.5, 0.6))
    geo_n = nb.xyz(nb.n("ShaderNodeNewGeometry").outputs["Normal"])[0]
    back = nb.mr(geo_n, -0.6, -0.8)
    wood_back = nb.mix(nb.math("MULTIPLY", grid, 0.8), wood, srgb(0x2D3545))
    wood_back = nb.mix(nb.math("MULTIPLY", pencil, 0.7), wood_back, srgb(0x4A4844))
    wood = nb.mix(back, wood, wood_back)
    # Sandbag: woven polypropylene, dusty, sun-bleached.
    wv = nb.tile(weave, 1.0 / 0.06, chan=0)
    bag = nb.mix(nb.mr(wv, 0.0, 1.0, 0, 0.35), srgb(0xCEC4AA), srgb(0x8C826B))
    bag = nb.mottle(bag, 0.12, 7.0)
    bag = nb.grime_base(bag, 0.12, 0x6B5E48, 0.7)
    rubber = nb.mottle(srgb(0x1F1E1C), 0.2, 30.0)
    col = wood
    for k, c in ((1, steel), (2, bag), (3, rubber)):
        col = nb.mix(nb.is_pid(k), col, c)
    nb.emit(nb.ao_mul(col, 0.2, 0.4))
    # Accent film: white reflective sheeting with black chevrons pointing along the face (+Y reads as "bounce").
    nb = NB(bpy.data.materials["Accent"])
    x, y, z = nb.xyz()
    zz = nb.math("SUBTRACT", z, Z0 + H / 2)
    chev = nb.math("FRACT", nb.math("MULTIPLY", nb.math("ADD", nb.math("ABSOLUTE", zz), y), 1.0 / 0.22))
    band = nb.mr(chev, 0.5, 0.53)
    band = nb.math("MULTIPLY", band, nb.mr(chev, 0.97, 0.94))
    col = nb.mix(band, srgb(0xF1F1EC), srgb(0x1D1D1B))
    hexes = nb.mr(nb.voronoi_edge(240.0), 0.0, 0.08, 0.9, 1.0)
    col = nb.mix(1.0, col, nb.vec(hexes, hexes, hexes), "MULTIPLY")
    col = nb.streaks(col, 0x8E8879, 0.4, 18.0)
    col = nb.mottle(col, 0.08, 6.0)
    # Mud splashed up from the ground, thickest at the bottom edge.
    splash = nb.math("MULTIPLY", nb.mr(z, Z0 + 0.35, Z0 + 0.05), nb.mr(nb.noise(14.0, 8, 0.7), 0.42, 0.62))
    col = nb.mix(nb.math("MULTIPLY", splash, 0.7), col, srgb(0x6A655C))
    # Torn and peeled film: neutral grey adhesive shows (so the owner tint barely changes it).
    torn = nb.mr(nb.noise(3.0, 6, 0.7), 0.66, 0.68)
    rag = nb.math("MULTIPLY", nb.math("SUBTRACT", nb.noise(14.0, 6, 0.7), 0.5), 0.09)
    corner = nb.mr(nb.math("ADD", nb.math("ADD", nb.math("SUBTRACT", y, 0.46), nb.math("SUBTRACT", z, Z0 + H - 0.16)), rag), 0.0, 0.006)
    peel = nb.math("MAXIMUM", nb.math("MAXIMUM", torn, corner), nb.math("MULTIPLY", nb.edge(0.012, 0.05, 0.35), nb.mr(nb.noise(20.0, 5, 0.6), 0.45, 0.6)))
    col = nb.mix(peel, col, srgb(0x4A4743))
    scr = nb.mr(nb.noise(1.0, 2, 0.5, vec=nb.stretch(60.0, 2.0, 90.0)), 0.72, 0.75, 0, 0.6)
    col = nb.mix(scr, col, srgb(0x77736A))
    # Rain grime running down from the top edge.
    run = nb.mr(nb.noise(1.0, 4, 0.6, vec=nb.stretch(1.0, 38.0, 1.1)), 0.48, 0.72)
    run = nb.math("MULTIPLY", run, nb.mr(z, Z0 + H - 0.65, Z0 + H - 0.04, 0.0, 0.85))
    col = nb.mix(run, col, srgb(0x5C5449))
    # Dents: dark pressed centres with a lighter stretched rim.
    dent = nb.noise(7.0, 2, 0.4, w=7.0)
    col = nb.mix(nb.mr(dent, 0.70, 0.735, 0, 0.5), col, srgb(0xFFFFFF))
    col = nb.mix(nb.mr(dent, 0.735, 0.77, 0, 0.85), col, srgb(0x3E3B37))
    # Gouges: long cuts at two angles down to the plywood (dark, neutral).
    gy = nb.math("ADD", y, nb.math("MULTIPLY", z, 0.6))
    g1 = nb.mr(nb.noise(1.0, 2, 0.3, vec=nb.vec(x, nb.math("MULTIPLY", gy, 1.5), nb.math("MULTIPLY", nb.math("SUBTRACT", z, nb.math("MULTIPLY", y, 0.6)), 70.0))), 0.77, 0.79)
    g2 = nb.mr(nb.noise(1.0, 2, 0.3, vec=nb.vec(x, nb.math("MULTIPLY", y, 80.0), nb.math("MULTIPLY", z, 2.0)), w=5.0), 0.775, 0.79)
    col = nb.mix(nb.math("MAXIMUM", g1, g2), col, srgb(0x2F2A24))
    # More peeled corners (bottom left, top left), each with a ragged edge.
    for cy, cz, sy, sz, k in ((-0.54, Z0 + 0.07, 1, -1, 0.07), (-0.54, Z0 + H - 0.07, 1, 1, 0.05)):
        e = nb.math("ADD", nb.math("ADD", nb.math("MULTIPLY", nb.math("SUBTRACT", cy, y), -sy), nb.math("MULTIPLY", nb.math("SUBTRACT", z, cz), -sz)), rag)
        col = nb.mix(nb.mr(e, k, k - 0.006), col, srgb(0x4A4743))
    nb.emit(nb.ao_mul(col, 0.12, 0.6))
    finish(obj, "creation_board", {"Board": (1024, 1024), "Accent": (512, 512)}, report)


def prop_tape_post(report):
    """Delineator post on a rubber base, 100 cm tall; the tape clips into the head slot at 90 cm (on +X/-X)."""
    reset()
    parts = []
    base = box("base", (0.34, 0.34, 0.05), (0, 0, 0.025), pid=0)
    for v in base.data.vertices:
        if v.co.z > 0.03:
            v.co.x *= 0.8
            v.co.y *= 0.8
    bevel(base, 0.012, 2, 30)
    apply_mods(base)
    parts.append(base)
    # Moulded grip ribs on the base.
    for k in range(4):
        a = math.pi / 2 * k
        r = box("rib", (0.10, 0.025, 0.012), (0.10 * math.cos(a), 0.10 * math.sin(a), 0.052), pid=0, rot=Matrix.Rotation(a, 3, "Z"))
        bevel(r, 0.004, 1, 30)
        parts.append(r)
    parts.append(cyl("collar", 0.065, 0.055, 0.05, 20, (0, 0, 0.045), pid=0))
    post = cyl("post", 0.042, 0.034, 0.90, 18, (0, 0, 0.08), pid=1)
    # Bands as their own ring faces (pid 2) by splitting the post.
    parts.append(post)
    for z0, z1 in ((0.62, 0.72), (0.78, 0.86)):
        r0 = 0.042 - (0.008) * (z0 - 0.08) / 0.90
        r1 = 0.042 - (0.008) * (z1 - 0.08) / 0.90
        parts.append(cyl("band", r0 + 0.0015, r1 + 0.0015, z1 - z0, 18, (0, 0, z0), pid=2, caps=False))
    head = cyl("head", 0.036, 0.03, 0.06, 18, (0, 0, 0.94), pid=3)
    bevel(head, 0.008, 2, 30)
    apply_mods(head)
    parts.append(head)
    # The tape clip: a small black clamp each side at 90 cm.
    for x in (-1, 1):
        c = box("clip", (0.03, 0.03, 0.05), (x * 0.042, 0, 0.90), pid=3)
        bevel(c, 0.005, 1, 30)
        parts.append(c)
    obj = join(parts, "creation_tape_post")
    make_slots(obj, ["TapePost"])
    origin_bottom_centre(obj)
    nb = NB(bpy.data.materials["TapePost"])
    rubber = nb.mix(nb.mr(nb.noise(35.0, 6, 0.7), 0.4, 0.7), srgb(0x1E1E1D), srgb(0x2F2E2B))
    rubber = nb.mix(nb.math("MULTIPLY", nb.mr(nb.normal_z(), 0.5, 0.95), nb.mr(nb.noise(9.0, 6, 0.6), 0.4, 0.75, 0, 0.6)), rubber, srgb(0x6E675C))
    orange = nb.mottle(srgb(0xE0561C), 0.08, 12.0)
    orange = nb.mix(nb.mr(nb.noise(1.2, 3, 0.5), 0.3, 0.7, 0, 0.35), orange, srgb(0xD7884F))
    orange = nb.streaks(orange, 0x7C4A2F, 0.3, 30.0)
    orange = nb.grime_base(orange, 0.35, 0x4A3E31, 0.75)
    white = nb.mix(nb.mr(nb.voronoi_edge(300.0), 0.0, 0.08), srgb(0xBDBDB6), srgb(0xF0F0EA))
    white = nb.streaks(white, 0x8F897C, 0.35, 30.0)
    scr = nb.mr(nb.noise(1.0, 2, 0.5, vec=nb.stretch(90.0, 90.0, 3.0)), 0.75, 0.77, 0, 0.6)
    white = nb.mix(scr, white, srgb(0x7C766A))
    black = nb.mottle(srgb(0x202020), 0.2, 25.0)
    col = rubber
    for k, c in ((1, orange), (2, white), (3, black)):
        col = nb.mix(nb.is_pid(k), col, c)
    nb.emit(nb.ao_mul(col, 0.15, 0.4))
    finish(obj, "creation_tape_post", {"TapePost": (512, 512)}, report)


def strip_uv(obj, length, around):
    """UV for a strip/tube along +X: u = x / length (1 per metre), v from `around(v_co, normal)` in 0..1."""
    me = obj.data
    uv = me.uv_layers.new(name="UVMap") if not me.uv_layers else me.uv_layers[0]
    for poly in me.polygons:
        for li in poly.loop_indices:
            v = me.vertices[me.loops[li].vertex_index]
            uv.data[li].uv = (v.co.x / length, around(v.co, poly))


def prop_tape_strip(report):
    """Hazard tape, 1 m along +X from the origin, 7.5 cm tall, centred on z = 0 (hang it at the posts' 90 cm clips)."""
    reset()
    bm = bmesh.new()
    n = 16
    H, T = 0.09, 0.0012
    rows = []
    for i in range(n + 1):
        x = i / n
        tw = math.radians(9.0) * math.sin(2 * math.pi * x)  # gentle twist, zero at both ends so it repeats
        c, s = math.cos(tw), math.sin(tw)
        ring = []
        for (yy, zz) in ((-T / 2, -H / 2), (-T / 2, H / 2), (T / 2, H / 2), (T / 2, -H / 2)):
            ring.append(bm.verts.new((x, yy * c - zz * s, yy * s + zz * c)))
        rows.append(ring)
    for i in range(n):
        for j in range(4):
            bm.faces.new((rows[i][j], rows[i + 1][j], rows[i + 1][(j + 1) % 4], rows[i][(j + 1) % 4]))
    obj = obj_from_bm("creation_tape_strip", bm)
    make_slots(obj, ["Tape"])

    def around(co, poly):
        return min(max((co.z + H / 2) / H, 0.0), 1.0) if abs(poly.normal.z) < 0.7 else 0.5
    strip_uv(obj, 1.0, around)
    # Painted directly in numpy (exact, repeating stripes): 1024 x 128 for 1 m x 7.5 cm.
    w, h = 1024, 128
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float64)
    xm = xx / w * 1.0
    zm = yy / h * H
    ph = np.mod((xm + zm) / 0.1, 1.0)
    stripe = np.clip((np.abs(ph - 0.5) - 0.25) / 0.01 + 0.5, 0, 1)  # 1 = black
    yel = np.array(srgb(0xF0BE0A))
    blk = np.array(srgb(0x191817))
    col = yel[None, None] * (1 - stripe[..., None]) + blk[None, None] * stripe[..., None]
    crease = tnoise(h, w, 2, 0.6, 41)
    col *= (0.82 + 0.3 * crease)[..., None]
    dirt = tnoise(h, w, 8, 30, 42)
    col = col * (1 - 0.35 * np.clip((dirt - 0.6) / 0.3, 0, 1))[..., None] + np.array(srgb(0x6A5F4C)) * 0.35 * np.clip((dirt - 0.6) / 0.3, 0, 1)[..., None]
    edge = np.minimum(yy, h - 1 - yy) / h
    col *= (0.78 + 0.22 * np.clip(edge / 0.06, 0, 1))[..., None]
    speck = tnoise(h, w, 0.7, 0.7, 43)
    col = np.where((speck > 0.83)[..., None], col * 0.55, col)
    path = write_png("creation_tape_strip_Tape", col)
    tris = tri_count(obj)
    export_prop(obj, "creation_tape_strip", {"Tape": path})
    report.append({"id": "creation_tape_strip", "tris": tris, "min_cm": [0, -0.6, -H * 50], "max_cm": [100, 0.6, H * 50], "slots": {"Tape": [w, h]}})


def write_png(name, lin):
    """Writes a linear float image as an sRGB PNG next to the script."""
    h, w = lin.shape[:2]
    img = bpy.data.images.new(name, w, h, alpha=False, float_buffer=True)
    px = np.ones((h, w, 4), np.float32)
    px[..., :3] = np.clip(lin, 0, 1)
    img.pixels.foreach_set(px[::-1].ravel())
    p = os.path.join(HERE, name + ".png")
    img.filepath_raw = p
    img.file_format = "PNG"
    sc = bpy.context.scene
    sc.view_settings.view_transform = "Standard"
    img.save_render(p, scene=sc)
    return p


def prop_rope(report):
    """Taut rope, 1 m along +X from the origin, 2.6 cm thick, centred on its axis."""
    reset()
    r = 0.013
    sides = 8
    bm = bmesh.new()
    rings = []
    for i in range(3):
        x = i / 2
        rings.append([bm.verts.new((x, r * math.cos(2 * math.pi * j / sides), r * math.sin(2 * math.pi * j / sides))) for j in range(sides)])
    for i in range(2):
        for j in range(sides):
            bm.faces.new((rings[i][j], rings[i + 1][j], rings[i + 1][(j + 1) % sides], rings[i][(j + 1) % sides]))
    obj = obj_from_bm("creation_rope", bm)
    make_slots(obj, ["Rope"])
    # u along the rope, v around it (seam at the bottom); a duplicate seam column keeps v continuous.
    me = obj.data
    uv = me.uv_layers.new(name="UVMap")
    for poly in me.polygons:
        js = []
        for li in poly.loop_indices:
            v = me.vertices[me.loops[li].vertex_index]
            js.append((li, v.co.x, (math.atan2(v.co.z, v.co.y) / (2 * math.pi)) % 1.0))
        vs = [j[2] for j in js]
        if max(vs) - min(vs) > 0.5:
            js = [(li, x, v + 1.0 if v < 0.5 else v) for li, x, v in js]
        for li, x, v in js:
            uv.data[li].uv = (x, v)
    w, h = 512, 128
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float64)
    u = xx / w
    v = yy / h
    lay = 1.0 / 16.0  # one strand lay per 6.25 cm, repeats exactly per metre
    t = np.mod(3 * v + u / lay, 1.0)
    strand = np.sin(t * math.pi) ** 0.6
    fib = tnoise(h, w, 0.6, 3, 51)
    tw = np.mod(v * 24 + u / lay * 8, 1.0)
    base = np.array(srgb(0xB59C69))
    dark = np.array(srgb(0x5B4A30))
    col = dark[None, None] + (base - dark)[None, None] * (0.25 + 0.75 * strand)[..., None]
    col *= (0.85 + 0.25 * fib)[..., None]
    col *= (0.9 + 0.1 * np.sin(tw * 2 * math.pi))[..., None]
    grime = tnoise(h, w, 6, 40, 52)
    col = col * (1 - 0.3 * np.clip((grime - 0.55) / 0.3, 0, 1))[..., None]
    path = write_png("creation_rope_Rope", col)
    tris = tri_count(obj)
    shade(obj, 80)
    export_prop(obj, "creation_rope", {"Rope": path})
    report.append({"id": "creation_rope", "tris": tris, "min_cm": [0, -1.3, -1.3], "max_cm": [100, 1.3, 1.3], "slots": {"Rope": [w, h]}})


def prop_stake(report):
    """Stake: a bamboo pole set in a concrete-filled tyre, a small cloth pennant on top (BannerCloth, tinted per owner).

    The rope lashing at 100 cm is where the link line attaches. Pennant flies toward -X (forward +X is the pole's front).
    """
    reset()
    weave = tile_weave()
    parts = []
    # Tyre lying flat: outer radius 0.29, section 0.085 x 0.10.
    tyre = torus("tyre", 0.215, 0.075, 40, 12, (0, 0, 0.085), pid=0, squash=1.15)
    for v in tyre.data.vertices:
        v.co.z = max(v.co.z, 0.0)
    parts.append(tyre)
    conc = cyl("concrete", 0.19, 0.2, 0.135, 32, (0, 0, 0.0), pid=1)
    # Dome the concrete slightly and roughen it.
    for v in conc.data.vertices:
        if v.co.z > 0.1:
            v.co.z += 0.008 * (1 - (v.co.x ** 2 + v.co.y ** 2) / 0.04)
    parts.append(conc)
    # Bamboo pole with nodes, slight lean.
    lean = Matrix.Rotation(math.radians(2.5), 4, "X")
    pole_parts = []
    z = 0.10
    r_base, r_top, top = 0.028, 0.022, 2.0
    seg = 0.33
    while z < top - 0.02:
        z1 = min(z + seg, top)
        ra = r_base + (r_top - r_base) * (z - 0.1) / (top - 0.1)
        rb = r_base + (r_top - r_base) * (z1 - 0.1) / (top - 0.1)
        pole_parts.append(cyl("cane", ra, rb, z1 - z, 12, (0, 0, z), pid=2))
        pole_parts.append(torus("node", rb, 0.0035, 12, 6, (0, 0, z1), pid=3))
        z = z1
        seg *= 0.97
    pole_parts.append(cyl("tip", r_top * 0.95, r_top * 0.9, 0.012, 12, (0, 0, top), pid=3))
    # Rope lashing at 100 cm: three turns and a knot.
    for k in range(3):
        pole_parts.append(torus("lash", 0.03, 0.0065, 16, 6, (0, 0, 0.98 + k * 0.014), pid=4))
    knot = box("knot", (0.03, 0.025, 0.03), (0.032, 0, 1.0), pid=4)
    bevel(knot, 0.01, 3, 20)
    pole_parts.append(knot)
    # Pennant: 46 cm triangle hanging off the top, rippled, 3 mm thick; tied at two points.
    bm = bmesh.new()
    L, Hh, nx, ny = 0.60, 0.38, 16, 6
    grid = []
    for i in range(nx + 1):
        u = i / nx
        row = []
        for j in range(ny + 1):
            vv = j / ny
            span = Hh * (1 - u * 0.92)
            zz = top - 0.04 - Hh / 2 + (vv - 0.5) * span - u * 0.06
            yy = 0.035 * math.sin(u * 3.2 * math.pi + 0.6) * u + 0.01 * math.sin(vv * math.pi * 2 + u * 5)
            row.append(bm.verts.new((-0.025 - u * L, yy, zz)))
        grid.append(row)
    for i in range(nx):
        for j in range(ny):
            bm.faces.new((grid[i][j], grid[i + 1][j], grid[i + 1][j + 1], grid[i][j + 1]))
    flag = obj_from_bm("pennant", bm, pid=9)
    sol = flag.modifiers.new("sol", "SOLIDIFY")
    sol.thickness = 0.003
    sol.offset = 0
    apply_mods(flag)
    for zt in (top - 0.04 - Hh / 2 + 0.16, top - 0.04 - Hh / 2 - 0.16):
        pole_parts.append(torus("tie", 0.026, 0.004, 12, 5, (0, 0, zt), pid=4))
    for p in pole_parts + [flag]:
        apply_mods(p)
        p.data.transform(lean)
    parts += pole_parts + [flag]
    # A few concrete crumbs around the tyre.
    rng = np.random.default_rng(7)
    for k in range(5):
        a = rng.uniform(0, 2 * math.pi)
        d = rng.uniform(0.31, 0.38)
        s = rng.uniform(0.025, 0.045)
        c = box("crumb", (s, s * 0.8, s * 0.6), (d * math.cos(a), d * math.sin(a), s * 0.25), pid=1,
                rot=Matrix.Rotation(rng.uniform(0, 3), 3, "Z") @ Matrix.Rotation(rng.uniform(-0.4, 0.4), 3, "X"))
        bevel(c, s * 0.2, 1, 30)
        parts.append(c)
    obj = join(parts, "creation_stake")
    for v in obj.data.vertices:
        v.co.z = max(v.co.z, 0.0)
    make_slots(obj, ["Stake", "BannerCloth"])
    assign_by_pid(obj)
    # Origin: the pole's foot (the tyre's centre on the ground).

    nb = NB(bpy.data.materials["Stake"])
    x, y, z = nb.xyz()
    rubber = nb.mix(nb.mr(nb.noise(30.0, 6, 0.7), 0.4, 0.7), srgb(0x1C1C1B), srgb(0x2C2B29))
    tread = nb.mr(nb.math("SINE", nb.math("MULTIPLY", nb.math("ARCTAN2", y, x), 30.0)), 0.6, 0.9, 0, 0.3)
    rubber = nb.mix(nb.math("MULTIPLY", tread, nb.mr(nb.normal_z(), 0.2, -0.2)), rubber, srgb(0x0E0E0E))
    rubber = nb.mix(nb.math("MULTIPLY", nb.mr(nb.normal_z(), 0.3, 0.95), nb.mr(nb.noise(8.0, 6, 0.6), 0.4, 0.75, 0, 0.7)), rubber, srgb(0x77705F))
    conc = nb.mix(nb.mr(nb.noise(22.0, 8, 0.7), 0.35, 0.7), srgb(0x55524C), srgb(0x7D7970))
    conc = nb.mix(nb.mr(nb.noise(4.0, 6, 0.6), 0.45, 0.7, 0, 0.6), conc, srgb(0x4A4236))
    crack = nb.mr(nb.voronoi_edge(7.0), 0.0, 0.012, 1.0, 0.0)
    crack = nb.math("MULTIPLY", crack, nb.mr(nb.noise(4.0, 3, 0.5), 0.45, 0.55))
    conc = nb.mix(nb.math("MULTIPLY", crack, 0.8), conc, srgb(0x2E2B27))
    conc = nb.specks(conc, 0x4B4740, 90.0, 0.7, 0.6)
    # Bamboo: pale weathered cane, darker toward the nodes, long fibres, dirt at the foot.
    zl = nb.math("FRACT", nb.math("MULTIPLY", z, 1.0 / 0.33))
    cane = nb.mix(nb.mr(nb.noise(1.0, 3, 0.5, vec=nb.stretch(60.0, 60.0, 1.5)), 0.3, 0.75, 0, 0.5), srgb(0xC2B07E), srgb(0x9E8A5A))
    cane = nb.mix(nb.mr(nb.noise(1.0, 2, 0.5, vec=nb.stretch(200.0, 200.0, 4.0)), 0.6, 0.8, 0, 0.35), cane, srgb(0x7E6E4C))
    cane = nb.mix(nb.mr(nb.noise(1.5, 4, 0.6), 0.5, 0.8, 0, 0.5), cane, srgb(0x8F8A78))
    cane = nb.grime_base(cane, 0.5, 0x5B4B36, 0.7)
    node = nb.mix(nb.mr(nb.noise(50.0, 4, 0.6), 0.3, 0.7), srgb(0x6F5C3A), srgb(0x8B7650))
    rope = nb.mix(nb.mr(nb.noise(1.0, 2, 0.5, vec=nb.stretch(120.0, 120.0, 300.0)), 0.3, 0.7), srgb(0x6A5636), srgb(0xB59C69))
    col = rubber
    for k, c in ((1, conc), (2, cane), (3, node), (4, rope)):
        col = nb.mix(nb.is_pid(k), col, c)
    nb.emit(nb.ao_mul(col, 0.18, 0.38))
    nb = NB(bpy.data.materials["BannerCloth"])
    wv = nb.tile(weave, 1.0 / 0.025, chan=0)
    cloth = nb.mix(nb.mr(wv, 0.0, 1.0, 0, 0.18), srgb(0xF1EFE9), srgb(0xBDB8AC))
    cloth = nb.mottle(cloth, 0.06, 9.0)
    stain = nb.mr(nb.noise(5.0, 6, 0.65), 0.62, 0.8, 0, 0.22)
    cloth = nb.mix(stain, cloth, srgb(0x9C927E))
    fray = nb.math("MULTIPLY", nb.mr(nb.math("ABSOLUTE", x), 0.3, 0.5), nb.mr(nb.noise(30.0, 4, 0.6), 0.4, 0.6, 0, 0.5))
    cloth = nb.mix(fray, cloth, srgb(0x857B68))
    nb.emit(nb.ao_mul(cloth, 0.06, 0.6))
    finish(obj, "creation_stake", {"Stake": (1024, 1024), "BannerCloth": (256, 256)}, report)


# Wall-slam debris: (seed, length, width, thickness in metres, hull points). A concrete flake knocked off a wall's face,
# its one flat side the old weathered face, the rest fresh fracture.
CHIPS = {
    "creation_chip_a": (101, 0.046, 0.034, 0.016, 16),
    "creation_chip_b": (202, 0.036, 0.030, 0.020, 14),
    "creation_chip_c": (303, 0.028, 0.021, 0.011, 12),
    "creation_chip_d": (404, 0.055, 0.024, 0.015, 14),
}


def prop_chip(report, prop_id):
    """A stone chip: a low-poly convex hull of jittered points, cut flat on +Z (the wall's weathered face)."""
    reset()
    seed, L, W, T, n = CHIPS[prop_id]
    rng = np.random.default_rng(seed)
    bm = bmesh.new()
    for k in range(n):
        a = rng.uniform(0, 2 * math.pi)
        e = rng.uniform(-1.0, 1.0)
        rr = math.sqrt(max(0.0, 1 - e * e)) * rng.uniform(0.75, 1.0)
        bm.verts.new((0.5 * L * rr * math.cos(a), 0.5 * W * rr * math.sin(a), 0.5 * T * e * rng.uniform(0.7, 1.0)))
    # The weathered face: a few points on one tilted plane near the top, so the hull keeps a broad flat facet there.
    tilt = rng.uniform(-0.15, 0.15)
    for k in range(4):
        a = 2 * math.pi * k / 4 + rng.uniform(-0.4, 0.4)
        x, y = 0.42 * L * math.cos(a), 0.42 * W * math.sin(a)
        bm.verts.new((x, y, 0.5 * T + tilt * x))
    hull = bmesh.ops.convex_hull(bm, input=bm.verts[:], use_existing_faces=False)
    bmesh.ops.delete(bm, geom=list({g for g in hull["geom_interior"] + hull["geom_unused"] if isinstance(g, bmesh.types.BMVert)}), context="VERTS")
    bmesh.ops.remove_doubles(bm, verts=bm.verts[:], dist=0.0008)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
    bmesh.ops.triangulate(bm, faces=bm.faces[:])
    # The broad facets facing up (the old wall face) are pid 1, fracture pid 0.
    pids = []
    for f in bm.faces:
        pids.append(1.0 if f.normal.z > 0.8 else 0.0)
    obj = obj_from_bm(prop_id, bm)
    obj.data.attributes["pid"].data.foreach_set("value", pids)
    # Bake lifted clear of the bake ground, then centre on the bounding box.
    obj.data.transform(Matrix.Translation((0, 0, 0.2)))
    make_slots(obj, ["Chip"])
    shade(obj, 20)
    uv_per_slot(obj, margin=0.02)
    tone = (0x8E8B84, 0x9A968D, 0x84817A, 0x928E86)[seed // 101 - 1]
    nb = NB(bpy.data.materials["Chip"])
    fresh = nb.mix(nb.mr(nb.noise(120.0, 6, 0.7), 0.35, 0.7), srgb(tone), srgb(0xB3AEA3))
    fresh = nb.specks(fresh, 0x5E5A53, 260.0, 0.7, 0.7)
    fresh = nb.specks(fresh, 0xC9C3B5, 340.0, 0.74, 0.5)
    old = nb.mix(nb.mr(nb.noise(60.0, 6, 0.65), 0.3, 0.75), srgb(0x6B6862), srgb(0x7E7A72))
    old = nb.mix(nb.mr(nb.noise(25.0, 4, 0.6), 0.55, 0.75, 0, 0.6), old, srgb(0x55514A))
    col = nb.mix(nb.is_pid(1), fresh, old)
    col = nb.mix(nb.edge(0.002, 0.02, 0.3), col, srgb(0xC4BFB3))
    nb.emit(nb.ao_mul(col, 0.01, 0.7))
    paths = bake(obj, prop_id, {"Chip": (128, 128)})
    co = np.array([v.co[:] for v in obj.data.vertices])
    lo, hi = co.min(0), co.max(0)
    obj.data.transform(Matrix.Translation(Vector(-(lo + hi) / 2)))
    co = np.array([v.co[:] for v in obj.data.vertices])
    lo, hi = co.min(0), co.max(0)
    tris = tri_count(obj)
    export_prop(obj, prop_id, paths)
    report.append({"id": prop_id, "tris": tris, "min_cm": [round(x * 100, 1) for x in lo], "max_cm": [round(x * 100, 1) for x in hi],
                   "slots": {"Chip": [128, 128]}})


PROPS = {
    "creation_barrier": prop_barrier,
    "creation_trap_armed": lambda r: prop_trap(r, False),
    "creation_trap_sprung": lambda r: prop_trap(r, True),
    "creation_board": prop_board,
    "creation_tape_post": prop_tape_post,
    "creation_tape_strip": prop_tape_strip,
    "creation_stake": prop_stake,
    "creation_rope": prop_rope,
}
PROPS.update({chip: (lambda r, chip=chip: prop_chip(r, chip)) for chip in CHIPS})


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    only = None
    global WORK
    for i, a in enumerate(argv):
        if a == "--only":
            only = set(argv[i + 1].split(","))
        if a == "--work":
            WORK = argv[i + 1]
    import json
    report = []
    for pid, fn in PROPS.items():
        if only and pid not in only:
            continue
        fn(report)
        print("LD_CREATION_PROP", json.dumps(report[-1]))
    os.makedirs(WORK, exist_ok=True)
    rp = os.path.join(WORK, "report_" + ("_".join(sorted(only)) if only else "all") + ".json")
    with open(rp, "w", encoding="utf-8", newline="\n") as f:
        json.dump(report, f, indent=1)


if __name__ == "__main__":
    main()
