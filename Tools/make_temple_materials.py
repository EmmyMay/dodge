"""
Builds the mountain temple's materials in /Game/Dodge/Materials (new ones only; the older M_Dodge* stay as they are).

  M_DodgeTemple          lit, opaque. Color * vertex colour, varied per instance and mottled by world-space noise:
                         stone, lacquer, wood, roof tiles, plaster, the mountains.
  M_DodgeTempleFoliage   the same graph with the two-sided foliage shading model, so blossom glows when the sun is
                         behind it (SubsurfaceColor).
  M_DodgeTempleMist      unlit, translucent, soft: drifting mist sheets. Color * Opacity, faded where it meets
                         geometry (depth fade) and by vertex alpha.

Parameters (all on M_DodgeTemple / M_DodgeTempleFoliage):
  Color, Roughness, Metallic, Glow                 as M_DodgeSurface.
  VertexColorAmount   0 ignores the mesh's vertex colours, 1 multiplies by them.
  InstanceVariation   per-instance brightness jitter (+/-), for instanced meshes.
  Mottle, MottleScale large soft blotches (darken by up to Mottle; MottleScale in cm per blotch).
  Speckle, SpeckleScale fine grain (granite speckle, gravel).

Run it (shaders compile, so it needs a renderer):
  UnrealEditor Dodge.uproject -run=pythonscript -script="$PWD/Tools/make_temple_materials.py" -unattended -nosplash -nosound -AllowCommandletRendering
"""

import os
import unreal

FOLDER = "/Game/Dodge/Materials"
lib = unreal.MaterialEditingLibrary
assets = unreal.AssetToolsHelpers.get_asset_tools()
REPORT = []


def log(text):
    unreal.log("DodgeTempleMaterials: " + text)
    REPORT.append(text)


def fresh_material(name):
    path = FOLDER + "/" + name
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        unreal.EditorAssetLibrary.delete_asset(path)
    return assets.create_asset(name, FOLDER, unreal.Material, unreal.MaterialFactoryNew())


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


def lerp(mat, a, b, alpha, x, y, alpha_out=""):
    n = node(mat, unreal.MaterialExpressionLinearInterpolate, x, y)
    wire(a, "", n, "A")
    wire(b, "", n, "B")
    wire(alpha, alpha_out, n, "Alpha")
    return n


def noise(mat, position, x, y, levels):
    n = node(mat, unreal.MaterialExpressionNoise, x, y)
    n.set_editor_property("scale", 1.0)
    n.set_editor_property("levels", levels)
    n.set_editor_property("output_min", 0.0)
    n.set_editor_property("output_max", 1.0)
    n.set_editor_property("turbulence", False)
    wire(position, "", n, "World Position")
    return n


def shade_from(mat, amount_name, amount_default, scale_name, scale_default, world, x, y, levels):
    """1 - Amount * (1 - noise(world / Scale)): 1 where the noise is high, darker where it is low."""
    amount = scalar_param(mat, amount_name, amount_default, x - 400, y)
    scale = scalar_param(mat, scale_name, scale_default, x - 400, y + 100)
    position = binary(mat, unreal.MaterialExpressionDivide, world, scale, x - 250, y + 50)
    value = noise(mat, position, x - 100, y + 50, levels)
    one = constant(mat, 1.0, x, y - 60)
    low = binary(mat, unreal.MaterialExpressionSubtract, one, amount, x + 100, y - 40)
    return lerp(mat, low, one, value, x + 250, y), value


DETAIL_TEXTURE = "/Game/Dodge/Fab/mossy_boulder/Textures/Japanese_Mossy_Boulder_veqhehl_Mid_2K_BaseColor"


