"""Deterministic preprocessing of the Phase 5A Sketchfab props (CC BY 4.0) for the Demo art importer.

Run headless (no UI, no AI): Blender reads each original glb, applies the per-slot edits below and writes a glTF
(.gltf + .bin + one .jpg base-colour image per material) that LDDemoArtImport reads:

  blender -b --factory-startup -P SourceData/ThirdParty/Blender/p5a_props.py -- [--only SLOT,...] [--preview DIR] [--report FILE]

  tracked originals   Content/ThirdParty/CCBY/SketchfabP5A/<slot>.glb               (unchanged, Git LFS)
  tracked outputs     SourceData/Art/SketchfabP5A/<prop id>.gltf|.bin|_*.jpg        (listed in art_assets.json)
  NoAI originals      Content/ThirdParty/Fab/SketchfabP5A_NoAI/Source/<slot>.glb    (local only, $LD_THIRDPARTY_ROOT)
  NoAI outputs        Content/ThirdParty/Fab/SketchfabP5A_NoAI/Processed/SM_P5A_*.gltf (local only)

Units: the glTF is in metres (Unreal imports it as centimetres). Blender +X becomes Unreal +X, Blender -Y Unreal +Y,
+Z stays up. Ground props stand with their bounding-box bottom centre on the origin; projectiles are centred on it.
NoAI slots (ai_input forbidden) are processed by object/material names and bounding-box numbers only: their textures
are re-encoded as JPEG without edits, never rendered or printed, and --preview skips them.
"""

import bpy
import hashlib
import json
import math
import os
import sys

import numpy as np
from mathutils import Matrix, Vector

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
CCBY_DIR = os.path.join(ROOT, "Content", "ThirdParty", "CCBY", "SketchfabP5A")
TRACKED_OUT = os.path.join(ROOT, "SourceData", "Art", "SketchfabP5A")
NOAI_DIR = os.path.join(ROOT, "Content", "ThirdParty", "Fab", "SketchfabP5A_NoAI")

# Original archive hashes from the Sketchfab download manifest.
SOURCE_SHA256 = {
    "01_emblem_spraycan": "f5cfa7f78fb825d6a7fe02a41f32a3046582974b75ce294bef39640556b41dc1",
    "02_gate_turnstile": "952cbf84911f1d77cf035346cf4f86b940b72bfbc71d93799223a5952210bd52",
    "03_airdrop_delivery_bag": "bdf3bfae0c1245a02e439d7b0a369b6ed8f6615ee446cbf819b02e39f7206bb2",
    "04a_locker_smart": "9808edd9103caa37ce1a612491696fd288ff0cf1c13a8358310e98173b204a85",
    "04b_cold_locker_iron": "f347c6d93459229d55b2153d928909679085b01cd91f0357d2b15ba0f5cbdd1b",
    "05a_escort_hardcase": "11e6b706e1958599b1555057cf9737c9bc3296e8fb9fdd615843c073e2be5b46",
    "05b_escort_pos_dock": "be46f78bcb046f3b13347f40e9c609fef2f3a9d19eac6a922507e8bd25bc6a0b",
    "06_miniflag_banner": "3ec75ea1f2871448c6ba18eb3851a0df837c1cef6662149661fb3ade80231edb",
    "07_arena_fence_banner": "57a25350c15090c4b0d58a1921d2ee3135b3a52d55d1ba1338104cc25980a62b",
    "08_rest_dummy_wingchun": "9f2a63323bae6ee484a607b296cf67c5f2de6192797d65ea8997ebbe66399b9e",
    "09_basketball_light": "5e5bd521b20c99237ca7a161edb2f06a879c7c94f631117eeae3f5fb9b5914ac",
    "10a_tether_caution_tape": "156d88b5f91fe3fb22dd78d311724f25eb3bd2301ab1c5aa76e4301dbf1472f8",
    "10b_thrown_dirty_sock": "5ac246ad89ad33b97ab587c7ff9cf3c4a92b0418d417be838170055c879b1c1b",
    "10b_thrown_thermos": "1be255f3b62b1d7fa38e57a72cd98bf681e84a66f273b3f34264e65d64c88c66",
    "10b_thrown_boba_tea": "1b5367f9ed7982d591dc1145de4703f816f7e145a4e2f5dc45bb6580ef940e33",
    "10b_thrown_plastic_stool": "f508738154e267ada10ef8ff57a15bf3b04e0ebfa8b7cf442f0b1003a36293a0",
    "10b_thrown_chalk": "1e33d9560f072d5e0b10ffd7343c95443722f2e24883196cba168e246c688167",
}
NOAI = {"09_basketball_light", "10a_tether_caution_tape"}

