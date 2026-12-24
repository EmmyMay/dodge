"""
Builds Level 2's materials in /Game/Dodge/Level2 (the frozen pass).

  M_SnowPBR / M_SnowPBRTwoSided   M_DodgeTemplePBR's graph (photographed maps, see Tools/make_temple_materials.py)
                                  with a snow layer on top.
  M_SnowLit                       M_DodgeTemple's plain graph (Color, vertex colour, mottle, triplanar weathering)
                                  with the same snow layer. Glow makes it emissive (embers).
  M_Ice                           glassy blue ice: streaked, glinting, glowing faintly at its rim.
  M_NightSky                      unlit sky dome (Is Sky): a gradient, stars, the moon and its halo.
  M_IceTelegraph                  unlit translucent: Color * Glow, Opacity * vertex alpha (the icicles' rings and
                                  shadows on the snow; FX_SoftDisc and FX_Annulus carry the alpha).

The snow layer (both lit graphs): snow lies where the surface faces up (the vertex normal's Z, in world space, so it
follows however the mesh is turned), as far as the vertex alpha allows, broken up by world-space noise:

  slope = saturate((normal.z - SnowSlope) / SnowSoftness)
  raw   = slope * lerp(1, vertex alpha, SnowUseVertexAlpha) * SnowAmount  (+ (1 - AO map) * SnowCavity on PBR)
  mask  = saturate((raw + (noise(world / SnowNoiseScale) - 0.5) * SnowNoise - SnowThreshold) * SnowContrast)

  base colour -> SnowColor * the Megascans Fresh Windswept Snow scan (Content/Dodge/Fab/Level2/snow_surface, from
  Tools/import_snow_fab.py), projected from above in world space at two scales to hide its repeats; roughness -> the
  scan's * SnowRoughness; normal -> the scan's (SnowNormalStrength) by SnowFlatten. On PBR surfaces SnowDetailSlope
  lets the surface's own normal map decide where snow settles (snow on the tops of the Megascans rocks).
  SnowTrodden packs the snow where the vertex alpha is low (a smoother, flatter path instead of bare stone).

Run it (shaders compile, so it needs a renderer):
  UnrealEditor Dodge.uproject -run=pythonscript -script="$PWD/Tools/make_snow_materials.py" -unattended -nosplash -nosound -AllowCommandletRendering
"""

import math
import os
import unreal

FOLDER = "/Game/Dodge/Level2"
lib = unreal.MaterialEditingLibrary
assets = unreal.AssetToolsHelpers.get_asset_tools()
REPORT = []


def log(text):
    unreal.log("DodgeSnowMaterials: " + text)
    REPORT.append(text)


def fresh_material(name):
    path = FOLDER + "/" + name
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        unreal.EditorAssetLibrary.delete_asset(path)
    return assets.create_asset(name, FOLDER, unreal.Material, unreal.MaterialFactoryNew())


def try_set(obj, name, value):
    try:
        obj.set_editor_property(name, value)
    except Exception as error:
        log("could not set %s: %s" % (name, error))


def node(mat, kind, x, y):
    return lib.create_material_expression(mat, kind, x, y)


def vector_param(mat, name, default, x, y):
    n = node(mat, unreal.MaterialExpressionVectorParameter, x, y)
    n.set_editor_property("parameter_name", name)
    n.set_editor_property("default_value", default)
    return n


def scalar_param(mat, name, default, x, y):
    n = node(mat, unreal.MaterialExpressionScalarParameter, x, y)
    n.set_editor_property("parameter_name", name)
    n.set_editor_property("default_value", default)
    return n


def constant(mat, value, x, y):
    n = node(mat, unreal.MaterialExpressionConstant, x, y)
    n.set_editor_property("r", value)
    return n


def constant3(mat, value, x, y):
    n = node(mat, unreal.MaterialExpressionConstant3Vector, x, y)
    n.set_editor_property("constant", unreal.LinearColor(value[0], value[1], value[2], 1.0))
    return n


def wire(a, a_out, b, b_in):
    if not lib.connect_material_expressions(a, a_out, b, b_in):
        log("wiring failed: %s.%s -> %s.%s" % (a.get_name(), a_out, b.get_name(), b_in))


def binary(mat, kind, a, b, x, y, a_out="", b_out=""):
    n = node(mat, kind, x, y)
    wire(a, a_out, n, "A")
    wire(b, b_out, n, "B")
    return n


def mul(mat, a, b, x, y, a_out="", b_out=""):
    return binary(mat, unreal.MaterialExpressionMultiply, a, b, x, y, a_out, b_out)


def add(mat, a, b, x, y, a_out="", b_out=""):
    return binary(mat, unreal.MaterialExpressionAdd, a, b, x, y, a_out, b_out)


def subtract(mat, a, b, x, y, a_out="", b_out=""):
    return binary(mat, unreal.MaterialExpressionSubtract, a, b, x, y, a_out, b_out)


def divide(mat, a, b, x, y, a_out="", b_out=""):
    return binary(mat, unreal.MaterialExpressionDivide, a, b, x, y, a_out, b_out)


def saturate(mat, a, x, y, a_out=""):
    n = node(mat, unreal.MaterialExpressionSaturate, x, y)
    wire(a, a_out, n, "")
    return n


def power(mat, a, exponent, x, y):
    n = node(mat, unreal.MaterialExpressionPower, x, y)
    wire(a, "", n, "Base")
    wire(exponent, "", n, "Exponent")
    return n


def lerp(mat, a, b, alpha, x, y, alpha_out="", a_out="", b_out=""):
    n = node(mat, unreal.MaterialExpressionLinearInterpolate, x, y)
    wire(a, a_out, n, "A")
    wire(b, b_out, n, "B")
    wire(alpha, alpha_out, n, "Alpha")
    return n