def triplanar_detail(mat, world, x, y):
    """Weathering from a photographed stone texture, projected from all three axes and blended by the surface's
    facing: lerp(1, luminance / DetailMean, DetailAmount)."""
    texture = unreal.load_asset(DETAIL_TEXTURE)
    scale_ = scalar_param(mat, "DetailScale", 220.0, x - 900, y)
    amount = scalar_param(mat, "DetailAmount", 0.0, x - 900, y + 100)
    mean = scalar_param(mat, "DetailMean", 0.3, x - 900, y + 200)
    uvw = binary(mat, unreal.MaterialExpressionDivide, world, scale_, x - 750, y)
    normal = node(mat, unreal.MaterialExpressionVertexNormalWS, x - 900, y + 320)
    weights = node(mat, unreal.MaterialExpressionAbs, x - 750, y + 320)
    wire(normal, "", weights, "")
    weights = mul(mat, weights, weights, x - 650, y + 320)
    luma = constant(mat, 0.0, x, y)
    total = None
    planes = (("r", "g", "b"), ("r", "b", "g"), ("g", "b", "r"))
    for index, (u, v, w) in enumerate(planes):
        mask = node(mat, unreal.MaterialExpressionComponentMask, x - 600, y + index * 150)
        for channel in "rgba":
            mask.set_editor_property(channel, channel in (u, v))
        wire(uvw, "", mask, "")
        sample = node(mat, unreal.MaterialExpressionTextureSample, x - 450, y + index * 150)
        if texture:
            sample.set_editor_property("texture", texture)
        wire(mask, "", sample, "UVs")
        weight = node(mat, unreal.MaterialExpressionComponentMask, x - 450, y + 450 + index * 60)
        for channel in "rgba":
            weight.set_editor_property(channel, channel == w)
        wire(weights, "", weight, "")
        grey = node(mat, unreal.MaterialExpressionDesaturation, x - 300, y + index * 150)
        wire(sample, "RGB", grey, "")
        grey_mask = node(mat, unreal.MaterialExpressionComponentMask, x - 200, y + index * 150)
        for channel in "rgba":
            grey_mask.set_editor_property(channel, channel == "r")
        wire(grey, "", grey_mask, "")
        term = mul(mat, grey_mask, weight, x - 100, y + index * 150)
        luma = term if index == 0 else add(mat, luma, term, x, y + index * 150)
        total = weight if index == 0 else add(mat, total, weight, x, y + 450 + index * 60)
    blended = binary(mat, unreal.MaterialExpressionDivide, luma, total, x + 150, y)
    normalised = binary(mat, unreal.MaterialExpressionDivide, blended, mean, x + 250, y)
    one = constant(mat, 1.0, x + 250, y - 80)
    return lerp(mat, one, normalised, amount, x + 400, y)


