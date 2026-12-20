# Builds the targeting indicator's procedural post-process material (docs/systems/VFX.md, aim indicator) in a headless editor:
#   /Game/Lockdown/Art/VFX/Aim/M_LDAimTarget  a post-process material after the tone mapper whose one custom node
#   (Scripts/AimTargetMaterial.hlsl, a port of the PO-approved prototype targeting-v2/b.html) composites every aim mark of the
#   frame over the tone-mapped scene as the prototype composites over its screenshot. Its inputs: the scene depth's world
#   position, the camera position, PostProcessInput0, the scene world normal, the viewport UV and size, Time, the mark table
#   texture Marks (nine float4 columns per mark row, written each frame by ALDAimDecalsActor) and the vector parameters
#   Tune (PxPerCm, Opacity, Gain, LineWidth), Tune2 (Halo, RimGlow, Fill, Underlay), Tune3 (Margin, Curtain, Motes, MarkCount).
# Run by Scripts/ImportAimDecal.ps1 -Target; deterministic: the same graph every run.
import os
import unreal

PACKAGE = "/Game/Lockdown/Art/VFX/Aim"
# LD_AIM_TARGET_NAME / LD_AIM_TARGET_HLSL build a side copy from other code (a reference for the perf A/B stills,
# CaptureAimPreview.ps1 -Perf -AimReference); unset, the real material from the real node.
NAME = os.environ.get("LD_AIM_TARGET_NAME") or "M_LDAimTarget"
HLSL = os.environ.get("LD_AIM_TARGET_HLSL") or os.path.join(os.path.dirname(os.path.abspath(__file__)), "AimTargetMaterial.hlsl")
with open(HLSL, "r", encoding="utf-8") as source:
    CODE = source.read().replace("\r\n", "\n")

lib = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
path = PACKAGE + "/" + NAME
if unreal.EditorAssetLibrary.does_asset_exist(path):
    unreal.EditorAssetLibrary.delete_asset(path)
material = tools.create_asset(NAME, PACKAGE, unreal.Material, unreal.MaterialFactoryNew())
material.set_editor_property("material_domain", unreal.MaterialDomain.MD_POST_PROCESS)
material.set_editor_property("blendable_location", unreal.BlendableLocation.BL_SCENE_COLOR_AFTER_TONEMAPPING)

def add(cls, x, y):
    return lib.create_material_expression(material, cls, x, y)

L = unreal.LinearColor
PARAMS = [
    ("Tune", L(0.93, 1.0, 1.0, 1.0)),
    ("Tune2", L(1.0, 1.0, 1.0, 1.0)),
    ("Tune3", L(1.0, 1.0, 1.0, 0.0)),
]
custom = add(unreal.MaterialExpressionCustom, -300, 0)
custom.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
custom.set_editor_property("description", "LDAimTarget")
custom.set_editor_property("code", CODE)
NAMES = ["WP", "Cam", "Plate", "Nrm", "UV", "VS", "T", "Marks"] + [p[0] for p in PARAMS]
inputs = []
for name in NAMES:
    entry = unreal.CustomInput()
    entry.set_editor_property("input_name", name)
    inputs.append(entry)
custom.set_editor_property("inputs", inputs)

def scene_texture(kind, y):
    node = add(unreal.MaterialExpressionSceneTexture, -900, y)
    node.set_editor_property("scene_texture_id", kind)
    return node

world = add(unreal.MaterialExpressionWorldPosition, -900, -440)
camera = add(unreal.MaterialExpressionCameraPositionWS, -900, -330)
plate = scene_texture(unreal.SceneTextureId.PPI_POST_PROCESS_INPUT0, -220)
normal = scene_texture(unreal.SceneTextureId.PPI_WORLD_NORMAL, -110)
screen = add(unreal.MaterialExpressionScreenPosition, -900, 0)
view = add(unreal.MaterialExpressionViewSize, -900, 110)
time = add(unreal.MaterialExpressionTime, -900, 220)
marks = add(unreal.MaterialExpressionTextureObjectParameter, -900, 330)
marks.set_editor_property("parameter_name", "Marks")
marks.set_editor_property("texture", unreal.load_asset("/Engine/EngineResources/Black"))
lib.connect_material_expressions(world, "", custom, "WP")
lib.connect_material_expressions(camera, "", custom, "Cam")
lib.connect_material_expressions(plate, "Color", custom, "Plate")
lib.connect_material_expressions(normal, "Color", custom, "Nrm")
lib.connect_material_expressions(screen, "ViewportUV", custom, "UV")
lib.connect_material_expressions(view, "", custom, "VS")
lib.connect_material_expressions(time, "", custom, "T")
lib.connect_material_expressions(marks, "", custom, "Marks")
for index, (name, value) in enumerate(PARAMS):
    node = add(unreal.MaterialExpressionVectorParameter, -900, 440 + index * 110)
    node.set_editor_property("parameter_name", name)
    node.set_editor_property("default_value", value)
    lib.connect_material_expressions(node, "RGBA", custom, name)
lib.connect_material_property(custom, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
lib.recompile_material(material)
unreal.EditorAssetLibrary.save_loaded_asset(material, False)
unreal.log_warning("LD_AIM_TARGET_MATERIAL_BUILT " + path)
