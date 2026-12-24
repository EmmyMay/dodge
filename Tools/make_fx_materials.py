"""
Makes the power-up effect materials in /Game/Dodge/Materials:

  M_DodgeGlow   unlit, additive soft light. Bright where the surface faces you, nothing at its silhouette (or, with
                Radial 1, bright at the object's centre and nothing at its bounds: a flat disc of light on the floor).
                It fades out where it meets other geometry (depth fade), so a glow sunk in the floor has no hard edge.
                  Emissive = lerp(Color, white, WhiteCore * g^2) * g * Glow * Fade * vertex colour,
                  g = mask ^ Softness, mask = lerp(facing ratio, 1 - distance / object radius, Radial)
  M_DodgeAura   unlit, additive overlay for the player's mesh while a power is active: a fresnel rim, rising bands
                like flame, and a soft cut-off above world height MaskTopZ (so it can wrap only the legs).
  M_DodgeSmoke  unlit, translucent soft puffs (facing-ratio falloff, depth fade), lighter on top.

Run it headless (material compiles need a renderer, so not -nullrhi):
  UnrealEditor Dodge.uproject -run=pythonscript -script="$PWD/Tools/make_fx_materials.py" -unattended -nosplash -nosound -AllowCommandletRendering
"""

import unreal

FOLDER = "/Game/Dodge/Materials"
lib = unreal.MaterialEditingLibrary
assets = unreal.AssetToolsHelpers.get_asset_tools()
mat = None


def fresh(name):
    path = FOLDER + "/" + name
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        unreal.EditorAssetLibrary.delete_asset(path)
    return assets.create_asset(name, FOLDER, unreal.Material, unreal.MaterialFactoryNew())


def node(kind, x, y, **props):
    n = lib.create_material_expression(mat, kind, x, y)
    for key, value in props.items():
        n.set_editor_property(key, value)
    return n


def wire(a, a_out, b, b_in):
    if not lib.connect_material_expressions(a, a_out, b, b_in):
        unreal.log_warning("DodgeFXMaterials: wiring %s -> %s failed in %s" % (a_out, b_in, mat.get_name()))


def op(kind, a, b, x, y):
    n = node(kind, x, y)
    wire(a, "", n, "A")
    wire(b, "", n, "B")
    return n


def scalar(name, value, x, y):
    return node(unreal.MaterialExpressionScalarParameter, x, y, parameter_name=name, default_value=value)


def vector(name, value, x, y):
    return node(unreal.MaterialExpressionVectorParameter, x, y, parameter_name=name, default_value=value)


def const(value, x, y):
    return node(unreal.MaterialExpressionConstant, x, y, r=value)


def one_input(kind, a, x, y, **props):
    n = node(kind, x, y, **props)
    wire(a, "", n, "")
    return n


def facing(x, y):
    """saturate(dot(vertex normal, camera vector))"""
    normal = node(unreal.MaterialExpressionVertexNormalWS, x - 300, y)
    camera = node(unreal.MaterialExpressionCameraVectorWS, x - 300, y + 100)
    dot = op(unreal.MaterialExpressionDotProduct, normal, camera, x - 100, y)
    return one_input(unreal.MaterialExpressionSaturate, dot, x, y)


def depth_fade(distance_param, x, y):
    fade = node(unreal.MaterialExpressionDepthFade, x, y)
    wire(distance_param, "", fade, "FadeDistance")
    return fade


def finish():
    lib.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    unreal.log("DodgeFXMaterials: made " + mat.get_path_name())


# ---- M_DodgeGlow ----
mat = fresh("M_DodgeGlow")
mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_ADDITIVE)
color = vector("Color", unreal.LinearColor(1.0, 0.6, 0.25, 1.0), -1800, -200)
glow = scalar("Glow", 1.0, -1800, 0)
fade = scalar("Fade", 1.0, -1800, 100)
softness = scalar("Softness", 2.0, -1800, 200)
white_core = scalar("WhiteCore", 0.0, -1800, 300)
radial = scalar("Radial", 0.0, -1800, 400)
fade_distance = scalar("FadeDistance", 20.0, -1800, 500)

