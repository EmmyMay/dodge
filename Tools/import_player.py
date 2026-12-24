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
"""

import os
import unreal

PROJECT_DIR = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
SOURCE = os.path.join(PROJECT_DIR, "MixamoDownloads", "player", "James.fbx")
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
    if not mesh:
        log("FAILED: no skeletal mesh in " + SOURCE)
        return
    old = mesh.get_path_name().split(".")[0]
    if old != DEST + "/SK_Player":
        assets.rename_asset(old, DEST + "/SK_Player")
        mesh = assets.load_asset(DEST + "/SK_Player")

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


try:
    main()
    assets.save_directory(DEST, only_if_is_dirty=False, recursive=True)
except Exception as error:
    log("FAILED: %s" % error)
with open(REPORT, "w") as report:
    report.write("\n".join(lines) + "\n")
