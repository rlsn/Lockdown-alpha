# Builds the aim indicator's art decal material (docs/systems/VFX.md, aim indicator) in a headless editor:
#   /Game/Lockdown/Art/VFX/Aim/M_LDAimArt  a deferred, translucent decal that stamps one art texture (RingTex: the owner's rune,
#   gear, ring, arrow and flow textures, or the local Cobalt ones) turning about its centre (RotateSpeed, radians per second) or
#   flowing (TileU / TileV repeats, PanU / PanV per second), one cell of an atlas (TileU / TileV .5 and the cell's corner CellU /
#   CellV), its brightness MainColor x the texture, its opacity Opacity x the texture and its base colour BlackColor. DiscSoft over 0
#   stamps a soft-edged disc instead of the texture (fading over that share of its radius): the dark disc under an area. ConeCos
#   over -1.5 keeps only the sector within that cosine of the decal's forward (a cone's fan; ConeEdge lights its two sides).
#   /Game/Lockdown/Art/VFX/Aim/M_LDAimWall  an additive, unlit, two-sided surface for the indicator's standing pieces: WallTex
#   flowing (TileU / TileV repeats, Pan per second) in MainColor x Opacity. Mode 0 (a wall on SM_LDAimCylinder): bright at its
#   foot, fading as pow(1 - V, FadePower) (2.5: a low wall; under 1: a tall light pillar) to nothing at the top. Mode 1 (a ribbon on SM_LDAimRibbon bent by a spline mesh): flowing
#   along U, soft at both ends and both edges.
#   /Game/Lockdown/Art/VFX/Aim/SM_LDAimCylinder  an open cylinder (no caps), 64 sides, radius 100 cm, height 100 cm, its base
#   centre at the origin; U 0..4 round it, V 0 at the foot to 1 at the top.
#   /Game/Lockdown/Art/VFX/Aim/SM_LDAimRibbon  a flat strip 100 x 100 cm in XY (32 steps along X), U along X, V across.
# Run by Scripts/ImportAimDecal.ps1; deterministic: the same graphs and meshes every run.
import unreal

PACKAGE = "/Game/Lockdown/Art/VFX/Aim"
NAME = "M_LDAimArt"
DEFAULT_TEXTURE = "/Game/_LevelUpSpawn/_GenericSource/Texture/T_Vfx_Ring_Spell_04"
# The texture's ink: its brightest channel times its alpha (white-on-black sheets and alpha sheets alike).
CODE = (
    "float4 C = Texture2DSample(RingTex, RingTexSampler, UV);\r\n"
    "float A = saturate(max(C.r, max(C.g, C.b)) * C.a);\r\n"
    "if (Disc > 0.0) { A = saturate((1.0 - length(UV * 2.0 - 1.0)) / Disc); }\r\n"
    "if (ConeCos > -1.5) {\r\n"
    "  float2 D = Base * 2.0 - 1.0; float L = length(D); float Cos = -D.y / max(L, 1e-4);\r\n"
    "  A *= smoothstep(ConeCos - 0.012, ConeCos + 0.012, Cos);\r\n"
    "  A = max(A, ConeEdge * saturate(1.0 - abs(Cos - ConeCos) / 0.02) * (1.0 - smoothstep(0.9, 0.98, L)) * smoothstep(0.08, 0.2, L));\r\n"
    "}\r\n"
    "return float4(Main * A, saturate(A * Opacity));"
)

lib = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
path = PACKAGE + "/" + NAME
if unreal.EditorAssetLibrary.does_asset_exist(path):
    unreal.EditorAssetLibrary.delete_asset(path)
material = tools.create_asset(NAME, PACKAGE, unreal.Material, unreal.MaterialFactoryNew())
material.set_editor_property("material_domain", unreal.MaterialDomain.MD_DEFERRED_DECAL)
material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)

def add(cls, x, y):
    return lib.create_material_expression(material, cls, x, y)

def scalar(name, value, x, y):
    e = add(unreal.MaterialExpressionScalarParameter, x, y)
    e.set_editor_property("parameter_name", name)
    e.set_editor_property("default_value", value)
    return e