def channel(mat, source, which, x, y, out=""):
    n = node(mat, unreal.MaterialExpressionComponentMask, x, y)
    for c in "rgba":
        n.set_editor_property(c, c == which)
    wire(source, out, n, "")
    return n


# The Noise node's default, "Simplex - Texture Based", costs ~77 instructions and 4 lookups per level; the snow layer's
# broad fields (mottle, where snow settles, the scan blend, drift shading and tilt) add up to ~20 levels a pixel, most
# of level 2's base pass at 3200x1800. "Fast Gradient - 3D Texture" is ~16 instructions and 1 lookup per level and
# looks alike for these soft fields; it repeats every 16 units (16 x the field's scale: 14 m and up here), so the fine,
# view-dependent glints keep simplex (FAST=False).
FAST_NOISE = next(getattr(unreal.NoiseFunction, name) for name in ("NOISEFUNCTION_GRADIENT_TEX3D", "NOISEFUNCTION_GRADIENT_TEX_3D",
                                                                     "NOISEFUNCTION_GradientTex3D") if hasattr(unreal.NoiseFunction, name))


def noise(mat, position, x, y, levels, out_min=0.0, out_max=1.0, fast=True):
    n = node(mat, unreal.MaterialExpressionNoise, x, y)
    if fast:
        n.set_editor_property("noise_function", FAST_NOISE)
    n.set_editor_property("scale", 1.0)
    n.set_editor_property("levels", levels)
    n.set_editor_property("output_min", out_min)
    n.set_editor_property("output_max", out_max)
    n.set_editor_property("turbulence", False)
    wire(position, "", n, "World Position")
    return n


def shade_from(mat, amount_name, amount_default, scale_name, scale_default, world, x, y, levels):
    amount = scalar_param(mat, amount_name, amount_default, x - 400, y)
    scale_ = scalar_param(mat, scale_name, scale_default, x - 400, y + 100)
    value = noise(mat, divide(mat, world, scale_, x - 250, y + 50), x - 100, y + 50, levels)
    one = constant(mat, 1.0, x, y - 60)
    return lerp(mat, subtract(mat, one, amount, x + 100, y - 40), one, value, x + 250, y), value


DETAIL_TEXTURE = "/Game/Dodge/Fab/mossy_boulder/Textures/Japanese_Mossy_Boulder_veqhehl_Mid_2K_BaseColor"


def triplanar_detail(mat, world, x, y):
    """As in Tools/make_temple_materials.py: lerp(1, luminance / DetailMean, DetailAmount), projected from 3 axes."""
    texture = unreal.load_asset(DETAIL_TEXTURE)
    scale_ = scalar_param(mat, "DetailScale", 220.0, x - 900, y)
    amount = scalar_param(mat, "DetailAmount", 0.0, x - 900, y + 100)
    mean = scalar_param(mat, "DetailMean", 0.3, x - 900, y + 200)
    uvw = divide(mat, world, scale_, x - 750, y)
    normal = node(mat, unreal.MaterialExpressionVertexNormalWS, x - 900, y + 320)
    weights = node(mat, unreal.MaterialExpressionAbs, x - 750, y + 320)
    wire(normal, "", weights, "")
    weights = mul(mat, weights, weights, x - 650, y + 320)
    luma, total = None, None
    for index, (u, v, w) in enumerate((("r", "g", "b"), ("r", "b", "g"), ("g", "b", "r"))):
        mask = node(mat, unreal.MaterialExpressionComponentMask, x - 600, y + index * 150)
        for c in "rgba":
            mask.set_editor_property(c, c in (u, v))
        wire(uvw, "", mask, "")
        sample = node(mat, unreal.MaterialExpressionTextureSample, x - 450, y + index * 150)
        if texture:
            sample.set_editor_property("texture", texture)
        wire(mask, "", sample, "UVs")
        weight = channel(mat, weights, w, x - 450, y + 450 + index * 60)
        grey = node(mat, unreal.MaterialExpressionDesaturation, x - 300, y + index * 150)
        wire(sample, "RGB", grey, "")
        term = mul(mat, channel(mat, grey, "r", x - 200, y + index * 150), weight, x - 100, y + index * 150)
        luma = term if luma is None else add(mat, luma, term, x, y + index * 150)
        total = weight if total is None else add(mat, total, weight, x, y + 450 + index * 60)
    normalised = divide(mat, divide(mat, luma, total, x + 150, y), mean, x + 250, y)
    return lerp(mat, constant(mat, 1.0, x + 250, y - 80), normalised, amount, x + 400, y)


SNOW_SCAN = "/Game/Dodge/Fab/Level2/snow_surface/Textures/Fresh_Windswept_Snow_ugspafgdy_4K_"


def snow_scan(mat, kind, uv, x, y, sampler):
    """A sample of the Megascans Fresh Windswept Snow scan (Tools/import_snow_fab.py)."""
    n = node(mat, unreal.MaterialExpressionTextureSample, x, y)
    texture = unreal.load_asset(SNOW_SCAN + kind)
    if texture:
        n.set_editor_property("texture", texture)
    else:
        log("missing snow scan " + kind)
    n.set_editor_property("sampler_type", sampler)
    # Shared wrap samplers: the snow's five samples on top of a material's own maps would pass Metal's sampler limit.
    try_set(n, "sampler_source", unreal.SamplerSourceMode.SSM_WRAP_WORLD_GROUP_SETTINGS)
    wire(uv, "", n, "UVs")
    return n