HAZARD_YELLOW = (1.0, 0.78, 0.0)
HAZARD_BLACK = (0.05, 0.05, 0.05)
LIVERY = (1.0, 0.52, 0.04)        # Fogport delivery orange
LIVERY_ACCENT = (0.0, 0.62, 0.66)  # Fogport teal


# ---------------------------------------------------------------- texture edits (top-left pixel coordinates)

def _clip_rect(img, rect):
    h, w = img.shape[:2]
    x0, y0, x1, y1 = rect
    return max(0, x0), max(0, y0), min(w, x1), min(h, y1)


def fill_ring(rect):
    """Fills a rectangle with the per-channel median of the 2 px ring around it (erases a mark on a flat panel)."""
    def edit(img, ctx):
        x0, y0, x1, y1 = _clip_rect(img, rect)
        X0, Y0, X1, Y1 = _clip_rect(img, (x0 - 2, y0 - 2, x1 + 2, y1 + 2))
        ring = np.ones((Y1 - Y0, X1 - X0), bool)
        ring[y0 - Y0:y1 - Y0, x0 - X0:x1 - X0] = False
        colour = np.median(img[Y0:Y1, X0:X1][ring], axis=0)
        img[y0:y1, x0:x1] = colour
    return edit


def fill_sample(rect, point):
    """Fills a rectangle with the median colour of the 3 x 3 pixels around a sample point."""
    def edit(img, ctx):
        x0, y0, x1, y1 = _clip_rect(img, rect)
        px, py = point
        colour = np.median(img[py - 1:py + 2, px - 1:px + 2].reshape(-1, img.shape[2]), axis=0)
        img[y0:y1, x0:x1] = colour
    return edit


def patch(rect, dy):
    """Copies the same-size block dy rows away over the rectangle (brushed metal streaks continue)."""
    def edit(img, ctx):
        x0, y0, x1, y1 = rect
        img[y0:y1, x0:x1] = img[y0 + dy:y1 + dy, x0:x1].copy()
    return edit


def _luma(img):
    return img[..., 0] * 0.2126 + img[..., 1] * 0.7152 + img[..., 2] * 0.0722


def gold():
    """Maps the whole image onto a dark-to-bright gold ramp by luminance (gold-chrome emblem can)."""
    def edit(img, ctx):
        t = 0.45 + 0.55 * np.clip(_luma(img), 0.0, 1.0) ** 0.6
        dark, bright = np.array((0.30, 0.17, 0.03)), np.array((1.0, 0.86, 0.42))
        img[..., :3] = dark + (bright - dark) * t[..., None]
    return edit


def recolour_red(colour):
    """Turns the red bag panels into the delivery livery, keeping their shading relative to the red median."""
    def edit(img, ctx):
        r, g, b = img[..., 0], img[..., 1], img[..., 2]
        mask = (r > 0.25) & (r > 1.6 * g) & (r > 1.6 * b)
        ref = np.median(r[mask])
        shade = np.clip(r[mask] / ref, 0.4, 1.3)[:, None]
        img[mask, :3] = np.clip(np.array(colour) * shade, 0.0, 1.0)
    return edit


def fog_emblem(centre, radius):
    """A white disc with three teal fog waves: the Fogport delivery mark, drawn analytically."""
    def edit(img, ctx):
        cx, cy = centre
        h, w = img.shape[:2]
        ys, xs = np.mgrid[0:h, 0:w]
        dx, dy = xs - cx, ys - cy
        disc = dx * dx + dy * dy <= radius * radius
        img[disc, :3] = (0.97, 0.97, 0.95)
        inner = dx * dx + dy * dy <= (radius * 0.8) ** 2
        for offset in (-0.36, 0.0, 0.36):
            wave = np.abs(dy - offset * radius - 0.12 * radius * np.sin(dx * 2 * math.pi / (radius * 0.9))) < radius * 0.1
            img[inner & wave, :3] = LIVERY_ACCENT
    return edit


def hazard(mask, period, phase=0.0):
    """Diagonal yellow/black hazard stripes where mask is set, modulated by the original shading."""
    h, w = mask.shape
    ys, xs = np.mgrid[0:h, 0:w]
    band = (((xs + ys) / period + phase) % 1.0) < 0.5
    return band


def stripes_on_rects(rects, period):
    def edit(img, ctx):
        mask = np.zeros(img.shape[:2], bool)
        for rect in rects:
            x0, y0, x1, y1 = _clip_rect(img, rect)
            mask[y0:y1, x0:x1] = True
        _paint_hazard(img, mask, period)
    return edit


def stripes_on_faces(predicate, period):
    def edit(img, ctx):
        _paint_hazard(img, ctx.uv_mask(predicate, img.shape[1], img.shape[0]), period)
    return edit