def vector(name, value, x, y):
    e = add(unreal.MaterialExpressionVectorParameter, x, y)
    e.set_editor_property("parameter_name", name)
    e.set_editor_property("default_value", value)
    return e

uv = add(unreal.MaterialExpressionTextureCoordinate, -1400, 0)
time = add(unreal.MaterialExpressionTime, -1400, 200)
spin = scalar("RotateSpeed", 0.0, -1400, 320)
spun = add(unreal.MaterialExpressionMultiply, -1200, 240)
lib.connect_material_expressions(time, "", spun, "A")
lib.connect_material_expressions(spin, "", spun, "B")
rotator = add(unreal.MaterialExpressionRotator, -1000, 0)
rotator.set_editor_property("center_x", 0.5)
rotator.set_editor_property("center_y", 0.5)
rotator.set_editor_property("speed", 1.0)
lib.connect_material_expressions(uv, "", rotator, "Coordinate")
lib.connect_material_expressions(spun, "", rotator, "Time")
tile = scalar("TileU", 1.0, -1000, 300)
tile_v = scalar("TileV", 1.0, -1000, 400)
tiling = add(unreal.MaterialExpressionAppendVector, -850, 300)
lib.connect_material_expressions(tile, "", tiling, "A")
lib.connect_material_expressions(tile_v, "", tiling, "B")
tiled = add(unreal.MaterialExpressionMultiply, -700, 100)
lib.connect_material_expressions(rotator, "", tiled, "A")
lib.connect_material_expressions(tiling, "", tiled, "B")
pan = scalar("PanU", 0.0, -1000, 500)
panned_time = add(unreal.MaterialExpressionMultiply, -850, 500)
lib.connect_material_expressions(time, "", panned_time, "A")
lib.connect_material_expressions(pan, "", panned_time, "B")
pan_v = scalar("PanV", 0.0, -1000, 640)
panned_v = add(unreal.MaterialExpressionMultiply, -850, 640)
lib.connect_material_expressions(time, "", panned_v, "A")
lib.connect_material_expressions(pan_v, "", panned_v, "B")
offset = add(unreal.MaterialExpressionAppendVector, -700, 520)
lib.connect_material_expressions(panned_time, "", offset, "A")
lib.connect_material_expressions(panned_v, "", offset, "B")
panned = add(unreal.MaterialExpressionAdd, -550, 200)
lib.connect_material_expressions(tiled, "", panned, "A")
lib.connect_material_expressions(offset, "", panned, "B")
cell_u = scalar("CellU", 0.0, -850, 760)
cell_v = scalar("CellV", 0.0, -850, 860)
cell = add(unreal.MaterialExpressionAppendVector, -700, 780)
lib.connect_material_expressions(cell_u, "", cell, "A")
lib.connect_material_expressions(cell_v, "", cell, "B")
moved = add(unreal.MaterialExpressionAdd, -450, 300)
lib.connect_material_expressions(panned, "", moved, "A")
lib.connect_material_expressions(cell, "", moved, "B")
disc = scalar("DiscSoft", 0.0, -550, 700)
cone_cos = scalar("ConeCos", -2.0, -550, 800)
cone_edge = scalar("ConeEdge", 0.0, -550, 900)
texture = add(unreal.MaterialExpressionTextureObjectParameter, -550, -200)
texture.set_editor_property("parameter_name", "RingTex")
texture.set_editor_property("texture", unreal.load_asset(DEFAULT_TEXTURE))
main = vector("MainColor", unreal.LinearColor(4.0, 6.0, 8.0, 1.0), -550, 400)
opacity = scalar("Opacity", 1.0, -550, 560)
black = vector("BlackColor", unreal.LinearColor(0.0, 0.0, 0.0, 1.0), -200, 500)
custom = add(unreal.MaterialExpressionCustom, -300, 0)
custom.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT4)
custom.set_editor_property("description", "LDAimArt")
custom.set_editor_property("code", CODE)
inputs = []
for name in ["RingTex", "UV", "Main", "Opacity", "Disc", "Base", "ConeCos", "ConeEdge"]:
    entry = unreal.CustomInput()
    entry.set_editor_property("input_name", name)
    inputs.append(entry)
