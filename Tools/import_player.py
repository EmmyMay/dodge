"""
Imports the player's look: a Mixamo character (Dodge/MixamoDownloads/player/James.fbx, downloaded "T-pose", with skin)
and an IK Retargeter from the UE5 mannequin (Manny) to it.

The game still animates an invisible Manny (all the moves, the run cycle and the jump are on Manny's skeleton);
UDodgeRetargetAnimInstance copies that pose onto this character every frame through the retargeter.

Run it headless (from the Dodge folder):
  ".../UE_5.9/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor" "$PWD/Dodge.uproject" \
      -run=pythonscript -script="$PWD/Tools/import_player.py" -unattended -nosplash -nosound -AllowCommandletRendering

It writes /Game/Dodge/Player/ (SK_Player, its materials and textures, IK_Manny_Source, IK_Player, RTG_Manny_To_Player)
and a report, Saved/player_import_report.txt.

Outfit (since 25 Dec 2026): when Tools/make_player_outfit.py has been run, the character comes from
MixamoDownloads/player/gi/James_Gi.fbx instead (James in his ninja-trial gi: headphones and cap peak cut, sash and
headband added on a fourth material slot), with that script's baked maps:
  M_DodgePlayer       BaseColorMap, NormalMap, RoughnessMap (one-sided)   -> MI_Player_Body, MI_Player_Feet
  M_DodgePlayerCloth  BaseColorMap, Roughness (two-sided, no normal map)  -> MI_Player_Outfit (the sash, the headband
                      and the headband's simulated tails, UDodgeHeadbandTails)
Without the gi folder it imports the plain James.fbx as before.

If a run stops half-way (the report says SK_Player could not be renamed, or the materials are "none"), assets that
were in use stayed in memory while their files were deleted: delete Content/Dodge/Player/*.uasset by hand and run
it again from a fresh process.
"""

import os
import unreal

PROJECT_DIR = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
PLAIN_SOURCE = os.path.join(PROJECT_DIR, "MixamoDownloads", "player", "James.fbx")
GI = os.path.join(PROJECT_DIR, "MixamoDownloads", "player", "gi")
GI_SOURCE = os.path.join(GI, "James_Gi.fbx")
SOURCE = GI_SOURCE if os.path.exists(GI_SOURCE) else PLAIN_SOURCE
DEST = "/Game/Dodge/Player"
MANNY_MESH = "/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple"
REPORT = os.path.join(PROJECT_DIR, "Saved", "player_import_report.txt")

tools = unreal.AssetToolsHelpers.get_asset_tools()
assets = unreal.EditorAssetLibrary
lines = []


def log(text):
    lines.append(text)
    unreal.log("PlayerImport: " + text)


def main():
    unreal.SystemLibrary.execute_console_command(None, "Interchange.FeatureFlags.Import.FBX False")
    if assets.does_directory_exist(DEST):
        assets.delete_directory(DEST)
    assets.make_directory(DEST)

    options = unreal.FbxImportUI()
    options.set_editor_property("import_as_skeletal", True)
    options.set_editor_property("import_mesh", True)
    options.set_editor_property("import_animations", False)
    options.set_editor_property("import_materials", True)
    options.set_editor_property("import_textures", True)
    options.set_editor_property("create_physics_asset", False)
    options.set_editor_property("mesh_type_to_import", unreal.FBXImportType.FBXIT_SKELETAL_MESH)
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", SOURCE)
    task.set_editor_property("destination_path", DEST)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", True)
    task.set_editor_property("options", options)
    tools.import_asset_tasks([task])
    imported = [assets.load_asset(p) for p in task.get_editor_property("imported_object_paths")]
    mesh = next((a for a in imported if isinstance(a, unreal.SkeletalMesh)), None)
    log("source " + SOURCE)
    if not mesh:
        log("FAILED: no skeletal mesh in " + SOURCE)
        return
    old = mesh.get_path_name().split(".")[0]
    if old != DEST + "/SK_Player":
        assets.rename_asset(old, DEST + "/SK_Player")
        mesh = assets.load_asset(DEST + "/SK_Player")
    if not mesh:
        log("FAILED: could not rename %s to SK_Player (is an old SK_Player still on disk?)" % old)
        return
    # The skeleton is named after the FBX; keep the name it has always had.
    skeleton = mesh.get_editor_property("skeleton")
    if skeleton and skeleton.get_name() != "James_Skeleton":
        assets.rename_asset(skeleton.get_path_name().split(".")[0], DEST + "/James_Skeleton")

    box = mesh.get_bounds().box_extent
    log("mesh %s extent %.1f %.1f %.1f" % (mesh.get_path_name(), box.x, box.y, box.z))
    for index, material in enumerate(mesh.get_editor_property("materials")):
        log("material %d %s" % (index, material.material_interface.get_path_name() if material.material_interface else "none"))

    manny = assets.load_asset(MANNY_MESH)
    source_rig = tools.create_asset("IK_Manny_Source", DEST, unreal.IKRigDefinition, unreal.IKRigDefinitionFactory())
    target_rig = tools.create_asset("IK_Player", DEST, unreal.IKRigDefinition, unreal.IKRigDefinitionFactory())
    retargeter = tools.create_asset("RTG_Manny_To_Player", DEST, unreal.IKRetargeter, unreal.IKRetargetFactory())
    unreal.IKRetargetBatchOperation.auto_generate_retarget_assets(manny, mesh, source_rig, target_rig, retargeter)
    log("retargeter " + retargeter.get_path_name())

    controller = unreal.IKRigController.get_controller(target_rig)
    log("player retarget root: %s" % controller.get_retarget_root())
    log("player chains: %s" % ", ".join(str(c.get_editor_property("chain_name")) for c in controller.get_retarget_chains()))

    if SOURCE == GI_SOURCE:
        dress(mesh)
    bounds = mesh.get_bounds()
    log("bounds origin %.1f %.1f %.1f extent %.1f %.1f %.1f" % (bounds.origin.x, bounds.origin.y, bounds.origin.z,
                                                                  bounds.box_extent.x, bounds.box_extent.y, bounds.box_extent.z))


