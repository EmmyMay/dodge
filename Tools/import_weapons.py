"""
Imports the weapon OBJs from WeaponSource (made by Tools/make_weapons.py) into /Game/Dodge/Weapons.

  UnrealEditor Dodge.uproject -run=pythonscript -script="$PWD/Tools/import_weapons.py" -unattended -nosplash -nullrhi -nosound

Set DODGE_IMPORT_ONLY to a comma-separated list of names (for example FX_Shield,FX_GlowRing) to import only those.

Writes Saved/weapon_import.txt with each mesh's size, so the game can be checked against it.
"""

import os
import unreal

PROJECT_DIR = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
SOURCE = os.path.join(PROJECT_DIR, "WeaponSource")
DEST = "/Game/Dodge/Weapons"
tools = unreal.AssetToolsHelpers.get_asset_tools()
REPORT = []
ONLY = [n.strip() for n in os.environ.get("DODGE_IMPORT_ONLY", "").split(",") if n.strip()]

for name in sorted(os.listdir(SOURCE)):
    if not name.endswith(".obj"):
        continue
    if ONLY and name[:-4] not in ONLY:
        continue
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", os.path.join(SOURCE, name))
    task.set_editor_property("destination_path", DEST)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", True)
    tools.import_asset_tasks([task])
    for path in task.get_editor_property("imported_object_paths"):
        asset = unreal.load_asset(path)
        if isinstance(asset, unreal.StaticMesh):
            # No Nanite: it can't draw the additive glow/edge materials these small meshes wear.
            nanite = asset.get_editor_property("nanite_settings")
            if nanite.enabled:
                asset.modify()
                nanite.enabled = False
                asset.set_editor_property("nanite_settings", nanite)
                unreal.EditorAssetLibrary.save_asset(path, only_if_is_dirty=False)
            box = asset.get_bounding_box()
            REPORT.append("%s: %s  x %.1f..%.1f  y %.1f..%.1f  z %.1f..%.1f" % (
                name, path, box.min.x, box.max.x, box.min.y, box.max.y, box.min.z, box.max.z))
        else:
            REPORT.append("%s: also made %s (%s)" % (name, path, type(asset).__name__))

with open(os.path.join(PROJECT_DIR, "Saved", "weapon_import.txt"), "w") as out:
    out.write("\n".join(REPORT) + "\nDONE\n")