def build_lit(name, foliage):
    mat = fresh_material(name)
    mat.set_editor_property("used_with_instanced_static_meshes", True)
    if foliage:
        mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
        # Petal cards (the Fab cherry tree) are single sheets, seen from both sides.
        mat.set_editor_property("two_sided", True)

    color = vector_param(mat, "Color", unreal.LinearColor(0.5, 0.5, 0.5, 1.0), -1800, -400)
    rough = scalar_param(mat, "Roughness", 0.7, -900, 500)
    metal = scalar_param(mat, "Metallic", 0.0, -900, 650)
    glow = scalar_param(mat, "Glow", 0.0, -900, 800)

    # Vertex colour, blended in by VertexColorAmount.
    vertex = node(mat, unreal.MaterialExpressionVertexColor, -1800, -200)
    vertex_amount = scalar_param(mat, "VertexColorAmount", 1.0, -1800, -60)
    one = constant(mat, 1.0, -1600, -260)
    vertex_mix = lerp(mat, one, vertex, vertex_amount, -1450, -200)

    # Per-instance brightness: 1 + Variation * (2 * random - 1).
    random = node(mat, unreal.MaterialExpressionPerInstanceRandom, -1800, 80)
    variation = scalar_param(mat, "InstanceVariation", 0.0, -1800, 180)
    two = constant(mat, 2.0, -1650, 40)
    centred = binary(mat, unreal.MaterialExpressionSubtract, mul(mat, random, two, -1550, 80), one, -1400, 80)
    instance = add(mat, one, mul(mat, centred, variation, -1250, 120), -1100, 80)

    world = node(mat, unreal.MaterialExpressionWorldPosition, -2400, 400)
    mottle, mottle_noise = shade_from(mat, "Mottle", 0.0, "MottleScale", 300.0, world, -1300, 350, 4)
    speckle, _ = shade_from(mat, "Speckle", 0.0, "SpeckleScale", 6.0, world, -1300, 650, 2)

    detail = triplanar_detail(mat, world, -1300, 1000)

    base = mul(mat, color, vertex_mix, -900, -300)
    base = mul(mat, base, detail, -800, -250)
    base = mul(mat, base, instance, -750, -200)
    base = mul(mat, base, mottle, -600, -100)
    base = mul(mat, base, speckle, -450, 0)
    lib.connect_material_property(base, "", unreal.MaterialProperty.MP_BASE_COLOR)

    # Roughness breathes a little with the blotches, so a stone is not uniformly matt.
    rough_wobble = lerp(mat, constant(mat, 1.12, -800, 420), constant(mat, 0.88, -800, 470), mottle_noise, -650, 450)
    lib.connect_material_property(mul(mat, rough, rough_wobble, -450, 500), "", unreal.MaterialProperty.MP_ROUGHNESS)
    lib.connect_material_property(metal, "", unreal.MaterialProperty.MP_METALLIC)
    lib.connect_material_property(mul(mat, base, glow, -300, 800), "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    if foliage:
        subsurface = vector_param(mat, "SubsurfaceColor", unreal.LinearColor(0.9, 0.35, 0.45, 1.0), -900, 950)
        lib.connect_material_property(mul(mat, subsurface, vertex_mix, -450, 950), "", unreal.MaterialProperty.MP_SUBSURFACE_COLOR)

    lib.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    log("made " + mat.get_path_name())


def build_mist():
    mat = fresh_material("M_DodgeTempleMist")
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("two_sided", True)
    mat.set_editor_property("used_with_instanced_static_meshes", True)
    color = vector_param(mat, "Color", unreal.LinearColor(0.7, 0.75, 0.82, 1.0), -900, 0)
    opacity = scalar_param(mat, "Opacity", 0.3, -900, 200)
    fade_distance = scalar_param(mat, "FadeDistance", 400.0, -900, 300)
    vertex = node(mat, unreal.MaterialExpressionVertexColor, -900, 400)
    depth = node(mat, unreal.MaterialExpressionDepthFade, -600, 300)
    wire(fade_distance, "", depth, "FadeDistance")
    wire(mul(mat, opacity, vertex, -700, 250, "", "A"), "", depth, "Opacity")
    lib.connect_material_property(mul(mat, color, vertex, -500, 0), "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    lib.connect_material_property(depth, "", unreal.MaterialProperty.MP_OPACITY)
    lib.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    log("made " + mat.get_path_name())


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
    else:
        log("missing default texture " + DEFAULT_TEXTURES[kind])
    wire(uv, "", n, "UVs")
    return n


def channel(mat, source, which, x, y, out=""):
    n = node(mat, unreal.MaterialExpressionComponentMask, x, y)
    for c in "rgba":
        n.set_editor_property(c, c == which)
    wire(source, out, n, "")
    return n


def build_pbr(name, two_sided):
    """Photographed (Fab) surfaces on the temple's meshes. UVs: the mesh's own (Fab meshes), or Tools/make_temple.py's
    box projection in metres, so UVScale = 1 / (metres per repeat).

      BaseColor = desaturate(map, Desaturation) * Tint * vertex colour (VertexColorAmount) * soft world-space
                  blotches (Mottle, MottleScale cm) * the same map's brightness sampled MacroScale times larger
                  (MacroAmount), which breaks up the repeat.
      Normal    = map, scaled toward flat by NormalStrength.  Roughness = lerp(Roughness, map * RoughnessScale,
                  RoughnessMapAmount).  AO = lerp(1, map, AOAmount)."""
    mat = fresh_material(name)
    mat.set_editor_property("used_with_instanced_static_meshes", True)
    if two_sided:
        mat.set_editor_property("two_sided", True)
    coords = node(mat, unreal.MaterialExpressionTextureCoordinate, -2600, 0)
    uv_scale = scalar_param(mat, "UVScale", 1.0, -2600, 120)
    uv = mul(mat, coords, uv_scale, -2400, 40)
    macro_scale = scalar_param(mat, "MacroScale", 0.17, -2600, 260)
    macro_uv = mul(mat, uv, macro_scale, -2250, 260)

    base_map = texture_param(mat, "BaseColor", uv, -2100, -300)
    normal_map = texture_param(mat, "Normal", uv, -2100, 0)
    rough_map = texture_param(mat, "Roughness", uv, -2100, 300)
    ao_map = texture_param(mat, "AO", uv, -2100, 600)
    # The macro sample reuses the colour map's parameter, so it follows whatever texture the instance sets.
    macro_map = node(mat, unreal.MaterialExpressionTextureSampleParameter2D, -2100, -600)
    macro_map.set_editor_property("parameter_name", "BaseColorMap")
    macro_map.set_editor_property("sampler_type", SAMPLERS["BaseColor"])
    macro_map.set_editor_property("texture", unreal.load_asset(DEFAULT_TEXTURES["BaseColor"]))
    wire(macro_uv, "", macro_map, "UVs")

    desat_amount = scalar_param(mat, "Desaturation", 0.0, -1900, -420)
    desat = node(mat, unreal.MaterialExpressionDesaturation, -1750, -350)
    wire(base_map, "RGB", desat, "")
    wire(desat_amount, "", desat, "Fraction")
    tint = vector_param(mat, "Tint", unreal.LinearColor(1, 1, 1, 1), -1750, -500)
    base = mul(mat, desat, tint, -1550, -400)

    vertex = node(mat, unreal.MaterialExpressionVertexColor, -1750, -150)
    vertex_amount = scalar_param(mat, "VertexColorAmount", 0.0, -1750, -50)
    one = constant(mat, 1.0, -1600, -220)
    base = mul(mat, base, lerp(mat, one, vertex, vertex_amount, -1450, -150), -1300, -350)

    macro_grey = node(mat, unreal.MaterialExpressionDesaturation, -1900, -650)
    wire(macro_map, "RGB", macro_grey, "")
    wire(constant(mat, 1.0, -2000, -700), "", macro_grey, "Fraction")
    macro_r = channel(mat, macro_grey, "r", -1750, -650)
    macro_mean = scalar_param(mat, "MacroMean", 0.25, -1750, -750)
    macro_amount = scalar_param(mat, "MacroAmount", 0.0, -1600, -750)
    macro = lerp(mat, one, binary(mat, unreal.MaterialExpressionDivide, macro_r, macro_mean, -1600, -650), macro_amount, -1450, -650)
    base = mul(mat, base, macro, -1150, -400)

    world = node(mat, unreal.MaterialExpressionWorldPosition, -2400, 900)
    mottle, mottle_noise = shade_from(mat, "Mottle", 0.0, "MottleScale", 400.0, world, -1300, 900, 4)
    base = mul(mat, base, mottle, -1000, -350)
    lib.connect_material_property(base, "", unreal.MaterialProperty.MP_BASE_COLOR)

    flat = node(mat, unreal.MaterialExpressionConstant3Vector, -1800, 100)
    flat.set_editor_property("constant", unreal.LinearColor(0, 0, 1, 1))
    strength = scalar_param(mat, "NormalStrength", 1.0, -1800, 200)
    normal = node(mat, unreal.MaterialExpressionLinearInterpolate, -1500, 50)
    wire(flat, "", normal, "A")
    wire(normal_map, "RGB", normal, "B")
    wire(strength, "", normal, "Alpha")
    lib.connect_material_property(normal, "", unreal.MaterialProperty.MP_NORMAL)

    rough_const = scalar_param(mat, "Roughness", 0.8, -1800, 350)
    rough_scale = scalar_param(mat, "RoughnessScale", 1.0, -1800, 450)
    rough_amount = scalar_param(mat, "RoughnessMapAmount", 1.0, -1800, 550)
    rough_from_map = mul(mat, channel(mat, rough_map, "r", -1950, 300), rough_scale, -1650, 400)
    rough = node(mat, unreal.MaterialExpressionLinearInterpolate, -1450, 400)
    wire(rough_const, "", rough, "A")
    wire(rough_from_map, "", rough, "B")
    wire(rough_amount, "", rough, "Alpha")
    wobble = lerp(mat, constant(mat, 1.08, -1300, 500), constant(mat, 0.92, -1300, 550), mottle_noise, -1150, 500)
    lib.connect_material_property(mul(mat, rough, wobble, -1000, 450), "", unreal.MaterialProperty.MP_ROUGHNESS)

    ao_amount = scalar_param(mat, "AOAmount", 1.0, -1800, 700)
    ao = node(mat, unreal.MaterialExpressionLinearInterpolate, -1450, 650)
    wire(one, "", ao, "A")
    wire(channel(mat, ao_map, "r", -1950, 600), "", ao, "B")
    wire(ao_amount, "", ao, "Alpha")
    lib.connect_material_property(ao, "", unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)

    lib.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    log("made " + mat.get_path_name())


build_lit("M_DodgeTemple", False)
build_lit("M_DodgeTempleFoliage", True)
build_mist()
build_pbr("M_DodgeTemplePBR", False)
build_pbr("M_DodgeTemplePBRTwoSided", True)

project = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
with open(os.path.join(project, "Saved", "temple_materials.txt"), "w") as out:
    out.write("\n".join(REPORT) + "\nDONE\n")
