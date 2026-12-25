"""
Builds the materials of the arena-look pass in /Game/Dodge/Materials (new assets only):

  M_DodgeNinja   the thrower's Mixamo textures (Ch24_1001_*), recoloured per ninja so they read as different ranks.
                 The suit's two cloth tones (the lighter suit and the darker wraps, straps and hood) are found from
                 the colour map's brightness, skin from its warmth (red well above blue), and each cloth tone is
                 replaced by a colour of the instance's choosing, keeping the map's folds and stitching:
                   SuitColor, StrapColor   the new albedo of the light and the dark cloth
                   SuitRef, StrapRef       the map's mean brightness (linear) of each cloth tone (0.047, 0.0145)
                   StrapLow, StrapHigh     the brightness range that blends dark cloth into light (0.022 .. 0.034)
                   Recolor                 0 shows the original texture, 1 the new colours
                   ClothRoughness, SkinRoughness, Sheen (a faint silk rim on the cloth)
  M_DodgeGrime   a deferred decal: soft-edged stains, moss and wear on the floor. Color, Opacity, Roughness,
                 Softness (how far in from the edge it fades), PatternScale (cm), PatternAmount, PatternBias.
                 The pattern is the Megascans mossy boulder's colour map, projected from above in world space at
                 two scales, so no two stains look alike.

Run it (shaders compile, so it needs a renderer):
  UnrealEditor Dodge.uproject -run=pythonscript -script="$PWD/Tools/make_arena_look_materials.py" -unattended -nosplash -nosound -AllowCommandletRendering
Writes Saved/arena_look_materials.txt.
"""

import os
import unreal

FOLDER = "/Game/Dodge/Materials"
NINJA = "/Game/Dodge/Ninja/"
lib = unreal.MaterialEditingLibrary
assets = unreal.AssetToolsHelpers.get_asset_tools()
REPORT = []


def log(text):
    unreal.log("DodgeArenaLook: " + text)
    REPORT.append(text)


def fresh_material(name):
    path = FOLDER + "/" + name
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        unreal.EditorAssetLibrary.delete_asset(path)
    return assets.create_asset(name, FOLDER, unreal.Material, unreal.MaterialFactoryNew())


def node(mat, kind, x, y):
    return lib.create_material_expression(mat, kind, x, y)


def wire(a, a_out, b, b_in):
    if not lib.connect_material_expressions(a, a_out, b, b_in):
        log("wiring failed: %s.%s -> %s.%s" % (a.get_name(), a_out, b.get_name(), b_in))


def scalar(mat, name, default, x, y):
    n = node(mat, unreal.MaterialExpressionScalarParameter, x, y)
    n.set_editor_property("parameter_name", name)
    n.set_editor_property("default_value", default)
    return n


def vector(mat, name, default, x, y):
    n = node(mat, unreal.MaterialExpressionVectorParameter, x, y)
    n.set_editor_property("parameter_name", name)
    n.set_editor_property("default_value", unreal.LinearColor(*default))
    return n


def const(mat, value, x, y):
    n = node(mat, unreal.MaterialExpressionConstant, x, y)
    n.set_editor_property("r", value)
    return n


def const3(mat, value, x, y):
    n = node(mat, unreal.MaterialExpressionConstant3Vector, x, y)
    n.set_editor_property("constant", unreal.LinearColor(value[0], value[1], value[2], 1.0))
    return n


def op(mat, kind, a, b, x, y, a_out="", b_out=""):
    n = node(mat, kind, x, y)
    wire(a, a_out, n, "A")
    wire(b, b_out, n, "B")
    return n


def mul(mat, a, b, x, y, a_out="", b_out=""):
    return op(mat, unreal.MaterialExpressionMultiply, a, b, x, y, a_out, b_out)


def add(mat, a, b, x, y, a_out="", b_out=""):
    return op(mat, unreal.MaterialExpressionAdd, a, b, x, y, a_out, b_out)


def sub(mat, a, b, x, y, a_out="", b_out=""):
    return op(mat, unreal.MaterialExpressionSubtract, a, b, x, y, a_out, b_out)


def div(mat, a, b, x, y, a_out="", b_out=""):
    return op(mat, unreal.MaterialExpressionDivide, a, b, x, y, a_out, b_out)


def lerp(mat, a, b, alpha, x, y, a_out="", b_out="", alpha_out=""):
    n = node(mat, unreal.MaterialExpressionLinearInterpolate, x, y)
    wire(a, a_out, n, "A")
    wire(b, b_out, n, "B")
    wire(alpha, alpha_out, n, "Alpha")
    return n


def saturate(mat, a, x, y, a_out=""):
    n = node(mat, unreal.MaterialExpressionSaturate, x, y)
    wire(a, a_out, n, "")
    return n


