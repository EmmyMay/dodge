"""
Makes /Game/Dodge/Materials/M_DodgeShadowClone: the Shadow Clone decoy's body (ADodgeShadowClone, and the figure in
its pickup). Unlit and translucent, usable on skeletal and poseable meshes (M_DodgeSmoke is not: on a skinned mesh
it falls back to the default grey surface). Thick ink where the body faces you, thinning to smoke at the silhouette.
  Emissive = Color * (0.55 + 0.45 * f)        Opacity = Opacity * (Edge + (1 - Edge) * f ^ Softness)
  f = saturate(dot(vertex normal, camera vector))
Parameters: Color, Opacity, Softness, Edge.

Run it headless (material compiles need a renderer, so not -nullrhi):
  UnrealEditor Dodge.uproject -run=pythonscript -script="$PWD/Tools/make_clone_material.py" -unattended -nosplash -nosound -AllowCommandletRendering
"""

import os
import unreal

FOLDER = "/Game/Dodge/Materials"
NAME = "M_DodgeShadowClone"
lib = unreal.MaterialEditingLibrary
assets = unreal.AssetToolsHelpers.get_asset_tools()

path = FOLDER + "/" + NAME
if unreal.EditorAssetLibrary.does_asset_exist(path):
    unreal.EditorAssetLibrary.delete_asset(path)
mat = assets.create_asset(NAME, FOLDER, unreal.Material, unreal.MaterialFactoryNew())
mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
mat.set_editor_property("used_with_skeletal_mesh", True)


def node(kind, x, y, **props):
    n = lib.create_material_expression(mat, kind, x, y)
    for key, value in props.items():
        n.set_editor_property(key, value)
    return n


def wire(a, a_out, b, b_in):
    if not lib.connect_material_expressions(a, a_out, b, b_in):
        unreal.log_warning("DodgeCloneMaterial: wiring %s -> %s failed" % (a_out, b_in))


def op(kind, a, b, x, y):
    n = node(kind, x, y)
    wire(a, "", n, "A")
    wire(b, "", n, "B")
    return n


def scalar(name, value, x, y):
    return node(unreal.MaterialExpressionScalarParameter, x, y, parameter_name=name, default_value=value)


def const(value, x, y):
    return node(unreal.MaterialExpressionConstant, x, y, r=value)


color = node(unreal.MaterialExpressionVectorParameter, -1400, -200, parameter_name="Color",
             default_value=unreal.LinearColor(0.02, 0.015, 0.04, 1.0))
opacity = scalar("Opacity", 0.8, -1400, 0)
softness = scalar("Softness", 0.6, -1400, 100)
edge = scalar("Edge", 0.15, -1400, 200)

normal = node(unreal.MaterialExpressionVertexNormalWS, -1400, 350)
camera = node(unreal.MaterialExpressionCameraVectorWS, -1400, 450)
dot = op(unreal.MaterialExpressionDotProduct, normal, camera, -1200, 400)
face = node(unreal.MaterialExpressionSaturate, -1050, 400)
wire(dot, "", face, "")

shade = op(unreal.MaterialExpressionAdd, op(unreal.MaterialExpressionMultiply, face, const(0.45, -900, 300), -800, 300),
           const(0.55, -800, 380), -650, 300)
lib.connect_material_property(op(unreal.MaterialExpressionMultiply, color, shade, -450, -100), "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

power = node(unreal.MaterialExpressionPower, -850, 500)
wire(op(unreal.MaterialExpressionMax, face, const(0.0001, -950, 560), -900, 520), "", power, "Base")
wire(softness, "", power, "Exponent")
body = node(unreal.MaterialExpressionLinearInterpolate, -650, 500)
wire(edge, "", body, "A")
wire(const(1.0, -750, 620), "", body, "B")
wire(power, "", body, "Alpha")
lib.connect_material_property(op(unreal.MaterialExpressionMultiply, body, opacity, -450, 450), "", unreal.MaterialProperty.MP_OPACITY)

lib.recompile_material(mat)
unreal.EditorAssetLibrary.save_loaded_asset(mat)
project = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
with open(os.path.join(project, "Saved", "clone_material.txt"), "w") as report:
    report.write("made %s\nDONE\n" % mat.get_path_name())
