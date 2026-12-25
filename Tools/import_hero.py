"""
Imports the selectable heroes' looks and Kaede's sword props (the same way Tools/import_player.py imports James):
each hero is a Mixamo character (downloaded "T-pose", with skin) plus an IK Retargeter from the UE5 mannequin (Manny)
to it. The game still animates an invisible Manny; UDodgeRetargetAnimInstance copies that pose onto the hero.

James is not touched: he stays on Tools/import_player.py and /Game/Dodge/Player.

Before running it, make the heroes' sources (pure Python, from the Dodge folder):
  python3 -I Tools/make_kaede_look.py      MixamoDownloads/kaede/look/   (Kaede.fbx and her toned maps)
  python3 -I Tools/make_tsuki_outfit.py    MixamoDownloads/tsuki/fox/    (Tsuki_Fox.fbx: recoloured, fox mask and tail)
  python3 -I Tools/make_hero_props.py      HeroPropSource/               (SM_Katana.obj, SM_Saya.obj; committed)

Run it headless (from the Dodge folder):
  ".../UE_5.9/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor" "$PWD/Dodge.uproject" \
      -run=pythonscript -script="$PWD/Tools/import_hero.py" -unattended -nosplash -nosound -AllowCommandletRendering
Set DODGE_HEROES=Kaede (or Tsuki, or Props) to do only some of it.

It writes, for each hero (git-ignored: Mixamo-licensed, like /Game/Dodge/Player):
  /Game/Dodge/Heroes/<Hero>/SK_<Hero>, <Hero>_Skeleton, IK_Manny_Source, IK_<Hero>, RTG_Manny_To_<Hero>,
                            T_<Hero>_* textures and MI_<Hero>_* material instances
  /Game/Dodge/Heroes/Shared/M_DodgeHero, M_DodgeHeroCloth, M_DodgeHeroMasked   the same graphs as James's
                            M_DodgePlayer / M_DodgePlayerCloth (kept here so re-importing James can't break them)
and Kaede's props (our own geometry, committed):
  /Game/Dodge/HeroProps/SM_Katana, SM_Saya, M_HeroProp and its MI_Katana_* / MI_Saya_* instances
SK_Kaede gets two sockets for her props (HEROES["Kaede"]["sockets"]): KatanaHand on RightHand (SM_Katana's pivot,
its grip, in her fist, blade out of the thumb side) and SayaHip on Hips (SM_Saya's mouth at her left hip, pointing back
and down; SM_Saya's pivot is 13.8 cm in front of its mouth). The sheathed katana sits in the saya with no offset
(the props are made to fit).
A report goes to Saved/hero_import_report.txt.
"""

import os
import unreal

PROJECT_DIR = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
DOWNLOADS = os.path.join(PROJECT_DIR, "MixamoDownloads")
PROP_SOURCE = os.path.join(PROJECT_DIR, "HeroPropSource")
HEROES_PATH = "/Game/Dodge/Heroes"
SHARED = HEROES_PATH + "/Shared"
PROPS = "/Game/Dodge/HeroProps"
MANNY_MESH = "/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple"
REPORT = os.path.join(PROJECT_DIR, "Saved", "hero_import_report.txt")