def mask(mat, source, channels, x, y, out=""):
    n = node(mat, unreal.MaterialExpressionComponentMask, x, y)
    for c in "rgba":
        n.set_editor_property(c, c in channels)
    wire(source, out, n, "")
    return n


def sampler_for(texture):
    compression = texture.get_editor_property("compression_settings")
    if compression == unreal.TextureCompressionSettings.TC_NORMALMAP:
        return unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL
    if compression in (unreal.TextureCompressionSettings.TC_GRAYSCALE, unreal.TextureCompressionSettings.TC_ALPHA):
        return unreal.MaterialSamplerType.SAMPLERTYPE_GRAYSCALE if texture.get_editor_property("srgb") \
            else unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_GRAYSCALE
    if compression == unreal.TextureCompressionSettings.TC_MASKS or not texture.get_editor_property("srgb"):
        return unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR
    return unreal.MaterialSamplerType.SAMPLERTYPE_COLOR


def texture(mat, name, path, x, y, uv=None):
    tex = unreal.load_asset(path)
    n = node(mat, unreal.MaterialExpressionTextureSampleParameter2D, x, y)
    n.set_editor_property("parameter_name", name)
    if tex:
        n.set_editor_property("texture", tex)
        n.set_editor_property("sampler_type", sampler_for(tex))
        log("%s: %s, compression %s, srgb %s" % (name, path, tex.get_editor_property("compression_settings"),
                                                tex.get_editor_property("srgb")))
    else:
        log("MISSING texture " + path)
    if uv is not None:
        wire(uv, "", n, "UVs")
    return n