face = facing(-1400, 600)
world = node(unreal.MaterialExpressionWorldPosition, -1700, 800)
centre = node(unreal.MaterialExpressionObjectPositionWS, -1700, 900)
offset = op(unreal.MaterialExpressionSubtract, world, centre, -1500, 850)
distance = one_input(unreal.MaterialExpressionLength, offset, -1350, 850)
radius = node(unreal.MaterialExpressionObjectRadius, -1350, 950)
ratio = op(unreal.MaterialExpressionDivide, distance, radius, -1200, 850)
inside = one_input(unreal.MaterialExpressionOneMinus, ratio, -1050, 850)
inside = one_input(unreal.MaterialExpressionSaturate, inside, -950, 850)
mask = node(unreal.MaterialExpressionLinearInterpolate, -800, 700)
wire(face, "", mask, "A")
wire(inside, "", mask, "B")
wire(radial, "", mask, "Alpha")
safe = op(unreal.MaterialExpressionMax, mask, const(0.0001, -800, 850), -650, 700)
g = node(unreal.MaterialExpressionPower, -500, 700)
wire(safe, "", g, "Base")
wire(softness, "", g, "Exponent")
g2 = op(unreal.MaterialExpressionMultiply, g, g, -350, 800)
whiten = one_input(unreal.MaterialExpressionSaturate, op(unreal.MaterialExpressionMultiply, g2, white_core, -250, 800), -150, 800)
tint = node(unreal.MaterialExpressionLinearInterpolate, -100, -100)
wire(color, "", tint, "A")
wire(node(unreal.MaterialExpressionConstant3Vector, -300, -50, constant=unreal.LinearColor(1.0, 1.0, 1.0, 1.0)), "", tint, "B")
wire(whiten, "", tint, "Alpha")
vertex = node(unreal.MaterialExpressionVertexColor, -600, 300)
alpha = op(unreal.MaterialExpressionMultiply, g, glow, -350, 300)
alpha = op(unreal.MaterialExpressionMultiply, alpha, fade, -250, 300)
va = node(unreal.MaterialExpressionMultiply, -150, 300)
wire(alpha, "", va, "A")
wire(vertex, "A", va, "B")
alpha = va
soft_edge = depth_fade(fade_distance, -350, 500)
alpha = op(unreal.MaterialExpressionMultiply, alpha, soft_edge, -50, 300)
rgb = op(unreal.MaterialExpressionMultiply, tint, vertex, 50, -100)
emissive = op(unreal.MaterialExpressionMultiply, rgb, alpha, 200, 100)
lib.connect_material_property(emissive, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
finish()

# ---- M_DodgeAura ----
mat = fresh("M_DodgeAura")
mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_ADDITIVE)
mat.set_editor_property("used_with_skeletal_mesh", True)
color = vector("Color", unreal.LinearColor(1.0, 0.35, 0.1, 1.0), -1800, -200)
glow = scalar("Glow", 1.0, -1800, 0)
fade = scalar("Fade", 1.0, -1800, 100)
rim_power = scalar("RimPower", 2.5, -1800, 200)
core = scalar("Core", 0.05, -1800, 300)
mask_top = scalar("MaskTopZ", 100000.0, -1800, 400)
mask_soft = scalar("MaskSoft", 40.0, -1800, 500)
band_scale = scalar("BandScale", 0.06, -1800, 600)
band_speed = scalar("BandSpeed", 5.0, -1800, 700)
band_amount = scalar("BandAmount", 0.5, -1800, 800)

fresnel = node(unreal.MaterialExpressionFresnel, -1400, 200, base_reflect_fraction=0.0)
wire(rim_power, "", fresnel, "ExponentIn")
rim = op(unreal.MaterialExpressionAdd, fresnel, core, -1250, 200)

