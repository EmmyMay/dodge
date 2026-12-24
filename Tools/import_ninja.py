"""
Imports the Mixamo "Ninja" character for the throwers, with its own animations (no retargeting).

Put these in Dodge/MixamoDownloads/ninja/ (downloaded from Mixamo with the Ninja character selected):
  Ninja_Throw.fbx   the "Throw" animation, With Skin (it carries the mesh, skeleton and textures)
  Ninja_Idle.fbx    the "Fighting Idle" animation, Without Skin

Run it headless (from the Dodge folder):
  ".../UE_5.9/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor" "$PWD/Dodge.uproject" \
      -run=pythonscript -script="$PWD/Tools/import_ninja.py" -unattended -nosplash -nosound -AllowCommandletRendering

It writes /Game/Dodge/Ninja/ (SK_Ninja, its skeleton, materials, A_Ninja_Throw, A_Ninja_Idle) and a report,
Saved/ninja_import_report.txt, with the mesh size and when the throwing hand moves fastest (the release).
"""

import os
import unreal

PROJECT_DIR = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
SOURCE = os.path.join(PROJECT_DIR, "MixamoDownloads", "ninja")
DEST = "/Game/Dodge/Ninja"
REPORT = os.path.join(PROJECT_DIR, "Saved", "ninja_import_report.txt")

tools = unreal.AssetToolsHelpers.get_asset_tools()
assets = unreal.EditorAssetLibrary
lines = []


def log(text):
    lines.append(text)
    unreal.log("NinjaImport: " + text)


def import_fbx(filename, skeleton=None):
    with_mesh = skeleton is None
    options = unreal.FbxImportUI()
    options.set_editor_property("import_as_skeletal", True)
    options.set_editor_property("import_mesh", with_mesh)
    options.set_editor_property("import_animations", True)
    options.set_editor_property("import_materials", with_mesh)
    options.set_editor_property("import_textures", with_mesh)
    options.set_editor_property("create_physics_asset", False)
    options.set_editor_property(
        "mesh_type_to_import",
        unreal.FBXImportType.FBXIT_SKELETAL_MESH if with_mesh else unreal.FBXImportType.FBXIT_ANIMATION)
    if skeleton:
        options.set_editor_property("skeleton", skeleton)
    # Mixamo clips don't end on a frame boundary.
    options.get_editor_property("anim_sequence_import_data").set_editor_property("snap_to_closest_frame_boundary", True)
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", filename)
    task.set_editor_property("destination_path", DEST)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", True)
    task.set_editor_property("options", options)
    tools.import_asset_tasks([task])
    return [assets.load_asset(p) for p in task.get_editor_property("imported_object_paths")]


def rename(asset, name):
    if not asset:
        return None
    path = DEST + "/" + name
    if asset.get_path_name().split(".")[0] == path:
        return asset
    if assets.does_asset_exist(path):
        assets.delete_asset(path)
    assets.rename_asset(asset.get_path_name().split(".")[0], path)
    return assets.load_asset(path)


ARM = ["Hips", "Spine", "Spine1", "Spine2", "RightShoulder", "RightArm", "RightForeArm", "RightHand"]


def hand_path(anim, prefix):
    """Right hand position in the character's space through the clip, from the bone chain's local poses."""
    length = anim.get_editor_property("sequence_length")
    samples = []
    steps = int(length * 30)
    for i in range(steps + 1):
        t = min(length, i / 30.0)
        transform = unreal.Transform()
        for bone in ARM:
            local = unreal.AnimationLibrary.get_bone_pose_for_time(anim, prefix + bone, t, False)
            transform = unreal.MathLibrary.compose_transforms(local, transform)
        samples.append((t, transform.translation))
    return samples


def main():
    unreal.SystemLibrary.execute_console_command(None, "Interchange.FeatureFlags.Import.FBX False")
    throw_file = os.path.join(SOURCE, "Ninja_Throw.fbx")
    idle_file = os.path.join(SOURCE, "Ninja_Idle.fbx")

    imported = import_fbx(throw_file)
    mesh = next((a for a in imported if isinstance(a, unreal.SkeletalMesh)), None)
    throw = next((a for a in imported if isinstance(a, unreal.AnimSequence)), None)
    if not mesh:
        log("FAILED: no skeletal mesh in " + throw_file)
        return
    skeleton = mesh.get_editor_property("skeleton")
    mesh = rename(mesh, "SK_Ninja")
    # The FBX holds two takes: "mixamo.com" is the throw; "Take 001" is a long leftover, deleted.
    for path in assets.list_assets(DEST, recursive=False):
        name = path.split("/")[-1].split(".")[0]
        if name.startswith("Ninja_Throw_Anim"):
            if "mixamo_com" in name:
                throw = assets.load_asset(path)
            else:
                assets.delete_asset(path.split(".")[0])
    throw = rename(throw, "A_Ninja_Throw")
    idle = next((a for a in import_fbx(idle_file, skeleton) if isinstance(a, unreal.AnimSequence)), None)
    idle = rename(idle, "A_Ninja_Idle")

    for anim in (throw, idle):
        if anim:
            anim.set_editor_property("enable_root_motion", False)
            assets.save_loaded_asset(anim)
            log("anim %s length %.2f s" % (anim.get_path_name(), anim.get_editor_property("sequence_length")))

    box = mesh.get_bounds().box_extent
    log("mesh %s extent %.1f %.1f %.1f" % (mesh.get_path_name(), box.x, box.y, box.z))
    log("skeleton " + skeleton.get_path_name())
    for index, material in enumerate(mesh.get_editor_property("materials")):
        log("material %d %s" % (index, material.material_interface.get_path_name() if material.material_interface else "none"))

    bones = [str(n) for n in unreal.AnimationLibrary.get_animation_track_names(throw)] if throw else []
    prefix = "mixamorig:" if any(b.startswith("mixamorig:") for b in bones) else ""
    log("bone prefix '%s', %d tracks" % (prefix, len(bones)))
    if throw:
        samples = hand_path(throw, prefix)
        best = (0.0, 0.0)
        for (t0, p0), (t1, p1) in zip(samples, samples[1:]):
            speed = (p1 - p0).length() / max(t1 - t0, 1e-4)
            if speed > best[1]:
                best = (t1, speed)
        log("throw: hand fastest at %.2f s (%.0f cm/s)" % best)
        for t, p in samples[::3]:
            log("  hand %.2f s  %.0f %.0f %.0f" % (t, p.x, p.y, p.z))


try:
    main()
    assets.save_directory(DEST, only_if_is_dirty=False, recursive=True)
except Exception as error:
    log("FAILED: %s" % error)
with open(REPORT, "w") as report:
    report.write("\n".join(lines) + "\n")