def build_ninja():
    mat = fresh_material("M_DodgeNinja")
    mat.set_editor_property("used_with_skeletal_mesh", True)
    diffuse = texture(mat, "DiffuseMap", NINJA + "Ch24_1001_Diffuse", -2600, -400)
    normal = texture(mat, "NormalMap", NINJA + "Ch24_1001_Normal", -1200, 300)
    gloss = texture(mat, "GlossMap", NINJA + "Ch24_1001_Glossiness", -2600, 500)

    rgb = mask(mat, diffuse, "rgb", -2350, -400, "RGB")
    red = mask(mat, diffuse, "r", -2350, -250, "RGB")
    blue = mask(mat, diffuse, "b", -2350, -150, "RGB")
    # Skin: warm (red well above blue). Cloth: everything else.
    warmth = sub(mat, red, blue, -2200, -200)
    skin = saturate(mat, mul(mat, sub(mat, warmth, const(mat, 0.04, -2200, -80), -2050, -150), const(mat, 20.0, -2050, -40), -1900, -150),
                    -1750, -150)

    # Brightness, and how much of the dark cloth tone it is.
    dot = node(mat, unreal.MaterialExpressionDotProduct, -2200, -500)
    wire(rgb, "", dot, "A")
    wire(const3(mat, (0.3, 0.59, 0.11), -2350, -560), "", dot, "B")
    low = scalar(mat, "StrapLow", 0.022, -2200, -700)
    high = scalar(mat, "StrapHigh", 0.034, -2200, -620)
    light = saturate(mat, div(mat, sub(mat, dot, low, -2000, -600), sub(mat, high, low, -2000, -700), -1850, -650), -1700, -650)
    one = const(mat, 1.0, -1700, -760)
    strap = sub(mat, one, light, -1550, -700)

    suit_ref = scalar(mat, "SuitRef", 0.047, -1550, -900)
    strap_ref = scalar(mat, "StrapRef", 0.0145, -1550, -820)
    ref = lerp(mat, suit_ref, strap_ref, strap, -1400, -850)
    detail = div(mat, dot, ref, -1250, -600)
    # Keep the folds but not the extremes (stitching highlights, the darkest creases).
    detail = node_clamp(mat, detail, 0.35, 1.8, -1100, -600)
    suit = vector(mat, "SuitColor", (0.05, 0.045, 0.07, 1.0), -1550, -1100)
    straps = vector(mat, "StrapColor", (0.015, 0.012, 0.02, 1.0), -1550, -1000)
    tint = lerp(mat, suit, straps, strap, -1250, -1000)
    cloth = mul(mat, tint, detail, -950, -800)
    recolored = lerp(mat, cloth, rgb, skin, -800, -600)
    amount = scalar(mat, "Recolor", 1.0, -950, -450)
    base = lerp(mat, rgb, recolored, amount, -650, -500)
    lib.connect_material_property(base, "", unreal.MaterialProperty.MP_BASE_COLOR)

    lib.connect_material_property(normal, "RGB", unreal.MaterialProperty.MP_NORMAL)

    cloth_rough = scalar(mat, "ClothRoughness", 0.78, -1200, 600)
    skin_gloss = mask(mat, gloss, "r", -2350, 500, "RGB")
    skin_rough_base = scalar(mat, "SkinRoughness", 0.55, -1900, 650)
    skin_rough = lerp(mat, skin_rough_base, mul(mat, skin_rough_base, const(mat, 0.7, -1900, 760), -1750, 700), skin_gloss, -1600, 600)
    rough = lerp(mat, cloth_rough, skin_rough, skin, -1000, 600)
    lib.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)

    # A faint sheen at grazing angles on the cloth (silk-like), so dark suits keep their silhouette at night.
    fresnel = node(mat, unreal.MaterialExpressionFresnel, -1200, 900)
    sheen = scalar(mat, "Sheen", 0.0, -1200, 1000)
    rim = mul(mat, mul(mat, fresnel, sheen, -1000, 950), tint, -850, 950)
    rim = mul(mat, rim, sub(mat, one, skin, -1000, 1050), -700, 950)
    lib.connect_material_property(rim, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    lib.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    log("made " + mat.get_path_name())


def node_clamp(mat, a, lo, hi, x, y):
    n = node(mat, unreal.MaterialExpressionClamp, x, y)
    n.set_editor_property("min_default", lo)
    n.set_editor_property("max_default", hi)
    wire(a, "", n, "")
    return n


PATTERN = "/Game/Dodge/Fab/mossy_boulder/Textures/Japanese_Mossy_Boulder_veqhehl_Mid_2K_BaseColor"


def build_grime():
    mat = fresh_material("M_DodgeGrime")
    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_DEFERRED_DECAL)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)

    world = node(mat, unreal.MaterialExpressionWorldPosition, -2400, 0)
    xy = mask(mat, world, "rg", -2250, 0)
    scale = scalar(mat, "PatternScale", 400.0, -2250, 120)
    uv_a = div(mat, xy, scale, -2100, 40)
    uv_b = mul(mat, uv_a, const(mat, 0.37, -2100, 160), -1950, 120)
    tex_a = texture(mat, "PatternMap", PATTERN, -1800, -100, uv_a)
    tex_b = node(mat, unreal.MaterialExpressionTextureSampleParameter2D, -1800, 200)
    tex_b.set_editor_property("parameter_name", "PatternMap")
    tex_b.set_editor_property("texture", unreal.load_asset(PATTERN))
    tex_b.set_editor_property("sampler_type", sampler_for(unreal.load_asset(PATTERN)))
    wire(uv_b, "", tex_b, "UVs")
    a = mask(mat, tex_a, "g", -1600, -100, "RGB")
    b = mask(mat, tex_b, "g", -1600, 200, "RGB")
    pattern = mul(mat, mul(mat, a, b, -1450, 50), const(mat, 9.0, -1450, 150), -1300, 50)
    bias = scalar(mat, "PatternBias", 0.0, -1300, 200)
    pattern = saturate(mat, add(mat, pattern, bias, -1150, 100), -1000, 100)
    amount = scalar(mat, "PatternAmount", 0.7, -1000, 220)
    one = const(mat, 1.0, -1000, -50)
    pattern = lerp(mat, one, pattern, amount, -850, 100)

    # A soft round edge: full in the middle, fading to nothing at the decal's rim.
    coords = node(mat, unreal.MaterialExpressionTextureCoordinate, -2400, 500)
    centred = sub(mat, coords, const(mat, 0.5, -2250, 600), -2200, 500)
    dist = node(mat, unreal.MaterialExpressionLength, -2050, 500)
    wire(centred, "", dist, "")
    dist = mul(mat, dist, const(mat, 2.0, -2050, 600), -1900, 500)
    soft = scalar(mat, "Softness", 0.6, -1900, 650)
    edge = saturate(mat, div(mat, sub(mat, one, dist, -1750, 500), soft, -1600, 550), -1450, 550)
    edge = mul(mat, edge, edge, -1300, 550)
    opacity = scalar(mat, "Opacity", 0.5, -1300, 700)
    alpha = mul(mat, mul(mat, edge, pattern, -1100, 500), opacity, -950, 550)
    lib.connect_material_property(alpha, "", unreal.MaterialProperty.MP_OPACITY)

    color = vector(mat, "Color", (0.03, 0.03, 0.025, 1.0), -1100, -400)
    shade = lerp(mat, const(mat, 0.75, -1100, -250), const(mat, 1.25, -1100, -200), a, -950, -250)
    lib.connect_material_property(mul(mat, color, shade, -800, -350), "", unreal.MaterialProperty.MP_BASE_COLOR)
    lib.connect_material_property(scalar(mat, "Roughness", 0.9, -800, -150), "", unreal.MaterialProperty.MP_ROUGHNESS)

    lib.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    log("made " + mat.get_path_name())


try:
    build_ninja()
except Exception as error:
    log("FAILED ninja: %s" % error)
try:
    build_grime()
except Exception as error:
    log("FAILED grime: %s" % error)

project = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
with open(os.path.join(project, "Saved", "arena_look_materials.txt"), "w") as out:
    out.write("\n".join(REPORT) + "\nDONE\n")