def _paint_hazard(img, mask, period):
    if not mask.any():
        raise RuntimeError("hazard stripes found no pixels to paint")
    band = hazard(mask, period)
    lum = _luma(img)
    shade = np.clip(0.85 + 0.6 * (lum - np.median(lum[mask])), 0.6, 1.15)
    yellow = np.array(HAZARD_YELLOW)[None, None, :] * shade[..., None]
    black = np.array(HAZARD_BLACK)[None, None, :] * shade[..., None]
    out = np.where(band[..., None], yellow, black)
    img[mask, :3] = np.clip(out[mask], 0.0, 1.0)


def cloth(width, height):
    """A plain light cloth with soft vertical folds and a hem: base colour for the team-tinted banner slot."""
    ys, xs = np.mgrid[0:height, 0:width].astype(np.float64)
    folds = 0.90 + 0.06 * np.cos(xs / width * 2 * math.pi * 3) + 0.03 * np.cos(xs / width * 2 * math.pi * 7 + 1.3)
    hem = np.minimum(np.minimum(xs, width - 1 - xs), np.minimum(ys, height - 1 - ys)) < width * 0.03
    value = np.where(hem, folds * 0.86, folds)
    img = np.ones((height, width, 4))
    img[..., :3] = np.clip(value, 0.0, 1.0)[..., None]
    return img


# ---------------------------------------------------------------- per-slot specification

def _top_faces(poly, centre, normal, lo, hi):
    return normal.z > 0.95 and centre.z > lo.z + 0.9 * (hi.z - lo.z)