# Mixamo's characters come about 2 m tall; this brings their heads to about 1.75 m (James is 1.81 m, Manny 1.8 m).
HEROES = {
    "Kaede": {
        "folder": os.path.join(DOWNLOADS, "kaede", "look"),
        "fbx": "Kaede.fbx",
        "scale": 0.87,
        # material slot (as the FBX names it) -> (instance, master, {parameter: (png, kind)})
        "slots": {
            "kachujin_MAT": ("MI_Kaede_Body", "M_DodgeHero", {
                "BaseColorMap": ("Kaede_Body_Diffuse.png", "color"),
                "NormalMap": ("Kaede_Body_Normal.png", "normal"),
                "RoughnessMap": ("Kaede_Body_Rough.png", "linear")}),
            "kachujin_MAT_": ("MI_Kaede_Fringe", "M_DodgeHeroMasked", {
                "BaseColorMap": ("Kaede_Fringe_Diffuse.png", "color")}),
        },
        "sockets": [
            # name, bone, location (cm), rotation (pitch, yaw, roll degrees) in the bone's space. Fitted from her
            # reference-pose bones (the knuckles are children of RightHand, so this holds in any pose):
            # KatanaHand: the grip runs across the fist from the pinky knuckle to the index one, 2.6 cm into the palm,
            #   the fist just under the tsuba (pivot 9 cm down the grip), blade out of the thumb side, edge toward
            #   the fingertips. SayaHip: the mouth at the obi on her left hip (9 cm out from the hip joint, 7 cm in
            #   front), pointing back and 24 degrees down, a little out from the thigh, the sheathed edge up; the
            #   socket itself is SM_Saya's pivot, 13.8 cm in front of the mouth (where the sheathed katana's grip is).
            ("KatanaHand", "RightHand", (-11.00, -10.53, 3.23), (0.26, -16.45, 89.92)),
            ("SayaHip", "Hips", (20.60, -7.54, 22.43), (-65.11, 73.30, 18.30)),
        ],
    },
    "Tsuki": {
        "folder": os.path.join(DOWNLOADS, "tsuki", "fox"),
        "fbx": "Tsuki_Fox.fbx",
        "scale": 0.87,
        "slots": {
            "Akai_MAT": ("MI_Tsuki_Body", "M_DodgeHero", {
                "BaseColorMap": ("Fox_Body_Diffuse.png", "color"),
                "NormalMap": ("Fox_Body_Normal.png", "normal"),
                "RoughnessMap": ("Fox_Body_Rough.png", "linear")}),
            "Tsuki_outfit": ("MI_Tsuki_Outfit", "M_DodgeHeroCloth", {
                "BaseColorMap": ("Fox_Outfit_Diffuse.png", "color")}),
        },
        "sockets": [],
    },
}

# Kaede's props: material slot -> (instance, base colour (linear), metallic, roughness, specular)
PROP_LOOKS = {
    "SM_Katana": {
        "Steel": ("MI_Katana_Steel", (0.50, 0.52, 0.56), 1.0, 0.26, 0.5),
        "Edge": ("MI_Katana_Edge", (0.86, 0.88, 0.92), 1.0, 0.1, 0.5),
        "Wrap": ("MI_Katana_Wrap", (0.035, 0.03, 0.035), 0.0, 0.85, 0.3),
        "Fitting": ("MI_Katana_Fitting", (0.06, 0.055, 0.055), 0.9, 0.42, 0.5),
        "Gold": ("MI_Katana_Gold", (0.85, 0.58, 0.22), 1.0, 0.3, 0.5),
    },
    "SM_Saya": {
        "Lacquer": ("MI_Saya_Lacquer", (0.022, 0.012, 0.012), 0.0, 0.16, 0.6),
        "Fitting": ("MI_Saya_Fitting", (0.06, 0.055, 0.055), 0.9, 0.42, 0.5),
        "Wrap": ("MI_Saya_Wrap", (0.32, 0.025, 0.02), 0.0, 0.8, 0.3),
    },
}

tools = unreal.AssetToolsHelpers.get_asset_tools()
assets = unreal.EditorAssetLibrary
lib = unreal.MaterialEditingLibrary
lines = []


def log(text):
    lines.append(text)
    unreal.log("HeroImport: " + text)


def fresh(path):
    if assets.does_directory_exist(path):
        assets.delete_directory(path)
    assets.make_directory(path)


# ---- materials: the same graphs as James's (Tools/import_player.py master()) ----------------------------------

def sampler_for(texture):
    compression = texture.get_editor_property("compression_settings")
    if compression == unreal.TextureCompressionSettings.TC_NORMALMAP:
        return unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL
    if compression == unreal.TextureCompressionSettings.TC_MASKS:
        return unreal.MaterialSamplerType.SAMPLERTYPE_MASKS
    return unreal.MaterialSamplerType.SAMPLERTYPE_COLOR


def texture_param(material, name, texture, x, y):
    node = lib.create_material_expression(material, unreal.MaterialExpressionTextureSampleParameter2D, x, y)
    node.set_editor_property("parameter_name", name)
    node.set_editor_property("texture", texture)
    node.set_editor_property("sampler_type", sampler_for(texture))
    return node


def scalar_param(material, name, value, x, y):
    node = lib.create_material_expression(material, unreal.MaterialExpressionScalarParameter, x, y)
    node.set_editor_property("parameter_name", name)
    node.set_editor_property("default_value", value)
    return node


