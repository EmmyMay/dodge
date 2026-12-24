"""
Builds Dodge's few materials in /Game/Dodge/Materials. Every one takes a "Color" parameter, like the
engine's BasicShapeMaterial, so code can tint it with a dynamic material instance.

  M_DodgeSurface   lit, opaque. Color, Roughness, Metallic, and Glow (emissive = Color * Glow).
  M_DodgeAdditive  unlit, additive, two-sided: trails, sparks and flashes. Brightness = Color * Glow * Fade,
                   times the vertex colour (its alpha fades a trail's tail).
  M_DodgeSoft      unlit, translucent, two-sided: dust. Opacity = Opacity * vertex alpha.

Run it headless:
  UnrealEditor Dodge.uproject -run=pythonscript -script="$PWD/Tools/make_materials.py" -unattended -nosplash -nosound -AllowCommandletRendering
"""

import unreal

FOLDER = "/Game/Dodge/Materials"
lib = unreal.MaterialEditingLibrary
assets = unreal.AssetToolsHelpers.get_asset_tools()


def fresh_material(name):
    path = FOLDER + "/" + name
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        unreal.EditorAssetLibrary.delete_asset(path)
    return assets.create_asset(name, FOLDER, unreal.Material, unreal.MaterialFactoryNew())


def vector_param(mat, name, default, x, y):
    node = lib.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, x, y)
    node.set_editor_property("parameter_name", name)
    node.set_editor_property("default_value", default)
    return node


def scalar_param(mat, name, default, x, y):
    node = lib.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, x, y)
    node.set_editor_property("parameter_name", name)
    node.set_editor_property("default_value", default)
    return node


def multiply(mat, a, a_out, b, b_out, x, y):
    node = lib.create_material_expression(mat, unreal.MaterialExpressionMultiply, x, y)
    ok_a = lib.connect_material_expressions(a, a_out, node, "A")
    ok_b = lib.connect_material_expressions(b, b_out, node, "B")
    if not (ok_a and ok_b):
        unreal.log_warning("DodgeMaterials: multiply wiring failed (%s, %s)" % (ok_a, ok_b))
    return node


def finish(mat):
    lib.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    unreal.log("DodgeMaterials: made " + mat.get_path_name())


# Lit surface for the arena and weapons. Optional grain: world-space noise, stretched by GrainStretch,
# darkens the colour by up to GrainAmount, so boards show wood grain and walls show mottled stone.
mat = fresh_material("M_DodgeSurface")
color = vector_param(mat, "Color", unreal.LinearColor(0.5, 0.5, 0.5, 1.0), -1200, 0)
rough = scalar_param(mat, "Roughness", 0.6, -600, 300)
metal = scalar_param(mat, "Metallic", 0.0, -600, 400)
glow = scalar_param(mat, "Glow", 0.0, -600, 500)
grain_amount = scalar_param(mat, "GrainAmount", 0.0, -1200, 200)
stretch = vector_param(mat, "GrainStretch", unreal.LinearColor(0.004, 0.04, 0.02, 0.0), -1600, 400)
world = lib.create_material_expression(mat, unreal.MaterialExpressionWorldPosition, -1600, 250)
position = multiply(mat, world, "", stretch, "", -1400, 300)
noise = lib.create_material_expression(mat, unreal.MaterialExpressionNoise, -1200, 300)
noise.set_editor_property("scale", 1.0)
noise.set_editor_property("levels", 4)
noise.set_editor_property("output_min", 0.0)
noise.set_editor_property("output_max", 1.0)
noise.set_editor_property("turbulence", True)
unreal.log("DodgeMaterials: noise position wired: %s" % lib.connect_material_expressions(position, "", noise, "Position"))
one_minus = lib.create_material_expression(mat, unreal.MaterialExpressionOneMinus, -1000, 200)
lib.connect_material_expressions(grain_amount, "", one_minus, "")
shade = lib.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -850, 200)
shade.set_editor_property("const_b", 1.0)
lib.connect_material_expressions(one_minus, "", shade, "A")
unreal.log("DodgeMaterials: noise to lerp wired: %s" % lib.connect_material_expressions(noise, "", shade, "Alpha"))
grained = multiply(mat, color, "", shade, "", -650, 0)
lib.connect_material_property(grained, "", unreal.MaterialProperty.MP_BASE_COLOR)
lib.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
lib.connect_material_property(metal, "", unreal.MaterialProperty.MP_METALLIC)
lib.connect_material_property(multiply(mat, color, "", glow, "", -300, 500), "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
finish(mat)

# Additive glow for trails, sparks and flashes.
mat = fresh_material("M_DodgeAdditive")
mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_ADDITIVE)
mat.set_editor_property("two_sided", True)
color = vector_param(mat, "Color", unreal.LinearColor(1.0, 0.8, 0.3, 1.0), -900, 0)
glow = scalar_param(mat, "Glow", 4.0, -900, 200)
fade = scalar_param(mat, "Fade", 1.0, -900, 300)
vertex = lib.create_material_expression(mat, unreal.MaterialExpressionVertexColor, -900, 450)
tinted = multiply(mat, color, "", vertex, "", -650, 0)
faded = multiply(mat, glow, "", fade, "", -650, 250)
with_alpha = multiply(mat, faded, "", vertex, "A", -450, 250)
lib.connect_material_property(multiply(mat, tinted, "", with_alpha, "", -250, 100), "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
finish(mat)

# Soft translucent puffs for dust.
mat = fresh_material("M_DodgeSoft")
mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
mat.set_editor_property("two_sided", True)
color = vector_param(mat, "Color", unreal.LinearColor(0.6, 0.5, 0.4, 1.0), -900, 0)
opacity = scalar_param(mat, "Opacity", 0.5, -900, 200)
vertex = lib.create_material_expression(mat, unreal.MaterialExpressionVertexColor, -900, 350)
lib.connect_material_property(multiply(mat, color, "", vertex, "", -500, 0), "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
lib.connect_material_property(multiply(mat, opacity, "", vertex, "A", -500, 250), "", unreal.MaterialProperty.MP_OPACITY)
finish(mat)