SLOTS = {
    "01_emblem_spraycan": dict(
        id="p5a_emblem_spraycan", drop=["Icosphere"], fit=("z", 0.48), origin="bottom",
        materials={"sprayCanMat": ("CanGold", (1.0, 0.25))}, edits={"sprayCanMat": [gold()]},
        note="Deleted the studio backdrop sphere (Icosphere); baked the armature pose into one static mesh; recoloured the "
             "label texture to a gold ramp by luminance (gold-chrome look; metallic 1 in the glTF); scaled to 48 cm tall; origin at "
             "the bottom centre."),
    "02_gate_turnstile": dict(
        id="p5a_gate_turnstile", fit=("scale", 0.01), origin="bottom",
        materials={"Catraca": ("TurnstileHead", None), "BaseGiratoria": ("TurnstileRotor", None), "Protecao": ("TurnstileRail", None)},
        note="Source stored metres as centimetres: scaled by 1/100 (about 106 cm tall) and floored to Z = 0, centred on its "
             "footprint; joined into one mesh; kept base-colour images only."),
    "03_airdrop_delivery_bag": dict(
        id="p5a_airdrop_bag", drop=["Icosphere"], fit=("x", 0.80), origin="bottom", turn=90.0,
        materials={"Magnit": ("BagShell", None), "BlackPlastic": ("BagTrim", None)},
        edits={"Magnit": [recolour_red(LIVERY), fill_sample((14, 456, 190, 604), (25, 598)), fill_ring((704, 231, 766, 288)),
                          fill_ring((659, 842, 719, 898)), fill_sample((140, 974, 200, 990), (125, 982)),
                          fog_emblem((102, 528), 50)]},
        note="Deleted the backdrop sphere (Icosphere); baked the armature pose; painted out the real Magnit logo and "
             "wordmark (front panel and both side marks) and a printed serial number, and recoloured the red shell to a Fogport orange delivery livery "
             "with a white-and-teal fog-wave mark; scaled to 80 cm wide; front panel turned onto +X; origin at the bottom centre."),
    "04a_locker_smart": dict(
        id="p5a_locker_smart", fit=("z", 2.10), origin="bottom", turn=90.0, decimate=3000, smooth_angle=35.0,
        materials={"tex_u1_v1": ("LockerScan", None)},
        edits={"tex_u1_v1": [fill_ring((125, 218, 212, 278)), fill_ring((130, 283, 208, 376)), fill_ring((254, 363, 318, 381)),
                             fill_sample((236, 393, 340, 440), (238, 395)), fill_ring((622, 366, 948, 468)),
                             fill_ring((95, 489, 360, 572))]},
        note="Joined the six scan pieces, merged their seams and decimated (collapse, UVs kept) from 478,332 to about 3,000 "
             "triangles; the unlit scan image became the base colour; painted out every Pick logo, wordmark, QR/social "
             "sign and phone number with the surrounding panel colour; scaled to 210 cm tall; locker doors turned onto +X; origin "
             "at the bottom centre."),
    "04b_cold_locker_iron": dict(
        id="p5a_cold_locker", fit=("z", 1.55), origin="bottom", turn=90.0, materials={"Lambert01": ("SafeIron", None)},
        note="Joined into one mesh; scaled from 5.16 m to 155 cm tall; door turned onto +X; origin at the bottom centre; base-colour image "
             "only."),
    "05a_escort_hardcase": dict(
        id="p5a_escort_case", fit=("x", 0.88), origin="bottom", turn=-90.0, materials={"Material_3": ("CaseShell", None)},
        edits={"Material_3": [fill_ring((630, 122, 690, 164)), fill_ring((314, 221, 376, 264)),
                              stripes_on_rects([(630, 122, 690, 164), (314, 221, 376, 264)], 10),
                              stripes_on_faces(_top_faces, 28)]},
        note="Painted out both Pelican label plates and laid black/yellow hazard stripes over them and over the lid top; "
             "scaled uniformly from 327.5 x 278.0 x 126.3 units to 88 cm long (about 88 x 75 x 34 cm) on the ground; handle "
             "side turned onto +X (the 88 cm length runs along Y); origin at the bottom centre."),
    "05b_escort_pos_dock": dict(
        id="p5a_escort_dock", keep=["Object_8"], fit=("z", 1.05), origin="bottom", turn=90.0,
        materials={"M_POS_Terminal": ("Terminal", None)},
        edits={"M_POS_Terminal": [fill_ring((529, 328, 547, 383)), fill_ring((564, 714, 584, 757)),
                                  fill_sample((796, 512, 809, 541), (802, 505)), fill_sample((1, 354, 8, 389), (3, 340)),
                                  fill_ring((26, 757, 70, 774))]},
        note="Kept only the POS counter body (drawer, keyboard and screens); removed the receipt printer, card reader and "
             "handheld scanner; painted out every brand mark on the terminal; scaled to 105 cm tall; cashier side (drawer "
             "and keyboard) turned onto +X; origin at the bottom centre."),
    "06_miniflag_banner": dict(
        id="p5a_miniflag_banner", drop=["Ad_Banner_glass_0"], fit=("z", 2.50), origin="bottom",
        materials={"adbanner": ("Frame", None), "material": ("BannerCloth", None)},
        replace_images={"material": ("cloth", 256, 512)},
        note="Deleted the dark glass panes; replaced the advertisement image (AD #1 text) with a plain light cloth image on "
             "its own white material slot BannerCloth, which the runtime tints per team; scaled to 250 cm tall; origin at "
             "the bottom centre."),
    "07_arena_fence_banner": dict(
        id="p5a_arena_fence", keep=["Body_J_Yellow_mCCBarrierYellow_0"], fit=("xz", (2.40, 1.15)), origin="bottom",
        materials={"mCCBarrierYellow": ("BarrierYellow", None)},
        note="Kept one barrier segment (the yellow one) and removed the second; scaled to 240 cm wide (along X) and 115 cm "
             "tall; origin at the bottom centre."),
    "08_rest_dummy_wingchun": dict(
        id="p5a_rest_dummy", fit=("z", 1.75), origin="bottom", turn=90.0, materials={"Standardmaterial": ("DummyWood", None)},
        note="Scaled from 143.2 units to 175 cm tall; arms turned onto +X; origin at the bottom centre; base-colour "
             "image only."),
    "09_basketball_light": dict(
        id="SM_P5A_Basketball", fit=("max", 0.24), origin="centre", materials={"wire_135110008": ("Ball", None)},
        note="NoAI: scaled from a 75.6 m diameter to 24 cm, centred on the origin; base-colour image re-encoded as JPEG, unedited."),
    "10a_tether_caution_tape": dict(
        id="SM_P5A_CautionTape", keep=["Caution_Material_0"], rotate_z=-90.0, fit=("x", 1.00), origin="centre",
        lay_flat=True, tile_u=True, materials={"Material": ("Tape", None)},
        note="NoAI: kept the single straight strip Caution_Material_0 of the 16; turned its length onto +X, scaled to a "
             "100 cm unit length centred on the origin (-50..+50 cm, the convention of the 100 cm engine cylinder the "
             "tether uses) and laid it flat (printed face up, 5.6 cm width across Y); checked that every face spans "
             "whole U repeats (4 per unit), so units tile end to end along X; UVs unchanged, image re-encoded as JPEG, unedited."),
    "10b_thrown_dirty_sock": dict(
        id="p5a_thrown_sock", rotate_z=-90.0, fit=("max", 0.42), origin="centre", materials={"01___Default": ("Sock", None)},
        note="Turned its length onto +X; scaled to 42 cm long; centred on the origin."),
    "10b_thrown_thermos": dict(
        id="p5a_thrown_thermos", fit=("max", 0.48), origin="centre", materials={"blinn1SG": ("Thermos", None)},
        edits={"blinn1SG": [patch((786, 384, 934, 458), -80)]},
        note="Painted out the ISLAND badge with the neighbouring brushed metal; scaled to 48 cm tall; centred on the origin."),
    "10b_thrown_boba_tea": dict(
        id="p5a_thrown_boba", fit=("max", 0.36), origin="centre", materials={"boba_blinn_texture": ("BobaCup", None)},
        note="Scaled from 3.3 cm to 36 cm tall; centred on the origin."),
    "10b_thrown_plastic_stool": dict(
        id="p5a_thrown_stool", fit=("max", 0.50), origin="centre", materials={"VN_PlasticStool_Red_Mat": ("StoolPlastic", None)},
        note="Scaled to 50 cm across; centred on the origin."),
    "10b_thrown_chalk": dict(
        id="p5a_thrown_chalk", keep=["Cylinder.001_Material.001_0"], fit=("max", 0.30), origin="centre",
        materials={"Material.001": ("Chalk", None)},
        note="Kept one of the two sticks (the one lying along +X); scaled to 30 cm long; centred on the origin."),
}