# ---- the gi's materials -------------------------------------------------------------------------------------
lib = unreal.MaterialEditingLibrary


def import_texture(file_name, asset_name, linear=False, normal=False):
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", os.path.join(GI, file_name))
    task.set_editor_property("destination_path", DEST)
    task.set_editor_property("destination_name", asset_name)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", True)
    tools.import_asset_tasks([task])
    texture = assets.load_asset(DEST + "/" + asset_name)
    if not texture:
        log("FAILED: texture " + file_name)
        return None
    texture.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_CHARACTER)
    if normal:
        texture.set_editor_property("srgb", False)
        texture.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
    if linear:
        texture.set_editor_property("srgb", False)
        texture.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
    assets.save_asset(texture.get_path_name())
    return texture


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


def master(name, two_sided, color, normal, rough):
    material = tools.create_asset(name, DEST, unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property("two_sided", two_sided)
    material.set_editor_property("used_with_skeletal_mesh", True)
    base = texture_param(material, "BaseColorMap", color, -700, -200)
    lib.connect_material_property(base, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)
    if normal:
        n = texture_param(material, "NormalMap", normal, -700, 100)
        lib.connect_material_property(n, "RGB", unreal.MaterialProperty.MP_NORMAL)
    scale = scalar_param(material, "RoughnessScale", 1.0, -450, 420)
    if rough:
        r = texture_param(material, "RoughnessMap", rough, -700, 380)
        product = lib.create_material_expression(material, unreal.MaterialExpressionMultiply, -250, 400)
        lib.connect_material_expressions(r, "R", product, "A")
        lib.connect_material_expressions(scale, "", product, "B")
        lib.connect_material_property(product, "", unreal.MaterialProperty.MP_ROUGHNESS)
    else:
        rough_value = scalar_param(material, "Roughness", 0.82, -450, 340)
        lib.connect_material_property(rough_value, "", unreal.MaterialProperty.MP_ROUGHNESS)
    specular = scalar_param(material, "Specular", 0.35, -450, 520)
    lib.connect_material_property(specular, "", unreal.MaterialProperty.MP_SPECULAR)
    lib.recompile_material(material)
    assets.save_asset(material.get_path_name())
    return material


def instance(name, parent, textures):
    mi = tools.create_asset(name, DEST, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    lib.set_material_instance_parent(mi, parent)
    for param, texture in textures.items():
        lib.set_material_instance_texture_parameter_value(mi, param, texture)
    lib.update_material_instance(mi)
    assets.save_asset(mi.get_path_name())
    return mi


def dress(mesh):
    body_d = import_texture("Gi_Body_Diffuse.png", "T_Gi_Body_D")
    body_r = import_texture("Gi_Body_Rough.png", "T_Gi_Body_R", linear=True)
    feet_d = import_texture("Gi_Feet_Diffuse.png", "T_Gi_Feet_D")
    feet_r = import_texture("Gi_Feet_Rough.png", "T_Gi_Feet_R", linear=True)
    outfit_d = import_texture("Gi_Outfit_Diffuse.png", "T_Gi_Outfit_D")
    body_n = assets.load_asset(DEST + "/Ch06_1001_Normal")
    feet_n = import_texture("Gi_Feet_Normal.png", "T_Gi_Feet_N", normal=True)
    if not all((body_d, body_r, feet_d, feet_r, outfit_d, body_n, feet_n)):
        log("FAILED: the gi's textures are incomplete; the imported materials stay")
        return
    skin = master("M_DodgePlayer", False, body_d, body_n, body_r)
    cloth = master("M_DodgePlayerCloth", True, outfit_d, None, None)
    by_slot = {
        "Ch06_body": instance("MI_Player_Body", skin, {"BaseColorMap": body_d, "NormalMap": body_n, "RoughnessMap": body_r}),
        "Ch06_body1": instance("MI_Player_Feet", skin, {"BaseColorMap": feet_d, "NormalMap": feet_n, "RoughnessMap": feet_r}),
        "James_outfit": instance("MI_Player_Outfit", cloth, {"BaseColorMap": outfit_d}),
    }
    slots = []  # (the array's elements are copies: build a new array and set it)
    for slot in mesh.get_editor_property("materials"):
        name = str(slot.get_editor_property("material_slot_name"))
        if name in by_slot:
            slot.set_editor_property("material_interface", by_slot[name])
        slots.append(slot)
    mesh.set_editor_property("materials", slots)
    assets.save_asset(mesh.get_path_name())
    for slot in mesh.get_editor_property("materials"):
        material = slot.get_editor_property("material_interface")
        log("slot %s -> %s" % (slot.get_editor_property("material_slot_name"), material.get_path_name() if material else "none"))


try:
    main()
    assets.save_directory(DEST, only_if_is_dirty=False, recursive=True)
except Exception as error:
    log("FAILED: %s" % error)
with open(REPORT, "w") as report:
    report.write("\n".join(lines) + "\n")
