"""
Prints each move clip's path to Saved/move_probe.txt, every 0.1 s: the root's travel, the hips' place in the mesh, and
how far the hips have turned since the clip's start (angle and axis, in mesh space: X = body's right, Y = forward,
Z = up). Used to choose each clip's window in import_mixamo.py.
Pass clip names to limit it, e.g. -script="probe_moves.py Cartwheel_Manny A_Dodge_Cartwheel".
"""
import math
import os
import sys
import unreal

PROJECT_DIR = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
OUT = os.path.join(PROJECT_DIR, "Saved", "move_probe.txt")
FOLDERS = ["/Game/Dodge/Animations", "/Game/Dodge/Animations/Retargeted"]
wanted = set(sys.argv[1:])

lines = []
for folder in FOLDERS:
    for asset_path in sorted(unreal.EditorAssetLibrary.list_assets(folder, recursive=False)):
        name = str(asset_path).split(".")[0].split("/")[-1]
        if wanted and name not in wanted:
            continue
        anim = unreal.EditorAssetLibrary.load_asset(asset_path)
        if not isinstance(anim, unreal.AnimSequence):
            continue
        length = anim.get_editor_property("sequence_length")
        lines.append("== %s  %.2f s" % (name, length))
        start_rotation = None
        t = 0.0
        while t <= length + 0.001:
            root = unreal.AnimationLibrary.get_bone_pose_for_time(anim, "root", t, False)
            pelvis = unreal.AnimationLibrary.get_bone_pose_for_time(anim, "pelvis", t, False)
            in_mesh = pelvis * root
            rotation = in_mesh.rotation
            if start_rotation is None:
                start_rotation = rotation
            turn = rotation * start_rotation.inversed()
            angle = math.degrees(turn.get_angle())
            axis = turn.get_rotation_axis()
            lines.append("t %.2f  root travel (%4.0f %4.0f)  hips (%4.0f %4.0f %4.0f)  turned %4.0f deg about (%5.2f %5.2f %5.2f)" % (
                t, root.translation.x, root.translation.y, in_mesh.translation.x, in_mesh.translation.y,
                in_mesh.translation.z, angle, axis.x, axis.y, axis.z))
            t += 0.1
with open(OUT, "w") as f:
    f.write("\n".join(lines) + "\n")
