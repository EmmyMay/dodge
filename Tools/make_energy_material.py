"""
Makes M_DodgeEnergy in /Game/Dodge/Materials: an unlit, additive energy shell for power-ups and the shield.
It glows at its silhouette (a fresnel rim) and only faintly where it faces you, with slow bands rising through it.

  Emissive = Color * Glow * Fade * (rim^RimPower + Core) * bands

Run it headless:
  UnrealEditor Dodge.uproject -run=pythonscript -script="$PWD/Tools/make_energy_material.py" -unattended -nosplash -nosound -AllowCommandletRendering
"""

import unreal

FOLDER = "/Game/Dodge/Materials"
lib = unreal.MaterialEditingLibrary
assets = unreal.AssetToolsHelpers.get_asset_tools()
path = FOLDER + "/M_DodgeEnergy"
if unreal.EditorAssetLibrary.does_asset_exist(path):
    unreal.EditorAssetLibrary.delete_asset(path)
mat = assets.create_asset("M_DodgeEnergy", FOLDER, unreal.Material, unreal.MaterialFactoryNew())
mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_ADDITIVE)


def node(kind, x, y, **props):
    n = lib.create_material_expression(mat, kind, x, y)
    for key, value in props.items():
        n.set_editor_property(key, value)
    return n


def wire(a, a_out, b, b_in):
    if not lib.connect_material_expressions(a, a_out, b, b_in):
        unreal.log_warning("DodgeEnergy: wiring %s -> %s failed" % (a_out, b_in))


def binary(kind, a, b, x, y):
    n = node(kind, x, y)
    wire(a, "", n, "A")
    wire(b, "", n, "B")
    return n


color = node(unreal.MaterialExpressionVectorParameter, -1400, 0, parameter_name="Color", default_value=unreal.LinearColor(0.3, 0.8, 1.0, 1.0))
glow = node(unreal.MaterialExpressionScalarParameter, -1400, 200, parameter_name="Glow", default_value=1.0)
fade = node(unreal.MaterialExpressionScalarParameter, -1400, 300, parameter_name="Fade", default_value=1.0)
rim_power = node(unreal.MaterialExpressionScalarParameter, -1400, 400, parameter_name="RimPower", default_value=3.0)
core = node(unreal.MaterialExpressionScalarParameter, -1400, 500, parameter_name="Core", default_value=0.06)

fresnel = node(unreal.MaterialExpressionFresnel, -1100, 400, base_reflect_fraction=0.0)
wire(rim_power, "", fresnel, "ExponentIn")
rim = binary(unreal.MaterialExpressionAdd, fresnel, core, -900, 400)

# Bands: 0.75 + 0.25 * sin(world z * 0.05 + time * 3), drifting upwards.
world = node(unreal.MaterialExpressionWorldPosition, -1700, 700)
height = node(unreal.MaterialExpressionComponentMask, -1500, 700, r=False, g=False, b=True, a=False)
wire(world, "", height, "")
scale = node(unreal.MaterialExpressionConstant, -1500, 800, r=0.05)
scaled = binary(unreal.MaterialExpressionMultiply, height, scale, -1300, 700)
time = node(unreal.MaterialExpressionTime, -1500, 900)
speed = node(unreal.MaterialExpressionConstant, -1500, 1000, r=-3.0)
moving = binary(unreal.MaterialExpressionMultiply, time, speed, -1300, 900)
phase = binary(unreal.MaterialExpressionAdd, scaled, moving, -1100, 800)
sine = node(unreal.MaterialExpressionSine, -950, 800, period=6.2832)
wire(phase, "", sine, "")
quarter = node(unreal.MaterialExpressionConstant, -950, 900, r=0.25)
wave = binary(unreal.MaterialExpressionMultiply, sine, quarter, -800, 800)
base = node(unreal.MaterialExpressionConstant, -800, 900, r=0.75)
bands = binary(unreal.MaterialExpressionAdd, wave, base, -650, 800)

shell = binary(unreal.MaterialExpressionMultiply, rim, bands, -650, 400)
tinted = binary(unreal.MaterialExpressionMultiply, color, glow, -1100, 100)
faded = binary(unreal.MaterialExpressionMultiply, tinted, fade, -900, 100)
out = binary(unreal.MaterialExpressionMultiply, faded, shell, -400, 200)
lib.connect_material_property(out, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
lib.recompile_material(mat)
unreal.EditorAssetLibrary.save_loaded_asset(mat)
unreal.log("DodgeEnergy: made " + mat.get_path_name())