custom.set_editor_property("inputs", inputs)
lib.connect_material_expressions(texture, "", custom, "RingTex")
lib.connect_material_expressions(moved, "", custom, "UV")
lib.connect_material_expressions(main, "", custom, "Main")
lib.connect_material_expressions(opacity, "", custom, "Opacity")
lib.connect_material_expressions(disc, "", custom, "Disc")
lib.connect_material_expressions(uv, "", custom, "Base")
lib.connect_material_expressions(cone_cos, "", custom, "ConeCos")
lib.connect_material_expressions(cone_edge, "", custom, "ConeEdge")
colour = add(unreal.MaterialExpressionComponentMask, 0, -50)
for channel, on in (("r", True), ("g", True), ("b", True), ("a", False)):
    colour.set_editor_property(channel, on)
alpha = add(unreal.MaterialExpressionComponentMask, 0, 100)
for channel, on in (("r", False), ("g", False), ("b", False), ("a", True)):
    alpha.set_editor_property(channel, on)
lib.connect_material_expressions(custom, "", colour, "")
lib.connect_material_expressions(custom, "", alpha, "")
lib.connect_material_property(colour, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
lib.connect_material_property(alpha, "", unreal.MaterialProperty.MP_OPACITY)
lib.connect_material_property(black, "", unreal.MaterialProperty.MP_BASE_COLOR)
lib.recompile_material(material)
unreal.EditorAssetLibrary.save_loaded_asset(material, False)

# ---- The standing pieces' material: walls round a landing and ribbons arching to it.
WALL = "M_LDAimWall"
WALL_TEXTURE = "/Game/_LevelUpSpawn/_GenericSource/Texture/T_Vfx_Energy_trail_08"
WALL_CODE = (
    "float Flow = T * Pan;\r\n"
    "float Fade; float2 At;\r\n"
    "if (Mode < 0.5) {\r\n"
    "  At = float2(UV.x * TileU, UV.y * TileV - Flow);\r\n"
    "  Fade = pow(saturate(1.0 - UV.y), FadePower) + 0.9 * (1.0 - smoothstep(0.0, 0.08, UV.y));\r\n"
    "} else {\r\n"
    "  At = float2(UV.x * TileU - Flow, UV.y);\r\n"
    "  Fade = smoothstep(0.0, 0.12, UV.x) * (1.0 - smoothstep(0.86, 1.0, UV.x)) * pow(saturate(1.0 - abs(UV.y * 2.0 - 1.0)), 1.3);\r\n"
    "}\r\n"
    "float4 C = Texture2DSample(WallTex, WallTexSampler, At);\r\n"
    "float Ink = saturate(max(C.r, max(C.g, C.b)) * C.a);\r\n"
    "return Main * (Fade * (0.35 + 0.65 * Ink) * Opacity);"
)
wall_path = PACKAGE + "/" + WALL
if unreal.EditorAssetLibrary.does_asset_exist(wall_path):
    unreal.EditorAssetLibrary.delete_asset(wall_path)
material = tools.create_asset(WALL, PACKAGE, unreal.Material, unreal.MaterialFactoryNew())
material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_ADDITIVE)
material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
material.set_editor_property("two_sided", True)
# The arcs bend the ribbon with a spline mesh: without the usage the engine draws its default material on them.
material.set_editor_property("used_with_spline_meshes", True)
w_uv = add(unreal.MaterialExpressionTextureCoordinate, -900, 0)
w_time = add(unreal.MaterialExpressionTime, -900, 120)
w_tex = add(unreal.MaterialExpressionTextureObjectParameter, -900, -200)
w_tex.set_editor_property("parameter_name", "WallTex")
w_tex.set_editor_property("texture", unreal.load_asset(WALL_TEXTURE))
w_inputs = {
    "UV": w_uv, "T": w_time, "WallTex": w_tex,
    "Main": vector("MainColor", unreal.LinearColor(0.4, 2.4, 4.0, 1.0), -900, 240),
    "Opacity": scalar("Opacity", 1.0, -900, 400),
    "Mode": scalar("Mode", 0.0, -900, 480),
    "TileU": scalar("TileU", 4.0, -900, 560),
    "TileV": scalar("TileV", 1.0, -900, 640),
    "Pan": scalar("Pan", 0.6, -900, 720),
    "FadePower": scalar("FadePower", 2.5, -900, 800),
}
w_custom = add(unreal.MaterialExpressionCustom, -400, 0)
w_custom.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
w_custom.set_editor_property("description", "LDAimWall")
w_custom.set_editor_property("code", WALL_CODE)
entries = []
for name in w_inputs:
    entry = unreal.CustomInput()
    entry.set_editor_property("input_name", name)
    entries.append(entry)
