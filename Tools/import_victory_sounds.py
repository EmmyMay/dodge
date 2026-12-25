"""
Imports SoundSource/Victory/*.wav (made by Tools/make_victory_sounds.py: S_Victory, S_Star) into /Game/Dodge/Sounds,
without touching the other sounds. Writes Saved/victory_sound_import.txt.
  UnrealEditor Dodge.uproject -run=pythonscript -script="$PWD/Tools/import_victory_sounds.py" -unattended -nosplash -nullrhi -nosound
"""

import os
import unreal

PROJECT_DIR = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
SOURCE = os.path.join(PROJECT_DIR, "SoundSource", "Victory")
tasks = []
for name in sorted(os.listdir(SOURCE)):
    if name.lower().endswith(".wav"):
        task = unreal.AssetImportTask()
        task.set_editor_property("filename", os.path.join(SOURCE, name))
        task.set_editor_property("destination_path", "/Game/Dodge/Sounds")
        task.set_editor_property("automated", True)
        task.set_editor_property("replace_existing", True)
        task.set_editor_property("save", True)
        tasks.append(task)
unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
with open(os.path.join(PROJECT_DIR, "Saved", "victory_sound_import.txt"), "w") as report:
    report.write("\n".join(", ".join(str(p) for p in t.get_editor_property("imported_object_paths")) for t in tasks) + "\nDONE\n")

# The concurrency groups (Tools/import_sounds.py): a re-import must not leave these waves without theirs.
import runpy  # noqa: E402
os.environ["DODGE_SOUND_STEP"] = "concurrency"
runpy.run_path(os.path.join(PROJECT_DIR, "Tools", "import_sounds.py"))