def vector_param(material, name, value, x, y):
    node = lib.create_material_expression(material, unreal.MaterialExpressionVectorParameter, x, y)
    node.set_editor_property("parameter_name", name)
    node.set_editor_property("default_value", unreal.LinearColor(value[0], value[1], value[2], 1.0))
    return node


def import_texture(path, folder, asset_name, kind):
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", path)
    task.set_editor_property("destination_path", folder)
    task.set_editor_property("destination_name", asset_name)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", True)
    tools.import_asset_tasks([task])
    texture = assets.load_asset(folder + "/" + asset_name)
    if not texture:
        log("FAILED: texture " + path)
        return None
    texture.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_CHARACTER)
    if kind == "normal":
        texture.set_editor_property("srgb", False)
        texture.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
    elif kind == "linear":
        texture.set_editor_property("srgb", False)
        texture.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
    assets.save_asset(texture.get_path_name())
    return texture


def placeholder_textures():
    """Defaults for the masters' parameters (each hero's instances set their own)."""
    out = {}
    folder = os.path.join(DOWNLOADS, "tsuki", "fox")
    for name, png, kind in (("T_HeroDefault_D", "Fox_Outfit_Diffuse.png", "color"),
                            ("T_HeroDefault_N", "Fox_Body_Normal.png", "normal"),
                            ("T_HeroDefault_R", "Fox_Body_Rough.png", "linear")):
        out[kind] = import_texture(os.path.join(folder, png), SHARED, name, kind)
    return out