world = node(unreal.MaterialExpressionWorldPosition, -1800, 950)
wz = node(unreal.MaterialExpressionComponentMask, -1600, 950, r=False, g=False, b=True, a=False)
wire(world, "", wz, "")
wx = node(unreal.MaterialExpressionComponentMask, -1600, 1050, r=True, g=True, b=False, a=False)
wire(world, "", wx, "")
wxs = node(unreal.MaterialExpressionDotProduct, -1450, 1050)
wire(wx, "", wxs, "A")
wire(node(unreal.MaterialExpressionConstant2Vector, -1600, 1150, r=0.35, g=0.27), "", wxs, "B")
# Height mask: 1 below MaskTopZ, fading to 0 over MaskSoft above it.
below = op(unreal.MaterialExpressionSubtract, mask_top, wz, -1400, 450)
height = one_input(unreal.MaterialExpressionSaturate, op(unreal.MaterialExpressionDivide, below, mask_soft, -1250, 450), -1100, 450)
# Bands rising: 0.5 + 0.5 sin(z * scale + xy - t * speed)
phase = op(unreal.MaterialExpressionAdd, wz, wxs, -1300, 950)
phase = op(unreal.MaterialExpressionMultiply, phase, band_scale, -1150, 950)
time = node(unreal.MaterialExpressionTime, -1300, 1150)
moving = op(unreal.MaterialExpressionMultiply, time, band_speed, -1150, 1150)
phase = op(unreal.MaterialExpressionSubtract, phase, moving, -1000, 1000)
sine = one_input(unreal.MaterialExpressionSine, phase, -850, 1000, period=6.2832)
wave = op(unreal.MaterialExpressionAdd, op(unreal.MaterialExpressionMultiply, sine, const(0.5, -850, 1100), -700, 1000),
          const(0.5, -700, 1100), -550, 1000)
bands = node(unreal.MaterialExpressionLinearInterpolate, -400, 900, const_a=1.0)
wire(wave, "", bands, "B")
wire(band_amount, "", bands, "Alpha")
tinted = op(unreal.MaterialExpressionMultiply, op(unreal.MaterialExpressionMultiply, color, glow, -1200, -100), fade, -1000, -100)
shell = op(unreal.MaterialExpressionMultiply, rim, height, -900, 300)
shell = op(unreal.MaterialExpressionMultiply, shell, bands, -250, 400)
lib.connect_material_property(op(unreal.MaterialExpressionMultiply, tinted, shell, -100, 100), "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
finish()

# ---- M_DodgeSmoke ----
mat = fresh("M_DodgeSmoke")
mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
color = vector("Color", unreal.LinearColor(0.3, 0.3, 0.32, 1.0), -1600, -200)
opacity = scalar("Opacity", 0.5, -1600, 0)
softness = scalar("Softness", 1.5, -1600, 100)
fade_distance = scalar("FadeDistance", 40.0, -1600, 200)
face = facing(-1200, 300)
g = node(unreal.MaterialExpressionPower, -1000, 300)
wire(op(unreal.MaterialExpressionMax, face, const(0.0001, -1100, 400), -1050, 350), "", g, "Base")
wire(softness, "", g, "Exponent")
normal = node(unreal.MaterialExpressionVertexNormalWS, -1300, -50)
nz = node(unreal.MaterialExpressionComponentMask, -1150, -50, r=False, g=False, b=True, a=False)
wire(normal, "", nz, "")
lit = op(unreal.MaterialExpressionAdd, op(unreal.MaterialExpressionMultiply, one_input(unreal.MaterialExpressionSaturate, nz, -1000, -50),
                                          const(0.6, -1000, 50), -850, -50), const(0.55, -850, 50), -700, -50)
lib.connect_material_property(op(unreal.MaterialExpressionMultiply, color, lit, -500, -100), "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
vertex = node(unreal.MaterialExpressionVertexColor, -1000, 500)
a = op(unreal.MaterialExpressionMultiply, g, opacity, -800, 300)
va = node(unreal.MaterialExpressionMultiply, -650, 300)
wire(a, "", va, "A")
wire(vertex, "A", va, "B")
a = va
a = op(unreal.MaterialExpressionMultiply, a, depth_fade(fade_distance, -800, 450), -500, 300)
lib.connect_material_property(a, "", unreal.MaterialProperty.MP_OPACITY)
finish()
