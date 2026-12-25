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

  M_DodgeCourtFloor  level 1's paving without its visible repeat (see build_court_floor).

Run it (shaders compile, so it needs a renderer); DODGE_MATERIALS=CourtFloor (or Ninja, Grime, comma-separated)
builds only those:
  UnrealEditor Dodge.uproject -run=pythonscript -script="$PWD/Tools/make_arena_look_materials.py" -unattended -nosplash -nosound -AllowCommandletRendering
Writes Saved/arena_look_materials.txt.
"""

import os
import sys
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
    if compression == unreal.TextureCompressionSettings.TC_MASKS:
        return unreal.MaterialSamplerType.SAMPLERTYPE_MASKS
    if not texture.get_editor_property("srgb"):
        return unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR
    return unreal.MaterialSamplerType.SAMPLERTYPE_COLOR


def texture(mat, name, path, x, y, uv=None, sampler=None):
    tex = unreal.load_asset(path)
    n = node(mat, unreal.MaterialExpressionTextureSampleParameter2D, x, y)
    n.set_editor_property("parameter_name", name)
    if tex:
        n.set_editor_property("texture", tex)
        n.set_editor_property("sampler_type", sampler or sampler_for(tex))
        log("%s sampler %s" % (name, n.get_editor_property("sampler_type")))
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


FLOOR_MAPS = "/Game/Dodge/Fab/shrine_stone_floor/Textures/Japanese_Shrine_Stone_Floor_tmgnacudy_2K_"


def append(mat, a, b, x, y, a_out="", b_out=""):
    n = node(mat, unreal.MaterialExpressionAppendVector, x, y)
    wire(a, a_out, n, "A")
    wire(b, b_out, n, "B")
    return n


def floor_noise(mat, position, x, y, levels=2):
    """Gradient noise (the texture-based kind: cheaper than the ALU kinds) of a world position already divided by its
    scale, 0..1."""
    n = node(mat, unreal.MaterialExpressionNoise, x, y)
    n.set_editor_property("scale", 1.0)
    n.set_editor_property("levels", levels)
    n.set_editor_property("output_min", 0.0)
    n.set_editor_property("output_max", 1.0)
    n.set_editor_property("turbulence", False)
    try:
        n.set_editor_property("noise_function", unreal.NoiseFunction.NOISEFUNCTION_GRADIENT_TEX)
    except Exception as error:
        log("noise function not set: %s" % error)
    wire(position, "", n, "World Position")
    return n


def build_court_floor():
    """M_DodgeCourtFloor: level 1's paving (Temple_Paving's Field and Path slots), the photographed shrine stone
    without its visible repeat. Two samples of the same maps, the second turned 90 degrees, a little smaller and
    shifted (VariantScale, VariantOffset) and tinted as a second stone (VariantTint), blended by a world-space noise
    (VariantMaskScale cm, VariantGain, VariantBias) and by the two samples' AO (BlendHeight), so the change between
    them follows the slabs' edges instead of a soft cross-fade. Over that: a broad warm/cool tint and a brightness
    drift from the mossy boulder's colour map projected huge from above (TintScale cm, TintVariation, TintWarm,
    TintCool, BrightVariation), roughness drifting with it (RoughLow, RoughHigh: polished and dusty patches), and
    darker joints (JointGrime). The rest as M_DodgeTemplePBR: Tint, Desaturation, VertexColorAmount, MacroAmount,
    MacroScale, MacroMean, NormalStrength, RoughnessScale, AOAmount. UVs are the mesh's (metres) times UVScale."""
    mat = fresh_material("M_DodgeCourtFloor")
    mat.set_editor_property("used_with_instanced_static_meshes", True)
    base_tex = FLOOR_MAPS + "BaseColor"
    normal_tex = FLOOR_MAPS + "Normal"
    rough_tex = FLOOR_MAPS + "Roughness"
    ao_tex = FLOOR_MAPS + "AO"

    coords = node(mat, unreal.MaterialExpressionTextureCoordinate, -3400, 0)
    uv = mul(mat, coords, scalar(mat, "UVScale", 0.4, -3400, 120), -3250, 40)
    # The second sample: (u, v) -> (v, -u), scaled and shifted.
    u = mask(mat, uv, "r", -3100, 200)
    v = mask(mat, uv, "g", -3100, 300)
    neg_u = mul(mat, u, const(mat, -1.0, -3100, 380), -2950, 250)
    turned = append(mat, v, neg_u, -2800, 250)
    uv_b = add(mat, mul(mat, turned, scalar(mat, "VariantScale", 0.93, -2800, 360), -2650, 280),
               mask(mat, vector(mat, "VariantOffset", (0.37, 0.71, 0.0, 0.0), -2800, 450), "rg", -2650, 420), -2500, 320)

    base_a = texture(mat, "BaseColorMap", base_tex, -2300, -700, uv)
    base_b = texture(mat, "BaseColorMap", base_tex, -2300, -450, uv_b)
    normal_a = texture(mat, "NormalMap", normal_tex, -2300, 100, uv)
    normal_b = texture(mat, "NormalMap", normal_tex, -2300, 350, uv_b)
    rough_a = texture(mat, "RoughnessMap", rough_tex, -2300, 650, uv, sampler=unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    rough_b = texture(mat, "RoughnessMap", rough_tex, -2300, 900, uv_b, sampler=unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    ao_a = texture(mat, "AOMap", ao_tex, -2300, 1200, uv, sampler=unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    ao_b = texture(mat, "AOMap", ao_tex, -2300, 1450, uv_b, sampler=unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    ao_a_r = mask(mat, ao_a, "r", -2050, 1200, "RGB")
    ao_b_r = mask(mat, ao_b, "r", -2050, 1450, "RGB")

    # Which stone shows: alpha 0 = the first sample, 1 = the turned one.
    world = node(mat, unreal.MaterialExpressionWorldPosition, -3400, 1700)
    variant_pos = div(mat, world, scalar(mat, "VariantMaskScale", 650.0, -3250, 1800), -3100, 1750)
    n_variant = floor_noise(mat, variant_pos, -2950, 1750, 3)
    half = const(mat, 0.5, -2800, 1650)
    h = mul(mat, sub(mat, n_variant, half, -2800, 1750), scalar(mat, "VariantGain", 5.0, -2800, 1850), -2650, 1750)
    h = add(mat, h, scalar(mat, "VariantBias", 0.0, -2650, 1850), -2500, 1750)
    h = add(mat, h, mul(mat, sub(mat, ao_b_r, ao_a_r, -1900, 1350), scalar(mat, "BlendHeight", 1.2, -1900, 1500), -1750, 1400),
            -1600, 1600)
    alpha = saturate(mat, add(mat, mul(mat, h, scalar(mat, "BlendSharpness", 3.0, -1450, 1700), -1450, 1600), half, -1300, 1600),
                     -1150, 1600)

    # Colour.
    desat_amount = scalar(mat, "Desaturation", 0.85, -2050, -850)
    desat_a = node(mat, unreal.MaterialExpressionDesaturation, -2000, -700)
    wire(base_a, "RGB", desat_a, "")
    wire(desat_amount, "", desat_a, "Fraction")
    desat_b = node(mat, unreal.MaterialExpressionDesaturation, -2000, -450)
    wire(base_b, "RGB", desat_b, "")
    wire(desat_amount, "", desat_b, "Fraction")
    tinted_b = mul(mat, desat_b, vector(mat, "VariantTint", (1.06, 1.0, 0.92, 1.0), -2000, -350), -1850, -450)
    base = lerp(mat, desat_a, tinted_b, alpha, -1700, -600)
    base = mul(mat, base, vector(mat, "Tint", (1.0, 1.0, 1.0, 1.0), -1700, -750), -1550, -650)
    one = const(mat, 1.0, -1700, -880)
    vertex = node(mat, unreal.MaterialExpressionVertexColor, -1700, -500)
    base = mul(mat, base, lerp(mat, one, vertex, scalar(mat, "VertexColorAmount", 1.0, -1550, -450), -1400, -500), -1250, -650)

    # The same map's brightness sampled MacroScale times larger (as M_DodgeTemplePBR).
    macro_uv = mul(mat, uv, scalar(mat, "MacroScale", 0.17, -2450, -1000), -2300, -1000)
    macro = texture(mat, "BaseColorMap", base_tex, -2150, -1100, macro_uv)
    macro_grey = node(mat, unreal.MaterialExpressionDesaturation, -1950, -1100)
    wire(macro, "RGB", macro_grey, "")
    wire(one, "", macro_grey, "Fraction")
    macro_k = div(mat, mask(mat, macro_grey, "r", -1800, -1100), scalar(mat, "MacroMean", 0.25, -1800, -1000), -1650, -1100)
    macro_k = lerp(mat, one, macro_k, scalar(mat, "MacroAmount", 0.35, -1650, -1000), -1500, -1100)
    base = mul(mat, base, macro_k, -1100, -700)

    # Broad drifts: the boulder's colour map, huge, from above (r: warm/cool, g: brightness, b: roughness).
    xy = mask(mat, world, "rg", -3250, 2100)
    drift_uv = div(mat, xy, scalar(mat, "TintScale", 2400.0, -3250, 2200), -3100, 2150)
    drift = texture(mat, "DriftMap", PATTERN, -2950, 2150, drift_uv)
    drift_uv2 = mul(mat, append(mat, mask(mat, drift_uv, "g", -2950, 2400), mask(mat, drift_uv, "r", -2950, 2480), -2800, 2420),
                    const(mat, -2.3, -2800, 2520), -2650, 2450)
    drift2 = texture(mat, "DriftMap", PATTERN, -2500, 2450, drift_uv2)
    drift_mean = const(mat, 0.25, -2350, 2300)

    def centred(sample, channel, x, y):
        # (value / mean - 1): about -1..1 round 0.
        return sub(mat, div(mat, mask(mat, sample, channel, x, y, "RGB"), drift_mean, x + 150, y), one, x + 300, y)

    warm_k = saturate(mat, add(mat, mul(mat, centred(drift, "r", -2350, 2100), const(mat, 1.2, -1900, 2200), -1750, 2100), half,
                               -1600, 2100), -1450, 2100)
    tint_mix = lerp(mat, vector(mat, "TintCool", (0.94, 0.98, 1.05, 1.0), -1450, 1950), vector(mat, "TintWarm", (1.06, 1.0, 0.9, 1.0),
                                                                                              -1450, 2000), warm_k, -1300, 2050)
    tint_mix = lerp(mat, one, tint_mix, scalar(mat, "TintVariation", 1.0, -1300, 2150), -1150, 2050)
    bright = add(mat, one, mul(mat, add(mat, centred(drift, "g", -2350, 2300), centred(drift2, "g", -2350, 2500), -1900, 2400),
                               scalar(mat, "BrightVariation", 0.06, -1900, 2500), -1750, 2400), -1600, 2400)
    bright = node_clamp(mat, bright, 0.75, 1.25, -1450, 2400)
    base = mul(mat, base, mul(mat, tint_mix, bright, -1000, 2200), -950, -700)

    # Darker joints.
    ao_mix = lerp(mat, ao_a_r, ao_b_r, alpha, -1000, 1300)
    grime = lerp(mat, one, ao_mix, scalar(mat, "JointGrime", 0.3, -1000, 1450), -850, 1350)
    base = mul(mat, base, grime, -800, -700)
    lib.connect_material_property(base, "", unreal.MaterialProperty.MP_BASE_COLOR)

    # Normal: the turned sample's x and y turned back.
    nb_r = mask(mat, normal_b, "r", -2050, 350, "RGB")
    nb_g = mask(mat, normal_b, "g", -2050, 430, "RGB")
    nb_b = mask(mat, normal_b, "b", -2050, 510, "RGB")
    nb = append(mat, append(mat, mul(mat, nb_g, const(mat, -1.0, -1900, 470), -1750, 400), nb_r, -1600, 400), nb_b, -1450, 450)
    normal = lerp(mat, mask(mat, normal_a, "rgb", -2050, 100, "RGB"), nb, alpha, -1300, 200)
    flat = const3(mat, (0.0, 0.0, 1.0), -1300, 50)
    normal = lerp(mat, flat, normal, scalar(mat, "NormalStrength", 1.0, -1150, 300), -1000, 150)
    lib.connect_material_property(normal, "", unreal.MaterialProperty.MP_NORMAL)

    # Roughness: the maps, times RoughnessScale, drifting between RoughLow and RoughHigh.
    rough = lerp(mat, mask(mat, rough_a, "r", -2050, 650, "RGB"), mask(mat, rough_b, "r", -2050, 900, "RGB"), alpha, -1700, 750)
    rough = mul(mat, rough, scalar(mat, "RoughnessScale", 1.0, -1700, 850), -1550, 750)
    rough_k = saturate(mat, add(mat, mul(mat, centred(drift2, "b", -2350, 2700), const(mat, 1.5, -1900, 2800), -1750, 2700), half,
                                -1600, 2700), -1450, 2700)
    rough_k = lerp(mat, scalar(mat, "RoughLow", 0.8, -1450, 2800), scalar(mat, "RoughHigh", 1.1, -1450, 2900), rough_k, -1300, 2800)
    rough = saturate(mat, mul(mat, rough, rough_k, -1150, 800), -1000, 800)
    lib.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)

    ao = lerp(mat, one, ao_mix, scalar(mat, "AOAmount", 1.0, -850, 1500), -700, 1450)
    lib.connect_material_property(ao, "", unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)

    lib.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    log("made " + mat.get_path_name())


# Which to build: DODGE_MATERIALS="CourtFloor,Grime" (environment) or names after the script; all by default.
BUILDERS = {"Ninja": build_ninja, "Grime": build_grime, "CourtFloor": build_court_floor}
wanted = [a for a in sys.argv[1:] if not a.endswith(".py")] or \
    [w for w in os.environ.get("DODGE_MATERIALS", "").split(",") if w] or list(BUILDERS)
for name in wanted:
    try:
        BUILDERS[name]()
    except Exception as error:
        log("FAILED %s: %s" % (name, error))

project = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
with open(os.path.join(project, "Saved", "arena_look_materials.txt"), "w") as out:
    out.write("\n".join(REPORT) + "\nDONE\n")
