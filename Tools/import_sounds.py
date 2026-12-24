"""
Imports Dodge/SoundSource/*.wav (made by Tools/make_sounds.py and Tools/make_real_sounds.py) as sound waves in
/Game/Dodge/Sounds. Writes Saved/sound_import_report.txt.
Run it headless, like import_mixamo.py:
  UnrealEditor Dodge.uproject -run=pythonscript -script="$PWD/Tools/import_sounds.py" -unattended -nosplash -nullrhi -nosound
"""

import os
import unreal

PROJECT_DIR = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
SOURCE = os.path.join(PROJECT_DIR, "SoundSource")
DESTINATION = "/Game/Dodge/Sounds"

tasks = []
for name in sorted(os.listdir(SOURCE)):
    if not name.lower().endswith(".wav"):
        continue
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", os.path.join(SOURCE, name))
    task.set_editor_property("destination_path", DESTINATION)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", True)
    tasks.append(task)
unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
lines = []
for task in tasks:
    lines.append(", ".join(str(p) for p in task.get_editor_property("imported_object_paths")))
lines.append("Imported %d files" % len(tasks))
with open(os.path.join(PROJECT_DIR, "Saved", "sound_import_report.txt"), "w") as report:
    report.write("\n".join(lines))