def make_masters():
    fresh(SHARED)
    defaults = placeholder_textures()
    masters = {}
    # M_DodgeHero = M_DodgePlayer: one-sided, colour, normal and roughness maps, specular 0.35
    m = tools.create_asset("M_DodgeHero", SHARED, unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property("used_with_skeletal_mesh", True)
    base = texture_param(m, "BaseColorMap", defaults["color"], -700, -200)
    lib.connect_material_property(base, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)
    n = texture_param(m, "NormalMap", defaults["normal"], -700, 100)
    lib.connect_material_property(n, "RGB", unreal.MaterialProperty.MP_NORMAL)
    r = texture_param(m, "RoughnessMap", defaults["linear"], -700, 380)
    scale = scalar_param(m, "RoughnessScale", 1.0, -450, 420)
    product = lib.create_material_expression(m, unreal.MaterialExpressionMultiply, -250, 400)
    lib.connect_material_expressions(r, "R", product, "A")
    lib.connect_material_expressions(scale, "", product, "B")
    lib.connect_material_property(product, "", unreal.MaterialProperty.MP_ROUGHNESS)
    lib.connect_material_property(scalar_param(m, "Specular", 0.35, -450, 520), "", unreal.MaterialProperty.MP_SPECULAR)
    masters["M_DodgeHero"] = m
    # M_DodgeHeroCloth = M_DodgePlayerCloth: two-sided, colour map, roughness 0.82
    c = tools.create_asset("M_DodgeHeroCloth", SHARED, unreal.Material, unreal.MaterialFactoryNew())
    c.set_editor_property("two_sided", True)
    c.set_editor_property("used_with_skeletal_mesh", True)
    base = texture_param(c, "BaseColorMap", defaults["color"], -700, -200)
    lib.connect_material_property(base, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)
    lib.connect_material_property(scalar_param(c, "Roughness", 0.82, -450, 340), "", unreal.MaterialProperty.MP_ROUGHNESS)
    lib.connect_material_property(scalar_param(c, "Specular", 0.35, -450, 520), "", unreal.MaterialProperty.MP_SPECULAR)
    masters["M_DodgeHeroCloth"] = c
    # M_DodgeHeroMasked: the cloth graph, cut out by the colour map's alpha (tassels, fringes)
    k = tools.create_asset("M_DodgeHeroMasked", SHARED, unreal.Material, unreal.MaterialFactoryNew())
    k.set_editor_property("two_sided", True)
    k.set_editor_property("used_with_skeletal_mesh", True)
    k.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
    base = texture_param(k, "BaseColorMap", defaults["color"], -700, -200)
    lib.connect_material_property(base, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)
    lib.connect_material_property(base, "A", unreal.MaterialProperty.MP_OPACITY_MASK)
    lib.connect_material_property(scalar_param(k, "Roughness", 0.82, -450, 340), "", unreal.MaterialProperty.MP_ROUGHNESS)
    lib.connect_material_property(scalar_param(k, "Specular", 0.35, -450, 520), "", unreal.MaterialProperty.MP_SPECULAR)
    masters["M_DodgeHeroMasked"] = k
    for material in masters.values():
        lib.recompile_material(material)
        assets.save_asset(material.get_path_name())
    log("masters: " + ", ".join(m.get_path_name() for m in masters.values()))
    return masters


def instance(name, folder, parent, textures):
    mi = tools.create_asset(name, folder, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    lib.set_material_instance_parent(mi, parent)
    for param, texture in textures.items():
        lib.set_material_instance_texture_parameter_value(mi, param, texture)
    lib.update_material_instance(mi)
    # check each override took (it can silently not, and then the master's placeholder map shows)
    values = []
    for param, texture in textures.items():
        got = lib.get_material_instance_texture_parameter_value(mi, param)
        if got != texture:
            info = unreal.MaterialParameterInfo()
            info.set_editor_property("name", param)
            value = unreal.TextureParameterValue()
            value.set_editor_property("parameter_info", info)
            value.set_editor_property("parameter_value", texture)
            values.append(value)
    if values:
        mi.set_editor_property("texture_parameter_values", values)
        lib.update_material_instance(mi)
    for param, texture in textures.items():
        got = lib.get_material_instance_texture_parameter_value(mi, param)
        log("  %s.%s = %s%s" % (name, param, got.get_name() if got else "none", "" if got == texture else "  (WRONG)"))
    assets.save_asset(mi.get_path_name())
    return mi


# ---- heroes ------------------------------------------------------------------------------------------------

def import_hero(name, spec, masters):
    folder = HEROES_PATH + "/" + name
    fresh(folder)
    source = os.path.join(spec["folder"], spec["fbx"])
    if not os.path.exists(source):
        log("FAILED: %s: no %s (run its make_ script first)" % (name, source))
        return None
    options = unreal.FbxImportUI()
    options.set_editor_property("import_as_skeletal", True)
    options.set_editor_property("import_mesh", True)
    options.set_editor_property("import_animations", False)
    options.set_editor_property("import_materials", True)
    options.set_editor_property("import_textures", False)
    options.set_editor_property("create_physics_asset", False)
    options.set_editor_property("mesh_type_to_import", unreal.FBXImportType.FBXIT_SKELETAL_MESH)
    options.skeletal_mesh_import_data.set_editor_property("import_uniform_scale", spec["scale"])
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", source)
    task.set_editor_property("destination_path", folder)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", True)
    task.set_editor_property("options", options)
    tools.import_asset_tasks([task])
    imported = [assets.load_asset(p) for p in task.get_editor_property("imported_object_paths")]
    mesh = next((a for a in imported if isinstance(a, unreal.SkeletalMesh)), None)
    log("%s: source %s" % (name, source))
    if not mesh:
        log("FAILED: %s: no skeletal mesh imported" % name)
        return None
    target = folder + "/SK_" + name
    old = mesh.get_path_name().split(".")[0]
    if old != target:
        assets.rename_asset(old, target)
        mesh = assets.load_asset(target)
    skeleton = mesh.get_editor_property("skeleton")
    if skeleton and skeleton.get_name() != name + "_Skeleton":
        assets.rename_asset(skeleton.get_path_name().split(".")[0], folder + "/" + name + "_Skeleton")
        skeleton = mesh.get_editor_property("skeleton")

    # materials
    by_slot = {}
    for slot_name, (mi_name, master_name, params) in spec["slots"].items():
        textures = {}
        for param, (png, kind) in params.items():
            asset_name = "T_%s_%s" % (name, os.path.splitext(png)[0].split("_", 1)[1])
            texture = import_texture(os.path.join(spec["folder"], png), folder, asset_name, kind)
            if texture:
                textures[param] = texture
        by_slot[slot_name] = instance(mi_name, folder, masters[master_name], textures)
    slots = []
    for slot in mesh.get_editor_property("materials"):
        slot_name = str(slot.get_editor_property("material_slot_name"))
        if slot_name in by_slot:
            slot.set_editor_property("material_interface", by_slot[slot_name])
        else:
            log("WARNING: %s: no look for material slot %s" % (name, slot_name))
        slots.append(slot)
    mesh.set_editor_property("materials", slots)
    # the FBX's own materials (unused now)
    for path in assets.list_assets(folder, recursive=False):
        asset = assets.load_asset(path)
        if isinstance(asset, unreal.Material) and asset.get_name() in spec["slots"]:
            assets.delete_asset(path)

    # where the props go: sockets on the mesh (the game attaches SM_Katana / SM_Saya to them with no offset)
    mesh_tools = unreal.get_editor_subsystem(unreal.SkeletalMeshEditorSubsystem)
    for socket_name, bone, location, rotation in spec["sockets"]:
        transform = unreal.Transform(unreal.Vector(*location),
                                     unreal.Rotator(roll=rotation[2], pitch=rotation[0], yaw=rotation[1]),
                                     unreal.Vector(1, 1, 1))
        if mesh.find_socket(socket_name):
            mesh_tools.remove_sockets(mesh, [socket_name])
        mesh_tools.add_socket(mesh, socket_name, bone, transform, False)
        made = mesh.find_socket(socket_name)
        log("%s: socket %s on bone %s at %s cm, rotation (pitch, yaw, roll) %s: %s" % (
            name, socket_name, made.get_editor_property("bone_name") if made else bone, location, rotation,
            "made" if made else "WARNING: not made"))
    assets.save_asset(mesh.get_path_name())

    # retargeter from Manny
    manny = assets.load_asset(MANNY_MESH)
    source_rig = tools.create_asset("IK_Manny_Source", folder, unreal.IKRigDefinition, unreal.IKRigDefinitionFactory())
    target_rig = tools.create_asset("IK_" + name, folder, unreal.IKRigDefinition, unreal.IKRigDefinitionFactory())
    retargeter = tools.create_asset("RTG_Manny_To_" + name, folder, unreal.IKRetargeter, unreal.IKRetargetFactory())
    unreal.IKRetargetBatchOperation.auto_generate_retarget_assets(manny, mesh, source_rig, target_rig, retargeter)
    controller = unreal.IKRigController.get_controller(target_rig)
    log("%s: retargeter %s, root %s" % (name, retargeter.get_path_name(), controller.get_retarget_root()))
    log("%s: chains %s" % (name, ", ".join(str(c.get_editor_property("chain_name")) for c in controller.get_retarget_chains())))

    bounds = mesh.get_bounds()
    log("%s: bounds origin %.1f %.1f %.1f extent %.1f %.1f %.1f" % (name, bounds.origin.x, bounds.origin.y, bounds.origin.z,
                                                                   bounds.box_extent.x, bounds.box_extent.y, bounds.box_extent.z))
    for slot in mesh.get_editor_property("materials"):
        material = slot.get_editor_property("material_interface")
        log("%s: slot %s -> %s" % (name, slot.get_editor_property("material_slot_name"),
                                   material.get_path_name() if material else "none"))
    assets.save_directory(folder, only_if_is_dirty=False, recursive=True)
    return mesh


# ---- Kaede's props ---------------------------------------------------------------------------------------------

def import_props():
    if not assets.does_directory_exist(PROPS):
        assets.make_directory(PROPS)
    for path in assets.list_assets(PROPS, recursive=True):
        assets.delete_asset(path)
    master = tools.create_asset("M_HeroProp", PROPS, unreal.Material, unreal.MaterialFactoryNew())
    lib.connect_material_property(vector_param(master, "BaseColor", (0.5, 0.5, 0.5), -500, -200), "",
                                  unreal.MaterialProperty.MP_BASE_COLOR)
    lib.connect_material_property(scalar_param(master, "Metallic", 0.0, -500, 0), "", unreal.MaterialProperty.MP_METALLIC)
    lib.connect_material_property(scalar_param(master, "Roughness", 0.5, -500, 150), "", unreal.MaterialProperty.MP_ROUGHNESS)
    lib.connect_material_property(scalar_param(master, "Specular", 0.5, -500, 300), "", unreal.MaterialProperty.MP_SPECULAR)
    lib.recompile_material(master)
    assets.save_asset(master.get_path_name())
    for mesh_name, looks in PROP_LOOKS.items():
        task = unreal.AssetImportTask()
        task.set_editor_property("filename", os.path.join(PROP_SOURCE, mesh_name + ".obj"))
        task.set_editor_property("destination_path", PROPS)
        task.set_editor_property("destination_name", mesh_name)
        task.set_editor_property("automated", True)
        task.set_editor_property("replace_existing", True)
        task.set_editor_property("save", True)
        tools.import_asset_tasks([task])
        mesh = None
        for path in task.get_editor_property("imported_object_paths"):
            asset = assets.load_asset(path)
            if isinstance(asset, unreal.StaticMesh):
                mesh = asset
        if not mesh:
            log("FAILED: prop %s did not import" % mesh_name)
            continue
        if mesh.get_path_name().split(".")[0] != PROPS + "/" + mesh_name:
            assets.rename_asset(mesh.get_path_name().split(".")[0], PROPS + "/" + mesh_name)
            mesh = assets.load_asset(PROPS + "/" + mesh_name)
        nanite = mesh.get_editor_property("nanite_settings")
        if nanite.enabled:
            nanite.enabled = False
            mesh.set_editor_property("nanite_settings", nanite)
        instances = {}
        for slot_name, (mi_name, colour, metallic, roughness, specular) in looks.items():
            mi = tools.create_asset(mi_name, PROPS, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
            lib.set_material_instance_parent(mi, master)
            lib.set_material_instance_vector_parameter_value(mi, "BaseColor", unreal.LinearColor(colour[0], colour[1], colour[2], 1.0))
            lib.set_material_instance_scalar_parameter_value(mi, "Metallic", metallic)
            lib.set_material_instance_scalar_parameter_value(mi, "Roughness", roughness)
            lib.set_material_instance_scalar_parameter_value(mi, "Specular", specular)
            lib.update_material_instance(mi)
            assets.save_asset(mi.get_path_name())
            instances[slot_name] = mi
        materials = []
        for slot in mesh.get_editor_property("static_materials"):
            slot_name = str(slot.get_editor_property("material_slot_name"))
            key = next((k for k in instances if k.lower() == slot_name.lower() or slot_name.lower().startswith(k.lower())), None)
            if key:
                slot.set_editor_property("material_interface", instances[key])
            else:
                log("WARNING: prop %s: no look for slot %s" % (mesh_name, slot_name))
            materials.append(slot)
        mesh.set_editor_property("static_materials", materials)
        assets.save_asset(mesh.get_path_name(), only_if_is_dirty=False)
        box = mesh.get_bounding_box()
        log("prop %s: x %.1f..%.1f y %.1f..%.1f z %.1f..%.1f, slots %s" % (
            mesh.get_path_name(), box.min.x, box.max.x, box.min.y, box.max.y, box.min.z, box.max.z,
            ", ".join("%s=%s" % (s.get_editor_property("material_slot_name"),
                                 s.get_editor_property("material_interface").get_name() if s.get_editor_property("material_interface") else "none")
                      for s in mesh.get_editor_property("static_materials"))))
    # anything the OBJ import made besides the meshes and our materials (default materials, textures)
    keep = {"M_HeroProp", "SM_Katana", "SM_Saya"} | {v[0] for looks in PROP_LOOKS.values() for v in looks.values()}
    for path in assets.list_assets(PROPS, recursive=True):
        if path.split(".")[0].split("/")[-1] not in keep:
            log("removed stray %s" % path)
            assets.delete_asset(path)
    assets.save_directory(PROPS, only_if_is_dirty=False, recursive=True)


def main():
    unreal.SystemLibrary.execute_console_command(None, "Interchange.FeatureFlags.Import.FBX False")
    wanted = [w.strip() for w in os.environ.get("DODGE_HEROES", "Kaede,Tsuki,Props").split(",") if w.strip()]
    if not assets.does_directory_exist(HEROES_PATH):
        assets.make_directory(HEROES_PATH)
    if any(w in HEROES for w in wanted):
        names = ("M_DodgeHero", "M_DodgeHeroCloth", "M_DodgeHeroMasked")
        if all(w in wanted for w in HEROES) or not all(assets.does_asset_exist(SHARED + "/" + n) for n in names):
            masters = make_masters()
        else:  # only some heroes: keep the masters the others' instances use
            masters = {n: assets.load_asset(SHARED + "/" + n) for n in names}
        for name in wanted:
            if name in HEROES:
                import_hero(name, HEROES[name], masters)
    if "Props" in wanted:
        import_props()


try:
    main()
    log("DONE")
except Exception as error:
    log("FAILED: %s" % error)
    raise
finally:
    os.makedirs(os.path.dirname(REPORT), exist_ok=True)
    with open(REPORT, "w") as report:
        report.write("\n".join(lines) + "\n")