def rotate2(mat, uv, degrees, x, y):
    """uv (a 2-vector) turned by degrees about the origin."""
    c, s = math.cos(math.radians(degrees)), math.sin(math.radians(degrees))
    u = channel(mat, uv, "r", x, y)
    v = channel(mat, uv, "g", x, y + 60)
    ru = add(mat, mul(mat, u, constant(mat, c, x + 100, y), x + 200, y), mul(mat, v, constant(mat, -s, x + 100, y + 60), x + 200, y + 60), x + 300, y)
    rv = add(mat, mul(mat, u, constant(mat, s, x + 100, y + 120), x + 200, y + 120), mul(mat, v, constant(mat, c, x + 100, y + 180), x + 200, y + 180),
             x + 300, y + 120)
    out = node(mat, unreal.MaterialExpressionAppendVector, x + 400, y)
    wire(ru, "", out, "A")
    wire(rv, "", out, "B")
    return out


def snow_layer(mat, base, rough, normal, world, cavity_source, x, y, detail_normal=None):
    """The snow on top: returns (base colour, roughness, normal, sparkle emissive) with the snow mixed in (see the top).

    The snow itself is the Megascans Fresh Windswept Snow scan, projected from above in world space (SnowTexScale cm
    per repeat; the scan covers 2 x 2 m). To hide its repeats, a second sample SnowMacroScale times larger and turned
    by 37 degrees is blended in by a smooth noise field (SnowMacroBlendScale cm), and the far snow fades to that big
    sample. Its colour is SnowColor * scan / SnowTexMean (the scan is near-uniform white), with only a slight broad
    brightness drift (SnowBrightnessVariation), so it stays clean and bright; its normal is the scan's, scaled by
    SnowNormalStrength, plus the broad drift tilt (SnowDriftNormal). Where the vertex alpha is low (with
    and SnowTrodden is set, the snow is packed instead of bare: a little smoother and flatter.

    SnowSparkle lights rare tiny glints (SnowSparkleScale cm, SnowSparkleThreshold) that shift with the view, so the
    snow twinkles as the camera moves. detail_normal (a tangent-space normal, e.g. a rock's normal map) lets the
    surface's own bumps decide where snow settles (SnowDetailSlope: 0 vertex normal only, 1 the detail normal)."""
    amount = scalar_param(mat, "SnowAmount", 1.0, x - 1400, y)
    slope_min = scalar_param(mat, "SnowSlope", 0.45, x - 1400, y + 100)
    softness = scalar_param(mat, "SnowSoftness", 0.35, x - 1400, y + 200)
    use_alpha = scalar_param(mat, "SnowUseVertexAlpha", 1.0, x - 1400, y + 300)
    noise_amount = scalar_param(mat, "SnowNoise", 0.6, x - 1400, y + 400)
    noise_scale = scalar_param(mat, "SnowNoiseScale", 220.0, x - 1400, y + 500)
    threshold = scalar_param(mat, "SnowThreshold", 0.35, x - 1400, y + 600)
    contrast = scalar_param(mat, "SnowContrast", 5.0, x - 1400, y + 700)
    snow_color = vector_param(mat, "SnowColor", unreal.LinearColor(0.8, 0.84, 0.9, 1.0), x - 1400, y + 800)
    snow_rough = scalar_param(mat, "SnowRoughness", 0.75, x - 1400, y + 900)
    flatten = scalar_param(mat, "SnowFlatten", 1.0, x - 1400, y + 1000)

    vertex_normal = node(mat, unreal.MaterialExpressionVertexNormalWS, x - 1200, y)
    # On a two-sided surface the back face counts as facing the other way (no snow under a roof's eaves).
    sign = node(mat, unreal.MaterialExpressionTwoSidedSign, x - 1200, y - 80)
    up = channel(mat, vertex_normal, "b", x - 1100, y)
    if detail_normal is not None:
        to_world = node(mat, unreal.MaterialExpressionTransform, x - 1300, y - 200)
        try_set(to_world, "transform_source_type", unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_TANGENT)
        try_set(to_world, "transform_type", unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
        wire(detail_normal, "", to_world, "")
        detail_up = channel(mat, to_world, "b", x - 1150, y - 200)
        up = lerp(mat, up, detail_up, scalar_param(mat, "SnowDetailSlope", 0.0, x - 1400, y - 200), x - 1000, y - 150)
    up = mul(mat, up, sign, x - 1050, y)
    slope = saturate(mat, divide(mat, subtract(mat, up, slope_min, x - 900, y), softness, x - 750, y), x - 600, y)
    vertex = node(mat, unreal.MaterialExpressionVertexColor, x - 1200, y + 250)
    one = constant(mat, 1.0, x - 1050, y + 200)
    alpha = lerp(mat, one, vertex, use_alpha, x - 900, y + 250, b_out="A")
    raw = mul(mat, mul(mat, slope, alpha, x - 450, y + 50), amount, x - 300, y + 50)
    if cavity_source is not None:
        cavity_amount = scalar_param(mat, "SnowCavity", 0.0, x - 1400, y + 1100)
        cavity = mul(mat, subtract(mat, one, cavity_source, x - 600, y + 1100), cavity_amount, x - 450, y + 1100)
        raw = add(mat, raw, mul(mat, cavity, slope, x - 300, y + 1100), x - 150, y + 1000)
    n = noise(mat, divide(mat, world, noise_scale, x - 900, y + 450), x - 750, y + 450, 4)
    half = constant(mat, 0.5, x - 600, y + 520)
    wobble = mul(mat, subtract(mat, n, half, x - 450, y + 450), noise_amount, x - 300, y + 450)
    mask = saturate(mat, mul(mat, subtract(mat, add(mat, raw, wobble, x - 150, y + 200), threshold, x, y + 200), contrast, x + 150, y + 200),
                    x + 300, y + 200)

    # The scan, from above, at two scales; the big one turned so the two never line up.
    sx, sy = x - 2600, y + 2200
    world_xy = channel_rg(mat, world, sx - 300, sy)
    tex_scale = scalar_param(mat, "SnowTexScale", 200.0, sx - 300, sy + 100)
    macro_scale = scalar_param(mat, "SnowMacroScale", 3.7, sx - 300, sy + 200)
    uv_small = divide(mat, world_xy, tex_scale, sx - 100, sy)
    uv_big = rotate2(mat, divide(mat, uv_small, macro_scale, sx, sy + 200), 37.0, sx + 100, sy + 200)
    color_small = snow_scan(mat, "BaseColor", uv_small, sx + 600, sy - 200, unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    color_big = snow_scan(mat, "BaseColor", uv_big, sx + 600, sy + 100, unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    normal_small = snow_scan(mat, "Normal", uv_small, sx + 600, sy + 400, unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    normal_big = snow_scan(mat, "Normal", uv_big, sx + 600, sy + 700, unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    rough_small = snow_scan(mat, "Roughness", uv_small, sx + 600, sy + 1000, unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    # Which sample shows: a smooth noise field, and more of the big one with distance (repeats show most far off).
    blend_scale = scalar_param(mat, "SnowMacroBlendScale", 900.0, sx + 400, sy + 1300)
    blend_noise = noise(mat, divide(mat, world, blend_scale, sx + 550, sy + 1300), sx + 700, sy + 1300, 3)
    blend = saturate(mat, mul(mat, subtract(mat, blend_noise, constant(mat, 0.5, sx + 700, sy + 1400), sx + 850, sy + 1300),
                              constant(mat, 2.2, sx + 850, sy + 1400), sx + 1000, sy + 1300), sx + 1150, sy + 1300)
    blend = mul(mat, add(mat, blend, constant(mat, 0.5, sx + 1150, sy + 1400), sx + 1250, sy + 1300), constant(mat, 0.6, sx + 1250, sy + 1400),
                sx + 1350, sy + 1300)
    camera_distance = node(mat, unreal.MaterialExpressionCameraPositionWS, sx + 400, sy + 1550)
    distance = node(mat, unreal.MaterialExpressionDistance, sx + 550, sy + 1550)
    wire(world, "", distance, "A")
    wire(camera_distance, "", distance, "B")
    far = saturate(mat, divide(mat, subtract(mat, distance, constant(mat, 2500.0, sx + 600, sy + 1650), sx + 700, sy + 1550),
                               constant(mat, 6000.0, sx + 700, sy + 1650), sx + 850, sy + 1550), sx + 1000, sy + 1550)
    blend = saturate(mat, add(mat, blend, far, sx + 1450, sy + 1400), sx + 1550, sy + 1400)
    scan_color = lerp(mat, color_small, color_big, blend, sx + 1700, sy - 100, a_out="RGB", b_out="RGB")
    scan_normal = lerp(mat, normal_small, normal_big, blend, sx + 1700, sy + 500, a_out="RGB", b_out="RGB")

    # Colour: the scan normalised to its mean, a slight broad drift in brightness, and a little grain.
    tex_mean = scalar_param(mat, "SnowTexMean", 0.75, sx + 1700, sy + 50)
    brightness = scalar_param(mat, "SnowBrightnessVariation", 0.05, sx + 1700, sy + 150)
    broad = noise(mat, divide(mat, world, constant(mat, 1700.0, sx + 1550, sy + 250), sx + 1650, sy + 250), sx + 1800, sy + 250, 3)
    drift_shade = add(mat, one, mul(mat, subtract(mat, broad, half, sx + 1950, sy + 250), mul(mat, brightness, constant(mat, 2.0, sx + 1950, sy + 350),
                                                                                         sx + 2050, sy + 350), sx + 2100, sy + 250), sx + 2200, sy + 200)
    snow = mul(mat, mul(mat, snow_color, divide(mat, scan_color, tex_mean, sx + 1900, sy - 100), sx + 2050, sy - 100), drift_shade, sx + 2300, sy - 50)

    # Packed snow where the vertex alpha is low (the trodden path), instead of bare stone.
    trodden = scalar_param(mat, "SnowTrodden", 0.0, x - 1400, y + 1200)
    packed = saturate(mat, mul(mat, subtract(mat, one, vertex, x - 950, y + 1200, b_out="A"), trodden, x - 800, y + 1200),
                      x - 650, y + 1200)
    snow = mul(mat, snow, subtract(mat, one, mul(mat, packed, constant(mat, 0.08, x - 500, y + 1260), x - 400, y + 1200), x - 300, y + 1200),
               x - 150, y + 1150)

    out_base = lerp(mat, base, snow, mask, x + 500, y)
    scan_rough = mul(mat, channel(mat, rough_small, "r", sx + 900, sy + 1000), snow_rough, sx + 1050, sy + 1000)
    scan_rough = mul(mat, scan_rough, subtract(mat, one, mul(mat, packed, constant(mat, 0.25, x - 500, y + 1320), x - 400, y + 1320), x - 300, y + 1320),
                     x - 150, y + 1300)
    out_rough = lerp(mat, rough, scan_rough, mask, x + 500, y + 300)

    # The snow's normal, in world space: the scan's (as seen from above), scaled, plus two smooth noise fields that
    # tilt it like gentle drifts; then into tangent space for the material.
    strength = scalar_param(mat, "SnowNormalStrength", 0.7, x - 1400, y + 1250)
    strength = mul(mat, strength, subtract(mat, one, mul(mat, packed, constant(mat, 0.6, x - 1200, y + 1290), x - 1100, y + 1290), x - 1000, y + 1290),
                   x - 900, y + 1250)
    drift_normal = scalar_param(mat, "SnowDriftNormal", 0.0, x - 1400, y + 1300)
    drift_scale = scalar_param(mat, "SnowDriftScale", 260.0, x - 1400, y + 1400)
    drift_uv = divide(mat, world, drift_scale, x - 900, y + 1350)
    tilt_x = mul(mat, subtract(mat, noise(mat, drift_uv, x - 750, y + 1300, 3), half, x - 600, y + 1300), drift_normal, x - 450, y + 1300)
    shifted = add(mat, drift_uv, constant3(mat, (37.0, 11.0, 5.0), x - 900, y + 1450), x - 800, y + 1450)
    tilt_y = mul(mat, subtract(mat, noise(mat, shifted, x - 750, y + 1450, 3), half, x - 600, y + 1450), drift_normal, x - 450, y + 1450)
    tilt = node(mat, unreal.MaterialExpressionAppendVector, x - 300, y + 1350)
    wire(tilt_x, "", tilt, "A")
    wire(tilt_y, "", tilt, "B")
    scan_xy = add(mat, mul(mat, channel_rg(mat, scan_normal, x - 450, y + 1550), strength, x - 300, y + 1550), tilt, x - 150, y + 1450)
    snow_normal_ws = node(mat, unreal.MaterialExpressionAppendVector, x, y + 1450)
    wire(scan_xy, "", snow_normal_ws, "A")
    wire(constant(mat, 1.0, x - 150, y + 1550), "", snow_normal_ws, "B")
    unit = node(mat, unreal.MaterialExpressionNormalize, x + 100, y + 1450)
    wire(snow_normal_ws, "", unit, "")
    to_tangent = node(mat, unreal.MaterialExpressionTransform, x + 200, y + 1450)
    try_set(to_tangent, "transform_source_type", unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD)
    try_set(to_tangent, "transform_type", unreal.MaterialVectorCoordTransform.TRANSFORM_TANGENT)
    wire(unit, "", to_tangent, "")
    out_normal = lerp(mat, normal, to_tangent, mul(mat, mask, flatten, x + 350, y + 550), x + 500, y + 500)
    # Sparkle: tiny glints where a fine noise peaks; the camera vector shifts the noise, so they twinkle.
    sparkle = scalar_param(mat, "SnowSparkle", 0.0, x - 1400, y + 1600)
    sparkle_scale = scalar_param(mat, "SnowSparkleScale", 1.6, x - 1400, y + 1700)
    sparkle_threshold = scalar_param(mat, "SnowSparkleThreshold", 0.9, x - 1400, y + 1800)
    view = mul(mat, node(mat, unreal.MaterialExpressionCameraVectorWS, x - 1200, y + 1900), constant(mat, 6.0, x - 1200, y + 1980), x - 1050, y + 1900)
    glint_uv = divide(mat, add(mat, world, view, x - 900, y + 1700), sparkle_scale, x - 750, y + 1700)
    glint = noise(mat, glint_uv, x - 600, y + 1700, 1, fast=False)
    glint = saturate(mat, mul(mat, subtract(mat, glint, sparkle_threshold, x - 450, y + 1700), constant(mat, 30.0, x - 450, y + 1800),
                              x - 300, y + 1700), x - 150, y + 1700)
    out_sparkle = mul(mat, mul(mat, mul(mat, glint, mask, x, y + 1700), sparkle, x + 150, y + 1700),
                      constant3(mat, (0.8, 0.9, 1.0), x + 150, y + 1800), x + 300, y + 1700)
    return out_base, out_rough, out_normal, out_sparkle


def channel_rg(mat, source, x, y, out=""):
    n = node(mat, unreal.MaterialExpressionComponentMask, x, y)
    for c in "rgba":
        n.set_editor_property(c, c in "rg")
    wire(source, out, n, "")
    return n


FLOOR_MAPS = "/Game/Dodge/Fab/shrine_stone_floor/Textures/Japanese_Shrine_Stone_Floor_tmgnacudy_2K_"
DEFAULT_TEXTURES = {
    "BaseColor": FLOOR_MAPS + "BaseColor",
    "Normal": "/Engine/EngineMaterials/DefaultNormal",
    "Roughness": FLOOR_MAPS + "Roughness",
    "AO": FLOOR_MAPS + "AO",
}
SAMPLERS = {
    "BaseColor": unreal.MaterialSamplerType.SAMPLERTYPE_COLOR,
    "Normal": unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL,
    "Roughness": unreal.MaterialSamplerType.SAMPLERTYPE_MASKS,
    "AO": unreal.MaterialSamplerType.SAMPLERTYPE_MASKS,
}


def texture_param(mat, kind, uv, x, y):
    n = node(mat, unreal.MaterialExpressionTextureSampleParameter2D, x, y)
    n.set_editor_property("parameter_name", kind + "Map")
    n.set_editor_property("sampler_type", SAMPLERS[kind])
    texture = unreal.load_asset(DEFAULT_TEXTURES[kind])
    if texture:
        n.set_editor_property("texture", texture)
    wire(uv, "", n, "UVs")
    return n


def build_pbr(name, two_sided):
    """M_DodgeTemplePBR's parameters (Tint, UVScale, Desaturation, MacroAmount, NormalStrength, VertexColorAmount,
    Roughness, RoughnessMapAmount, AOAmount, the four maps) plus the snow layer's."""
    mat = fresh_material(name)
    mat.set_editor_property("used_with_instanced_static_meshes", True)
    try_set(mat, "used_with_nanite", True)
    if two_sided:
        mat.set_editor_property("two_sided", True)
    coords = node(mat, unreal.MaterialExpressionTextureCoordinate, -2600, 0)
    uv = mul(mat, coords, scalar_param(mat, "UVScale", 1.0, -2600, 120), -2400, 40)
    macro_uv = mul(mat, uv, scalar_param(mat, "MacroScale", 0.17, -2600, 260), -2250, 260)
    base_map = texture_param(mat, "BaseColor", uv, -2100, -300)
    normal_map = texture_param(mat, "Normal", uv, -2100, 0)
    rough_map = texture_param(mat, "Roughness", uv, -2100, 300)
    ao_map = texture_param(mat, "AO", uv, -2100, 600)
    macro_map = node(mat, unreal.MaterialExpressionTextureSampleParameter2D, -2100, -600)
    macro_map.set_editor_property("parameter_name", "BaseColorMap")
    macro_map.set_editor_property("sampler_type", SAMPLERS["BaseColor"])
    macro_map.set_editor_property("texture", unreal.load_asset(DEFAULT_TEXTURES["BaseColor"]))
    wire(macro_uv, "", macro_map, "UVs")

    desat = node(mat, unreal.MaterialExpressionDesaturation, -1750, -350)
    wire(base_map, "RGB", desat, "")
    wire(scalar_param(mat, "Desaturation", 0.0, -1900, -420), "", desat, "Fraction")
    base = mul(mat, desat, vector_param(mat, "Tint", unreal.LinearColor(1, 1, 1, 1), -1750, -500), -1550, -400)
    vertex = node(mat, unreal.MaterialExpressionVertexColor, -1750, -150)
    one = constant(mat, 1.0, -1600, -220)
    base = mul(mat, base, lerp(mat, one, vertex, scalar_param(mat, "VertexColorAmount", 0.0, -1750, -50), -1450, -150), -1300, -350)
    macro_grey = node(mat, unreal.MaterialExpressionDesaturation, -1900, -650)
    wire(macro_map, "RGB", macro_grey, "")
    wire(constant(mat, 1.0, -2000, -700), "", macro_grey, "Fraction")
    macro = lerp(mat, one, divide(mat, channel(mat, macro_grey, "r", -1750, -650), scalar_param(mat, "MacroMean", 0.25, -1750, -750), -1600, -650),
                 scalar_param(mat, "MacroAmount", 0.0, -1600, -750), -1450, -650)
    base = mul(mat, base, macro, -1150, -400)
    world = node(mat, unreal.MaterialExpressionWorldPosition, -2400, 900)
    mottle, mottle_noise = shade_from(mat, "Mottle", 0.0, "MottleScale", 400.0, world, -1300, 900, 4)
    base = mul(mat, base, mottle, -1000, -350)

    flat = constant3(mat, (0.0, 0.0, 1.0), -1800, 100)
    normal = lerp(mat, flat, normal_map, scalar_param(mat, "NormalStrength", 1.0, -1800, 200), -1500, 50, b_out="RGB")
    rough_from_map = mul(mat, channel(mat, rough_map, "r", -1950, 300), scalar_param(mat, "RoughnessScale", 1.0, -1800, 450), -1650, 400)
    rough = lerp(mat, scalar_param(mat, "Roughness", 0.8, -1800, 350), rough_from_map, scalar_param(mat, "RoughnessMapAmount", 1.0, -1800, 550),
                 -1450, 400)
    wobble = lerp(mat, constant(mat, 1.08, -1300, 500), constant(mat, 0.92, -1300, 550), mottle_noise, -1150, 500)
    rough = mul(mat, rough, wobble, -1000, 450)
    ao_r = channel(mat, ao_map, "r", -1950, 600)
    ao = lerp(mat, one, ao_r, scalar_param(mat, "AOAmount", 1.0, -1800, 700), -1450, 650)

    base, rough, normal, sparkle = snow_layer(mat, base, rough, normal, world, ao_r, -200, 1400, detail_normal=normal)
    lib.connect_material_property(sparkle, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    lib.connect_material_property(base, "", unreal.MaterialProperty.MP_BASE_COLOR)
    lib.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    lib.connect_material_property(normal, "", unreal.MaterialProperty.MP_NORMAL)
    lib.connect_material_property(ao, "", unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)
    lib.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    log("made " + mat.get_path_name())


def build_lit():
    """M_DodgeTemple's parameters (Color, Roughness, Metallic, Glow, VertexColorAmount, InstanceVariation, Mottle,
    MottleScale, Speckle, SpeckleScale, DetailAmount, DetailScale, DetailMean) plus the snow layer's."""
    mat = fresh_material("M_SnowLit")
    mat.set_editor_property("used_with_instanced_static_meshes", True)
    try_set(mat, "used_with_nanite", True)
    color = vector_param(mat, "Color", unreal.LinearColor(0.5, 0.5, 0.5, 1.0), -1800, -400)
    rough = scalar_param(mat, "Roughness", 0.7, -900, 500)
    metal = scalar_param(mat, "Metallic", 0.0, -900, 650)
    glow = scalar_param(mat, "Glow", 0.0, -900, 800)
    vertex = node(mat, unreal.MaterialExpressionVertexColor, -1800, -200)
    one = constant(mat, 1.0, -1600, -260)
    vertex_mix = lerp(mat, one, vertex, scalar_param(mat, "VertexColorAmount", 1.0, -1800, -60), -1450, -200)
    random = node(mat, unreal.MaterialExpressionPerInstanceRandom, -1800, 80)
    centred = subtract(mat, mul(mat, random, constant(mat, 2.0, -1650, 40), -1550, 80), one, -1400, 80)
    instance = add(mat, one, mul(mat, centred, scalar_param(mat, "InstanceVariation", 0.0, -1800, 180), -1250, 120), -1100, 80)
    world = node(mat, unreal.MaterialExpressionWorldPosition, -2400, 400)
    mottle, mottle_noise = shade_from(mat, "Mottle", 0.0, "MottleScale", 300.0, world, -1300, 350, 4)
    speckle, _ = shade_from(mat, "Speckle", 0.0, "SpeckleScale", 6.0, world, -1300, 650, 2)
    detail = triplanar_detail(mat, world, -1300, 1000)
    base = mul(mat, color, vertex_mix, -900, -300)
    base = mul(mat, base, detail, -800, -250)
    base = mul(mat, base, instance, -750, -200)
    base = mul(mat, base, mottle, -600, -100)
    base = mul(mat, base, speckle, -450, 0)
    lit_rough = mul(mat, rough, lerp(mat, constant(mat, 1.12, -800, 420), constant(mat, 0.88, -800, 470), mottle_noise, -650, 450), -450, 500)
    flat = constant3(mat, (0.0, 0.0, 1.0), -450, 600)
    snow_base, snow_rough, normal, sparkle = snow_layer(mat, base, lit_rough, flat, world, None, 0, 1600)
    lib.connect_material_property(snow_base, "", unreal.MaterialProperty.MP_BASE_COLOR)
    lib.connect_material_property(snow_rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    lib.connect_material_property(metal, "", unreal.MaterialProperty.MP_METALLIC)
    lib.connect_material_property(add(mat, mul(mat, base, glow, -300, 800), sparkle, -150, 850), "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    lib.connect_material_property(normal, "", unreal.MaterialProperty.MP_NORMAL)
    lib.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    log("made " + mat.get_path_name())


def build_ice():
    """Glassy ice: IceColor streaked along Z (StreakScale cm), Roughness, a cold glow at the rim and in the streaks
    (GlowColor * Glow)."""
    mat = fresh_material("M_Ice")
    mat.set_editor_property("used_with_instanced_static_meshes", True)
    try_set(mat, "used_with_nanite", True)
    color = vector_param(mat, "IceColor", unreal.LinearColor(0.3, 0.52, 0.72, 1.0), -1200, -300)
    rough = scalar_param(mat, "Roughness", 0.12, -600, 300)
    glow_color = vector_param(mat, "GlowColor", unreal.LinearColor(0.25, 0.55, 1.0, 1.0), -1200, 500)
    glow = scalar_param(mat, "Glow", 0.4, -1200, 650)
    world = node(mat, unreal.MaterialExpressionWorldPosition, -1600, 0)
    stretch = constant3(mat, (45.0, 45.0, 380.0), -1600, 120)
    streak = noise(mat, divide(mat, world, stretch, -1400, 60), -1250, 60, 3, fast=False)
    fine = noise(mat, divide(mat, world, constant(mat, 12.0, -1600, 260), -1400, 220), -1250, 220, 2, 0.85, 1.1, fast=False)
    shade = lerp(mat, constant(mat, 0.55, -1050, 0), constant(mat, 1.25, -1050, 50), streak, -900, 30)
    base = mul(mat, mul(mat, color, shade, -750, -200), fine, -600, -150)
    lib.connect_material_property(base, "", unreal.MaterialProperty.MP_BASE_COLOR)
    lib.connect_material_property(mul(mat, rough, fine, -450, 300), "", unreal.MaterialProperty.MP_ROUGHNESS)
    lib.connect_material_property(constant(mat, 0.9, -450, 400), "", unreal.MaterialProperty.MP_SPECULAR)
    fresnel = node(mat, unreal.MaterialExpressionFresnel, -1000, 450)
    try_set(fresnel, "exponent", 2.5)
    rim = add(mat, mul(mat, fresnel, constant(mat, 0.7, -900, 550), -800, 470), mul(mat, streak, constant(mat, 0.5, -900, 650), -800, 600), -650, 520)
    lib.connect_material_property(mul(mat, mul(mat, glow_color, glow, -900, 750), rim, -450, 650), "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    lib.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    log("made " + mat.get_path_name())


def build_sky():
    """The night sky on a dome round the world: HorizonColor up to ZenithColor (SkyCurve shapes it), stars
    (StarScale, StarThreshold, StarBrightness, faded at the horizon), the moon at MoonDirection (MoonCos: the cosine
    of its angular radius; MoonColor; a halo of HaloColor with HaloPower and Halo)."""
    mat = fresh_material("M_NightSky")
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("two_sided", True)
    try_set(mat, "is_sky", True)
    world = node(mat, unreal.MaterialExpressionWorldPosition, -2000, 0)
    camera = node(mat, unreal.MaterialExpressionCameraPositionWS, -2000, 120)
    direction = node(mat, unreal.MaterialExpressionNormalize, -1700, 60)
    wire(subtract(mat, world, camera, -1850, 60), "", direction, "")
    up = channel(mat, direction, "b", -1550, 0)

    horizon = vector_param(mat, "HorizonColor", unreal.LinearColor(0.05, 0.08, 0.15, 1.0), -1400, -400)
    zenith = vector_param(mat, "ZenithColor", unreal.LinearColor(0.004, 0.008, 0.025, 1.0), -1400, -250)
    curve = scalar_param(mat, "SkyCurve", 0.45, -1550, -100)
    height = power(mat, saturate(mat, up, -1400, -50), curve, -1250, -80)
    sky = lerp(mat, horizon, zenith, height, -1100, -300)

    moon_dir = vector_param(mat, "MoonDirection", unreal.LinearColor(0.6, -0.75, 0.25, 0.0), -1700, 400)
    moon_mask = node(mat, unreal.MaterialExpressionComponentMask, -1550, 400)
    for c in "rgba":
        moon_mask.set_editor_property(c, c in "rgb")
    wire(moon_dir, "", moon_mask, "")
    facing = node(mat, unreal.MaterialExpressionDotProduct, -1400, 350)
    wire(direction, "", facing, "A")
    wire(moon_mask, "", facing, "B")
    facing_sat = saturate(mat, facing, -1250, 350)
    moon_cos = scalar_param(mat, "MoonCos", 0.9988, -1400, 500)
    disc = saturate(mat, mul(mat, subtract(mat, facing, moon_cos, -1250, 480), constant(mat, 6000.0, -1250, 560), -1100, 500), -950, 500)
    maria = noise(mat, mul(mat, direction, constant(mat, 900.0, -1400, 650), -1250, 650), -1100, 650, 3, 0.7, 1.05, fast=False)
    moon = mul(mat, mul(mat, disc, maria, -800, 550), vector_param(mat, "MoonColor", unreal.LinearColor(2.4, 2.35, 2.2, 1.0), -950, 700), -650, 600)
    halo_power = scalar_param(mat, "HaloPower", 90.0, -1250, 800)
    halo = add(mat, power(mat, facing_sat, halo_power, -1100, 800),
               mul(mat, power(mat, facing_sat, constant(mat, 7.0, -1250, 900), -1100, 900), constant(mat, 0.12, -1100, 980), -950, 900), -800, 850)
    halo = mul(mat, mul(mat, halo, scalar_param(mat, "Halo", 0.35, -950, 1000), -650, 900),
               vector_param(mat, "HaloColor", unreal.LinearColor(0.35, 0.45, 0.7, 1.0), -800, 1050), -500, 950)

    star_noise = noise(mat, mul(mat, direction, scalar_param(mat, "StarScale", 1400.0, -1550, 1200), -1400, 1200), -1250, 1200, 1, fast=False)
    stars = saturate(mat, mul(mat, subtract(mat, star_noise, scalar_param(mat, "StarThreshold", 0.8, -1250, 1300), -1100, 1250),
                              constant(mat, 14.0, -1100, 1330), -950, 1250), -800, 1250)
    stars = mul(mat, mul(mat, stars, stars, -650, 1250), scalar_param(mat, "StarBrightness", 1.2, -650, 1350), -500, 1250)
    stars = mul(mat, stars, saturate(mat, mul(mat, up, constant(mat, 5.0, -800, 1450), -650, 1450), -500, 1450), -350, 1300)
    # Stars and moon are hidden behind the moon's disc / below the horizon.
    stars = mul(mat, stars, subtract(mat, constant(mat, 1.0, -350, 1450), disc, -200, 1450), -100, 1350)
    total = add(mat, add(mat, add(mat, sky, moon, -400, 0), halo, -250, 100), stars, -100, 200)
    lib.connect_material_property(total, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    lib.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    log("made " + mat.get_path_name())


def build_telegraph():
    mat = fresh_material("M_IceTelegraph")
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    color = vector_param(mat, "Color", unreal.LinearColor(0.3, 0.7, 1.0, 1.0), -900, 0)
    glow = scalar_param(mat, "Glow", 1.0, -900, 150)
    opacity = scalar_param(mat, "Opacity", 0.8, -900, 300)
    vertex = node(mat, unreal.MaterialExpressionVertexColor, -900, 450)
    lib.connect_material_property(mul(mat, color, glow, -600, 50), "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    lib.connect_material_property(mul(mat, opacity, vertex, -600, 350, "", "A"), "", unreal.MaterialProperty.MP_OPACITY)
    lib.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    log("made " + mat.get_path_name())


def build_flake():
    """Snowflakes (instanced): unlit additive, Color * Glow, brightest where the flake faces the camera, so each
    one is a soft dot; faded where it meets geometry."""
    mat = fresh_material("M_SnowFlake")
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_ADDITIVE)
    mat.set_editor_property("used_with_instanced_static_meshes", True)
    color = vector_param(mat, "Color", unreal.LinearColor(0.75, 0.85, 1.0, 1.0), -900, 0)
    glow = scalar_param(mat, "Glow", 1.2, -900, 150)
    softness = scalar_param(mat, "Softness", 1.5, -900, 300)
    facing = node(mat, unreal.MaterialExpressionDotProduct, -700, 400)
    wire(node(mat, unreal.MaterialExpressionVertexNormalWS, -900, 400), "", facing, "A")
    wire(node(mat, unreal.MaterialExpressionCameraVectorWS, -900, 500), "", facing, "B")
    soft = power(mat, saturate(mat, facing, -550, 400), softness, -400, 350)
    depth = node(mat, unreal.MaterialExpressionDepthFade, -400, 550)
    wire(constant(mat, 1.0, -550, 520), "", depth, "Opacity")
    wire(constant(mat, 30.0, -550, 600), "", depth, "FadeDistance")
    lib.connect_material_property(mul(mat, mul(mat, mul(mat, color, glow, -600, 50), soft, -250, 200), depth, -100, 300), "",
                                  unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    lib.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    log("made " + mat.get_path_name())


build_pbr("M_SnowPBR", False)
build_pbr("M_SnowPBRTwoSided", True)
build_lit()
build_ice()
build_sky()
build_telegraph()
build_flake()

project = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
with open(os.path.join(project, "Saved", "snow_materials.txt"), "w") as out:
    out.write("\n".join(REPORT) + "\nDONE\n")