w_custom.set_editor_property("inputs", entries)
for name, node in w_inputs.items():
    lib.connect_material_expressions(node, "", w_custom, name)
lib.connect_material_property(w_custom, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
lib.recompile_material(material)
unreal.EditorAssetLibrary.save_loaded_asset(material, False)

# ---- The meshes (GeometryScript, deterministic).
GS = unreal.GeometryScript_Primitives
UVS = unreal.GeometryScript_UVs

def build_mesh(name, append, uv_scale=None, uv_shift=None):
    mesh_path = PACKAGE + "/" + name
    if unreal.EditorAssetLibrary.does_asset_exist(mesh_path):
        unreal.EditorAssetLibrary.delete_asset(mesh_path)
    mesh = unreal.DynamicMesh()
    append(mesh, unreal.GeometryScriptPrimitiveOptions())
    everything = unreal.GeometryScriptMeshSelection()
    if uv_scale:
        UVS.scale_mesh_u_vs(mesh, 0, unreal.Vector2D(*uv_scale), unreal.Vector2D(0.0, 0.0), everything)
    if uv_shift:
        UVS.translate_mesh_u_vs(mesh, 0, unreal.Vector2D(*uv_shift), everything)
    options = unreal.GeometryScriptCreateNewStaticMeshAssetOptions()
    options.set_editor_property("enable_collision", False)
    made = unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(mesh, mesh_path, options)
    asset = made[0] if isinstance(made, tuple) else made
    if not asset:
        raise RuntimeError("LD_AIM_MESH_FAILED " + mesh_path)
    unreal.EditorAssetLibrary.save_loaded_asset(asset, False)
    return asset

def check_uv(asset, at_z, want_v):
    desc = asset.get_static_mesh_description(0)
    for i in range(desc.get_vertex_instance_count()):
        inst = unreal.VertexInstanceID(i)
        pos = desc.get_vertex_position(desc.get_vertex_instance_vertex(inst))
        if abs(pos.z - at_z) < 0.01:
            uv = desc.get_vertex_instance_uv(inst, 0)
            if abs(uv.y - want_v) > 1e-3 or uv.x < -1e-3 or uv.x > 4.001:
                raise RuntimeError("LD_AIM_MESH_UV %s z=%.1f uv=(%.3f, %.3f)" % (asset.get_name(), pos.z, uv.x, uv.y))

# The primitive's cylinder UVs run U 1..0 round it and V (100 - z) / (200 pi): scaled by (4, -2 pi) and shifted by (0, 1).
cylinder = build_mesh("SM_LDAimCylinder",
    lambda m, o: GS.append_cylinder(m, o, unreal.Transform(), 100.0, 100.0, 64, 4, False, unreal.GeometryScriptPrimitiveOriginMode.BASE),
    (4.0, -6.283185307), (0.0, 1.0))
check_uv(cylinder, 0.0, 0.0)
check_uv(cylinder, 100.0, 1.0)
check_uv(cylinder, 50.0, 0.5)
build_mesh("SM_LDAimRibbon", lambda m, o: GS.append_rectangle_xy(m, o, unreal.Transform(), 100.0, 100.0, 32, 1))
unreal.log_warning("LD_AIM_ART_MATERIAL_BUILT " + path)