# ---------------------------------------------------------------- Blender helpers

def sha256(path):
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for chunk in iter(lambda: handle.read(1 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest()


def reset():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    for block in (bpy.data.meshes, bpy.data.materials, bpy.data.images, bpy.data.objects):
        for item in list(block):
            block.remove(item)


def base_image(material):
    """The image feeding the base colour (or, for an unlit scan, the emission colour) and its UV map name."""
    if not material or not material.node_tree:
        return None, None
    for node in material.node_tree.nodes:
        if node.type != "TEX_IMAGE" or not node.image:
            continue
        for output in node.outputs:
            for link in output.links:
                target = (link.to_node.type, link.to_socket.name)
                if target in (("BSDF_PRINCIPLED", "Base Color"), ("EMISSION", "Color")):
                    uv = None
                    vector = node.inputs.get("Vector")
                    if vector and vector.links and vector.links[0].from_node.type == "UVMAP":
                        uv = vector.links[0].from_node.uv_map or None
                    return node.image, uv
    return None, None


def base_colour(material):
    if material and material.node_tree:
        for node in material.node_tree.nodes:
            if node.type == "BSDF_PRINCIPLED" and not node.inputs["Base Color"].is_linked:
                return tuple(node.inputs["Base Color"].default_value)
    return (1.0, 1.0, 1.0, 1.0)


def bake_meshes(spec):
    """Evaluated (armature-posed) copies of the selected mesh objects in world space; everything else is removed."""
    drop, keep = set(spec.get("drop", [])), spec.get("keep")
    depsgraph = bpy.context.evaluated_depsgraph_get()
    made = []
    for ob in sorted(bpy.context.scene.objects, key=lambda o: o.name):
        if ob.type != "MESH" or ob.name in drop or (keep is not None and ob.name not in keep):
            continue
        mesh = bpy.data.meshes.new_from_object(ob.evaluated_get(depsgraph), preserve_all_data_layers=True, depsgraph=depsgraph)
        mesh.transform(ob.matrix_world)
        made.append((ob.name, mesh))
    if keep is not None and sorted(keep) != sorted(name for name, _ in made):
        raise RuntimeError(f"missing kept objects {keep}")
    for ob in list(bpy.data.objects):
        bpy.data.objects.remove(ob, do_unlink=True)
    objects = []
    for name, mesh in made:
        ob = bpy.data.objects.new("P5A_" + name, mesh)
        bpy.context.scene.collection.objects.link(ob)
        objects.append(ob)
    return objects


def single_uv(ob):
    """Keeps the UV map the base-colour image reads and names it UVMap (one TEXCOORD in the glTF)."""
    mesh = ob.data
    wanted = None
    for material in mesh.materials:
        _, uv = base_image(material)
        if uv:
            wanted = uv
            break
    if wanted is None or wanted not in mesh.uv_layers:
        wanted = next((layer.name for layer in mesh.uv_layers if layer.active_render), mesh.uv_layers[0].name)
    for layer in [layer for layer in mesh.uv_layers if layer.name != wanted]:
        mesh.uv_layers.remove(layer)
    mesh.uv_layers[0].name = "UVMap"


def join(objects):
    for ob in objects:
        single_uv(ob)
    bpy.ops.object.select_all(action="DESELECT")
    for ob in objects:
        ob.select_set(True)
    bpy.context.view_layer.objects.active = objects[0]
    if len(objects) > 1:
        bpy.ops.object.join()
    ob = bpy.context.view_layer.objects.active
    ob.name = "P5A_Mesh"
    return ob


def bounds(ob):
    count = len(ob.data.vertices)
    co = np.empty(count * 3)
    ob.data.vertices.foreach_get("co", co)
    co = co.reshape(-1, 3)
    return Vector(co.min(axis=0)), Vector(co.max(axis=0))


def triangles(mesh):
    return sum(len(p.vertices) - 2 for p in mesh.polygons)


def decimate(ob, target):
    import bmesh
    bm = bmesh.new()
    bm.from_mesh(ob.data)
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=1e-5)
    bm.to_mesh(ob.data)
    bm.free()
    before = triangles(ob.data)
    modifier = ob.modifiers.new("Decimate", "DECIMATE")
    modifier.decimate_type = "COLLAPSE"
    modifier.use_collapse_triangulate = True
    modifier.ratio = target / before
    with bpy.context.temp_override(object=ob, active_object=ob):
        bpy.ops.object.modifier_apply(modifier=modifier.name)
    return before


def place(ob, spec):
    if spec.get("rotate_z"):
        ob.data.transform(Matrix.Rotation(math.radians(spec["rotate_z"]), 4, "Z"))
    lo, hi = bounds(ob)
    size = hi - lo
    mode, value = spec["fit"]
    if mode == "scale":
        scale = Vector((value, value, value))
    elif mode == "xz":
        sx, sz = value[0] / size.x, value[1] / size.z
        scale = Vector((sx, sx, sz))
    else:
        reference = {"x": size.x, "z": size.z, "max": max(size)}[mode]
        scale = Vector((value / reference,) * 3)
    centre = (lo + hi) / 2
    pivot = Vector((centre.x, centre.y, lo.z if spec["origin"] == "bottom" else centre.z))
    ob.data.transform(Matrix.Diagonal((*scale, 1.0)) @ Matrix.Translation(-pivot))
    # Ground props turn their front (door, panel, drawer, arms) onto +X, the actor forward, after fitting.
    if spec.get("turn"):
        ob.data.transform(Matrix.Rotation(math.radians(spec["turn"]), 4, "Z"))
    # The tape lies flat: its printed face looks up (+Z) and its width runs across (Y), read as from its old front.
    if spec.get("lay_flat"):
        ob.data.transform(Matrix.Rotation(math.radians(-90.0), 4, "X"))
    return size, scale


def check_tiling_u(ob):
    """The tape repeats along X: every face spans whole U repeats, so 100 cm units placed end to end stay seamless."""
    mesh = ob.data
    uv = mesh.uv_layers[0].data
    segments = set()
    for poly in mesh.polygons:
        xs = [mesh.vertices[mesh.loops[i].vertex_index].co.x for i in poly.loop_indices]
        us = [uv[i].uv.x for i in poly.loop_indices]
        if max(xs) - min(xs) < 1e-4:
            continue
        span = max(us) - min(us)
        if abs(span - round(span)) > 0.01 or round(span) < 1 or abs(min(us) - round(min(us))) > 0.01:
            raise RuntimeError(f"tape face U range {min(us):.3f}..{max(us):.3f} is not whole repeats")
        segments.add((round(min(xs), 4), round(max(xs), 4)))
    return {"u_repeats_per_100cm": len(segments), "segment_cm": sorted({round((b - a) * 100, 2) for a, b in segments})}


class UvContext:
    def __init__(self, ob, slot_index):
        self.ob, self.slot_index = ob, slot_index

    def uv_mask(self, predicate, width, height):
        mesh = self.ob.data
        lo, hi = bounds(self.ob)
        uv = mesh.uv_layers[0].data
        mask = np.zeros((height, width), bool)
        for poly in mesh.polygons:
            if poly.material_index != self.slot_index or not predicate(poly, poly.center, poly.normal, lo, hi):
                continue
            pts = [(uv[i].uv.x * width, (1.0 - uv[i].uv.y) * height) for i in poly.loop_indices]
            for k in range(1, len(pts) - 1):
                _raster(mask, pts[0], pts[k], pts[k + 1])
        return mask


def _raster(mask, a, b, c):
    h, w = mask.shape
    x0, x1 = int(max(0, math.floor(min(a[0], b[0], c[0])))), int(min(w, math.ceil(max(a[0], b[0], c[0])) + 1))
    y0, y1 = int(max(0, math.floor(min(a[1], b[1], c[1])))), int(min(h, math.ceil(max(a[1], b[1], c[1])) + 1))
    if x1 <= x0 or y1 <= y0:
        return
    ys, xs = np.mgrid[y0:y1, x0:x1] + 0.5
    den = (b[1] - c[1]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[1] - c[1])
    if abs(den) < 1e-12:
        return
    l1 = ((b[1] - c[1]) * (xs - c[0]) + (c[0] - b[0]) * (ys - c[1])) / den
    l2 = ((c[1] - a[1]) * (xs - c[0]) + (a[0] - c[0]) * (ys - c[1])) / den
    inside = (l1 >= -1e-6) & (l2 >= -1e-6) & (1 - l1 - l2 >= -1e-6)
    mask[y0:y1, x0:x1] |= inside


def image_array(image):
    w, h = image.size
    pixels = np.empty(w * h * 4, dtype=np.float32)
    image.pixels.foreach_get(pixels)
    return pixels.reshape(h, w, 4)[::-1].astype(np.float64)


def new_image(name, array):
    h, w = array.shape[:2]
    image = bpy.data.images.new(name, w, h, alpha=False)
    out = np.ascontiguousarray(array[::-1], dtype=np.float32)
    out[..., 3] = 1.0
    image.pixels.foreach_set(out.ravel())
    image.update()
    return image


def make_material(name, image, colour, metal_rough):
    material = bpy.data.materials.new(name)
    if material.node_tree is None:
        material.use_nodes = True
    nodes, links = material.node_tree.nodes, material.node_tree.links
    nodes.clear()
    output = nodes.new("ShaderNodeOutputMaterial")
    bsdf = nodes.new("ShaderNodeBsdfPrincipled")
    metallic, roughness = metal_rough or (0.0, 0.6)
    bsdf.inputs["Metallic"].default_value = metallic
    bsdf.inputs["Roughness"].default_value = roughness
    bsdf.inputs["Base Color"].default_value = colour
    links.new(bsdf.outputs["BSDF"], output.inputs["Surface"])
    if image is not None:
        texture = nodes.new("ShaderNodeTexImage")
        texture.image = image
        texture.interpolation = "Linear"
        links.new(texture.outputs["Color"], bsdf.inputs["Base Color"])
    return material


def rebuild_materials(ob, slot, spec, file_stem):
    """One plain material per slot: base colour factor + one base-colour image (edited for AI-allowed slots only)."""
    mesh = ob.data
    renames = spec.get("materials", {})
    replacements = spec.get("replace_images", {})
    edits = {} if slot in NOAI else spec.get("edits", {})
    used = sorted({p.material_index for p in mesh.polygons})
    report = []
    for index in used:
        old = mesh.materials[index]
        old_name = old.name if old else "None"
        if old_name not in renames:
            raise RuntimeError(f"{slot}: unmapped material {old_name}")
        new_name, metal_rough = renames[old_name]
        image, _ = base_image(old)
        colour = (1.0, 1.0, 1.0, 1.0) if image or old_name in replacements else base_colour(old)
        made = None
        if old_name in replacements:
            kind, w, h = replacements[old_name]
            made = new_image(f"{file_stem}_{new_name}", cloth(w, h))
        elif image is not None:
            array = image_array(image)
            for edit in edits.get(old_name, []):
                edit(array, UvContext(ob, index))
            if max(array.shape[:2]) > 1024:
                raise RuntimeError(f"{slot}: {old_name} image larger than 1024")
            made = new_image(f"{file_stem}_{new_name}", array)
        mesh.materials[index] = make_material(new_name, made, colour, metal_rough)
        report.append({"slot": new_name, "image": made.name + ".jpg" if made else None,
                       "image_size": list(made.size) if made else None, "edited": bool(edits.get(old_name)) or old_name in replacements})
    # Drop unused slots so the glTF lists only the materials the mesh draws.
    for index in reversed(range(len(mesh.materials))):
        if index not in used:
            mesh.materials.pop(index=index)
    return report


def export(path):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    bpy.ops.export_scene.gltf(
        filepath=path, check_existing=False, export_format="GLTF_SEPARATE", export_image_format="JPEG",
        export_jpeg_quality=90, export_image_quality=90, export_texture_dir="", export_texcoords=True, export_normals=True,
        export_tangents=False, export_materials="EXPORT", export_vertex_color="NONE", export_cameras=False,
        export_lights=False, export_extras=False, export_yup=True, export_apply=True, export_animations=False,
        export_skins=False, export_morph=False, use_selection=False)


def measure(path):
    reset()
    bpy.ops.import_scene.gltf(filepath=path)
    meshes = [ob for ob in bpy.context.scene.objects if ob.type == "MESH"]
    lo, hi = Vector((1e9,) * 3), Vector((-1e9,) * 3)
    tris = 0
    for ob in meshes:
        for v in ob.data.vertices:
            w = ob.matrix_world @ v.co
            lo = Vector(map(min, lo, w))
            hi = Vector(map(max, hi, w))
        tris += triangles(ob.data)
    return meshes, lo, hi, tris


def render_previews(meshes, lo, hi, directory, name):
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_WORKBENCH"
    scene.display.shading.light = "STUDIO"
    scene.display.shading.color_type = "TEXTURE"
    scene.render.resolution_x = scene.render.resolution_y = 512
    scene.render.film_transparent = False
    world = bpy.data.worlds.new("P5APreview")
    scene.world = world
    world.color = (0.32, 0.34, 0.38)
    centre, radius = (lo + hi) / 2, max((hi - lo).length / 2, 1e-3)
    camera = bpy.data.objects.new("P5ACamera", bpy.data.cameras.new("P5ACamera"))
    scene.collection.objects.link(camera)
    camera.data.type = "ORTHO"
    camera.data.ortho_scale = 2.3 * radius
    camera.data.clip_start = radius * 0.01
    camera.data.clip_end = radius * 20
    scene.camera = camera
    # Cameras in Blender axes: "front" stands on +X and sees the side that faces the actor forward (Unreal +X); "right"
    # stands on Blender -Y (Unreal +Y); three-quarter from the front right, above.
    for label, direction in (("front", (1, 0, 0.12)), ("right", (0, -1, 0.12)), ("back", (-1, 0, 0.12)),
                             ("threequarter", (0.7, -0.7, 0.55))):
        d = Vector(direction).normalized()
        camera.location = centre + d * 4 * radius
        camera.rotation_euler = (-d).to_track_quat("-Z", "Y").to_euler()
        scene.render.filepath = os.path.join(directory, f"{name}__{label}.png")
        bpy.ops.render.render(write_still=True)


def process(slot, preview):
    spec = SLOTS[slot]
    noai = slot in NOAI
    source = os.path.join(NOAI_DIR, "Source", slot + ".glb") if noai else os.path.join(CCBY_DIR, slot + ".glb")
    if not os.path.isfile(source):
        print(f"P5A_SKIP {slot}: original missing at {source}")
        return None
    digest = sha256(source)
    if digest != SOURCE_SHA256[slot]:
        raise RuntimeError(f"{slot}: {source} differs from its archived SHA-256")
    out_dir = os.path.join(NOAI_DIR, "Processed") if noai else TRACKED_OUT
    stem = spec["id"]
    reset()
    bpy.ops.import_scene.gltf(filepath=source)
    source_tris = sum(triangles(ob.data) for ob in bpy.context.scene.objects if ob.type == "MESH")
    ob = join(bake_meshes(spec))
    decimated_from = decimate(ob, spec["decimate"]) if spec.get("decimate") else None
    if spec.get("smooth_angle"):
        ob.data.shade_smooth()
        ob.data.set_sharp_from_angle(angle=math.radians(spec["smooth_angle"]))
    size, scale = place(ob, spec)
    tiling = check_tiling_u(ob) if spec.get("tile_u") else None
    materials = rebuild_materials(ob, slot, spec, stem)
    path = os.path.join(out_dir, stem + ".gltf")
    if os.path.isdir(out_dir):
        for name in os.listdir(out_dir):
            if name == stem + ".gltf" or name == stem + ".bin" or (name.startswith(stem + "_") and name.endswith(".jpg")):
                os.remove(os.path.join(out_dir, name))
    export(path)
    files = sorted(name for name in os.listdir(out_dir)
                   if name in (stem + ".gltf", stem + ".bin") or (name.startswith(stem + "_") and name.endswith(".jpg")))
    meshes, lo, hi, tris = measure(path)
    result = {"slot": slot, "id": stem, "noai": noai, "source_triangles": source_tris, "triangles": tris,
              "decimated_from": decimated_from, "source_size": [round(v, 4) for v in size], "scale": [round(v, 6) for v in scale],
              "size_cm": [round((hi[i] - lo[i]) * 100, 1) for i in range(3)], "min_cm": [round(v * 100, 1) for v in lo],
              "max_cm": [round(v * 100, 1) for v in hi], "materials": materials, "tiling": tiling, "note": spec["note"],
              "files": {name: sha256(os.path.join(out_dir, name)) for name in files}}
    print("P5A_RESULT " + json.dumps(result, sort_keys=True))
    if preview and not noai:
        render_previews(meshes, lo, hi, preview, stem)
    return result


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    only, preview, report = None, None, None
    for i, arg in enumerate(argv):
        if arg == "--only":
            only = argv[i + 1].split(",")
        if arg == "--preview":
            preview = os.path.abspath(argv[i + 1])
        if arg == "--report":
            report = os.path.abspath(argv[i + 1])
    slots = only or list(SLOTS)
    if preview:
        os.makedirs(preview, exist_ok=True)
    results = [result for result in (process(slot, preview) for slot in slots) if result]
    if report:
        os.makedirs(os.path.dirname(report), exist_ok=True)
        with open(report, "w", encoding="utf-8") as handle:
            json.dump(results, handle, indent=1, sort_keys=True)


if __name__ == "__main__":
    main()
