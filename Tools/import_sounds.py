"""
Imports every sound effect in Dodge/SoundSource as sound waves, then gives each its concurrency group:
  SoundSource/*.wav, Powers/*.wav, Victory/*.wav  ->  /Game/Dodge/Sounds
  SoundSource/Level2/*.wav                        ->  /Game/Dodge/Level2/Sounds
(made by Tools/make_sounds.py, make_real_sounds.py, make_power_sounds.py, make_victory_sounds.py, make_snow_sounds.py;
the music has its own script, Tools/import_music.py). Writes Saved/sound_import_report.txt.
Run it headless, like import_mixamo.py:
  UnrealEditor Dodge.uproject -run=pythonscript -script="$PWD/Tools/import_sounds.py" -unattended -nosplash -nullrhi -nosound

Concurrency (sound pass, 25 Dec 2026): each family of sounds shares one USoundConcurrency in
/Game/Dodge/Sounds/Concurrency, so a volley can't stack ten copies of one whoosh: past MaxCount the oldest (or, for
the ninjas' 3D sounds, the farthest) voice is stolen with a short fade. His breath sounds share one voice: one mouth.
The other import scripts (import_power_sounds.py and so on) run the concurrency step too (DODGE_SOUND_STEP=concurrency).
"""

import os
import unreal

PROJECT_DIR = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
SOURCE = os.path.join(PROJECT_DIR, "SoundSource")
FOLDERS = [(SOURCE, "/Game/Dodge/Sounds"), (os.path.join(SOURCE, "Powers"), "/Game/Dodge/Sounds"),
           (os.path.join(SOURCE, "Victory"), "/Game/Dodge/Sounds"), (os.path.join(SOURCE, "Level2"), "/Game/Dodge/Level2/Sounds")]
CONCURRENCY_PATH = "/Game/Dodge/Sounds/Concurrency"

Rule = unreal.MaxConcurrentResolutionRule
# Group: (max voices, what gives way, retrigger time s, the sounds in it (the name without S_ and the take number)).
GROUPS = {
    "SC_Whoosh": (2, Rule.STOP_OLDEST, 0.05, ["Whoosh"]),
    "SC_Throw": (3, Rule.STOP_FARTHEST_THEN_OLDEST, 0.04, ["Throw"]),
    "SC_Draw": (3, Rule.STOP_FARTHEST_THEN_OLDEST, 0.04, ["Draw"]),
    "SC_NearMiss": (3, Rule.STOP_OLDEST, 0.04, ["NearMiss"]),
    "SC_Clang": (4, Rule.STOP_FARTHEST_THEN_OLDEST, 0.03, ["Clang"]),
    "SC_Hit": (2, Rule.STOP_OLDEST, 0.0, ["Hit", "Death"]),
    "SC_Footstep": (2, Rule.STOP_OLDEST, 0.0, ["Footstep", "SnowStep"]),
    "SC_Body": (3, Rule.STOP_OLDEST, 0.0, ["Jump", "Land", "Roll", "Slide", "BodyFall", "SnowLand"]),
    "SC_Cloth": (2, Rule.STOP_OLDEST, 0.0, ["ClothLight", "ClothHeavy"]),
    "SC_Voice": (1, Rule.STOP_OLDEST, 0.0, ["Effort", "Breath", "LandGrunt"]),
    "SC_Style": (3, Rule.STOP_OLDEST, 0.03, ["Style"]),
    "SC_Interface": (4, Rule.STOP_OLDEST, 0.0, ["Start", "FocusIn", "FocusOut", "GameOver", "Victory", "Star"]),
    "SC_Power": (3, Rule.STOP_OLDEST, 0.0, ["SpeedRush", "Freeze", "Thaw", "Thunder", "CloudStep", "SkatesOn"]),
    "SC_Skate": (2, Rule.STOP_OLDEST, 0.05, ["SkateCarve", "SnowSkid"]),
    "SC_IceCreak": (3, Rule.STOP_FARTHEST_THEN_OLDEST, 0.0, ["IceCreak"]),
    "SC_IceShatter": (4, Rule.STOP_FARTHEST_THEN_OLDEST, 0.0, ["IceShatter"]),
}
STEAL_FADE = 0.04  # seconds: a stolen voice fades out instead of cutting off (a click)


def sound_name(asset_name):
    parts = asset_name.split("_")
    if parts[-1].isdigit():
        parts = parts[:-1]
    return "_".join(parts[1:])


def import_all(lines):
    tasks = []
    for folder, destination in FOLDERS:
        if not os.path.isdir(folder):
            continue
        for name in sorted(os.listdir(folder)):
            if not name.lower().endswith(".wav"):
                continue
            task = unreal.AssetImportTask()
            task.set_editor_property("filename", os.path.join(folder, name))
            task.set_editor_property("destination_path", destination)
            task.set_editor_property("automated", True)
            task.set_editor_property("replace_existing", True)
            task.set_editor_property("save", True)
            tasks.append(task)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
    for task in tasks:
        lines.append(", ".join(str(p) for p in task.get_editor_property("imported_object_paths")))
    lines.append("Imported %d files" % len(tasks))


def concurrency_asset(name, max_count, rule, retrigger):
    path = CONCURRENCY_PATH + "/" + name
    asset = unreal.EditorAssetLibrary.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else None
    if not asset:
        asset = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, CONCURRENCY_PATH, unreal.SoundConcurrency,
                                                                         unreal.SoundConcurrencyFactory())
    settings = asset.get_editor_property("concurrency")
    settings.set_editor_property("max_count", max_count)
    settings.set_editor_property("resolution_rule", rule)
    settings.set_editor_property("retrigger_time", retrigger)
    settings.set_editor_property("voice_steal_release_time", STEAL_FADE)
    settings.set_editor_property("limit_to_owner", False)
    asset.set_editor_property("concurrency", settings)
    asset.modify()
    unreal.EditorAssetLibrary.save_loaded_asset(asset, only_if_is_dirty=False)
    return asset


def apply_concurrency(lines):
    by_sound = {}
    for group, (max_count, rule, retrigger, sounds) in GROUPS.items():
        asset = concurrency_asset(group, max_count, rule, retrigger)
        for sound in sounds:
            by_sound[sound] = asset
    done = 0
    for destination in ("/Game/Dodge/Sounds", "/Game/Dodge/Level2/Sounds"):
        for path in unreal.EditorAssetLibrary.list_assets(destination, recursive=False):
            wave = unreal.EditorAssetLibrary.load_asset(path)
            if not isinstance(wave, unreal.SoundWave):
                continue
            group = by_sound.get(sound_name(wave.get_name()))
            if group is None:
                continue
            wave.set_editor_property("override_concurrency", False)
            wave.set_editor_property("concurrency_set", [group])
            wave.modify()
            unreal.EditorAssetLibrary.save_loaded_asset(wave, only_if_is_dirty=False)
            done += 1
            lines.append("%s -> %s" % (wave.get_name(), group.get_name()))
    lines.append("Concurrency set on %d sound waves" % done)


lines = []
if os.environ.get("DODGE_SOUND_STEP", "") != "concurrency":
    import_all(lines)
apply_concurrency(lines)
with open(os.path.join(PROJECT_DIR, "Saved", "sound_import_report.txt"), "w") as report:
    report.write("\n".join(lines) + "\nDONE\n")
