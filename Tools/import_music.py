"""
Imports Dodge/SoundSource/Music/*.wav (made by Tools/make_music.py) as sound waves in /Game/Dodge/Music, where
ADodgeMusic (Source/Dodge/DodgeMusic.cpp) finds them. Writes Saved/music_import_report.txt.
Run it headless, like import_sounds.py:
  UnrealEditor Dodge.uproject -run=pythonscript -script="$PWD/Tools/import_music.py" -unattended -nosplash -nullrhi -nosound
"""

import os
import unreal

PROJECT_DIR = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
SOURCE = os.path.join(PROJECT_DIR, "SoundSource", "Music")
DESTINATION = "/Game/Dodge/Music"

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
    for path in task.get_editor_property("imported_object_paths"):
        lines.append(str(path))
        wave = unreal.load_asset(str(path))
        if isinstance(wave, unreal.SoundWave):
            # Loops; streamed from disk rather than all held in memory.
            wave.set_editor_property("looping", True)
            try:
                wave.set_editor_property("loading_behavior", unreal.SoundWaveLoadingBehavior.RETAIN_ON_LOAD)
            except Exception as error:  # Older names: keep going, the default works too.
                lines.append("  (loading behaviour not set: %s)" % error)
            unreal.EditorAssetLibrary.save_loaded_asset(wave)
lines.append("Imported %d files" % len(tasks))
with open(os.path.join(PROJECT_DIR, "Saved", "music_import_report.txt"), "w") as report:
    report.write("\n".join(lines))
