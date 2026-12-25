"""
Import Mixamo animations into Dodge and retarget them onto the UE5 mannequin, with no editor clicks.

Put the files from Mixamo in Dodge/MixamoDownloads/:
  - one character FBX downloaded "With Skin" (for example "Y Bot.fbx"), used as the source skeleton;
  - the move animations downloaded "Without Skin". A file is used for a move when its name contains:
      backflip, flip, roll, slide, corkscrew, cartwheel, aerial -> A_Dodge_<Move> (see MOVES below)
    (the first match wins; a name like "Front Flip.fbx" or "Running Slide.fbx" is fine).

Run it headless (from the Dodge folder):
  ".../UE_5.9/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor" "$PWD/Dodge.uproject" \
      -run=pythonscript -script="$PWD/Tools/import_mixamo.py" -unattended -nosplash -nullrhi -nosound

It writes:
  /Game/Dodge/Mixamo/       the imported Mixamo character and animations
  /Game/Dodge/Retarget/     IK Rigs and the auto-generated IK Retargeter (Mixamo -> Manny)
  /Game/Dodge/Animations/   A_Dodge_Flip, A_Dodge_Roll, A_Dodge_Slide on the mannequin skeleton,
                            which ADodgeCharacter loads at start and plays instead of its code-driven moves.
A report goes to Saved/mixamo_import_report.txt. Running it again replaces everything it made before.
"""

import os
import unreal

PROJECT_DIR = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
DOWNLOADS = os.path.join(PROJECT_DIR, "MixamoDownloads")
REPORT = os.path.join(PROJECT_DIR, "Saved", "mixamo_import_report.txt")

MIXAMO_PATH = "/Game/Dodge/Mixamo"
RETARGET_PATH = "/Game/Dodge/Retarget"
RETARGETED_PATH = "/Game/Dodge/Animations/Retargeted"
FINAL_PATH = "/Game/Dodge/Animations"
MANNY_MESH = "/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple"
# A file is used for the first move whose word is in its name, so "backflip" must come before "flip".
MOVES = [
    # Character select (25 Dec 2026, MixamoDownloads/moves_2026_12_25 and kaede_sword, copied up). Exact names, first:
    # "Corkscrew Evade" also contains "corkscrew" (that key is the Butterfly Twirl), "Standing Backflip" contains
    # "backflip" ("Backflip.fbx" there was renamed on copying up), "Running Forward Flip" contains "flip" and
    # "Sprint To Backslide" contains "slide". "flip kick" comes after "flip kick back" and "spin flip kick" below.
    ("corkscrew evade", "A_Dodge_CorkscrewEvade"),
    ("running forward flip", "A_Dodge_RunFlip"),
    ("standing backflip", "A_Dodge_StandBackflip"),
    ("sprint to backslide", "A_Dodge_Backslide"),
    ("martelo", "A_Dodge_Martelo"),
    ("chapa giratoria", "A_Dodge_Chapa"),
    ("queshada", "A_Dodge_Queshada"),
    # Kaede's sword (she draws, cuts steel and sheathes; the game adds the katana and saya props).
    ("withdrawing sword", "A_Kaede_Draw"),
    ("sheathing sword", "A_Kaede_Sheathe"),
    ("stable sword outward slash", "A_Kaede_CutOut"),
    ("stable sword inward slash", "A_Kaede_CutIn"),
    # Standing dodges (23 Dec 2026, MixamoDownloads/stand_2026_12_23, copied up). First of all: "slide hip hop walk"
    # also contains "slide", and "esquiva 2/3/4" contain "esquiva" (the L1 escape is "Esquiva 5").
    ("hip hop moonwalk", "A_Dodge_Moonwalk"),
    ("moonwalk walk", "A_Dodge_MoonwalkWalk"),
    ("slide hip hop walk", "A_Dodge_SideGlide"),
    ("hip hop shimmy", "A_Dodge_Shimmy"),
    ("ducking", "A_Dodge_Duck"),
    ("esquiva 2", "A_Dodge_Esquiva2"),
    ("esquiva 3", "A_Dodge_Esquiva3"),
    ("esquiva 4", "A_Dodge_Esquiva4"),
    ("cocky lean back", "A_Dodge_LeanBack"),
    ("high left boxing pivot", "A_Dodge_PivotLeft"),
    ("high right boxing pivot", "A_Dodge_PivotRight"),
    ("short left boxing side step", "A_Dodge_SideStepLeft"),
    ("short right boxing side step", "A_Dodge_SideStepRight"),
    ("jumping in place", "A_Dodge_TuckHop"),
    ("boxing dodge advance", "A_Dodge_BobWeave"),
    # Added 23 Dec 2026. First of all: "back flip to uppercut" also contains "flip", and "dodging right mirrored"
    # contains "dodging right".
    ("back flip to uppercut", "A_Dodge_FlipUppercut"),
    ("flying bicycle kick", "A_Dodge_BicycleKick"),
    ("mma kick spinning back", "A_Dodge_SpinBackKick"),
    ("mma idle", "A_Dodge_MmaIdle"),
    ("quick formal bow", "A_Dodge_Bow"),
    ("victory", "A_Dodge_Victory"),
    ("taunt", "A_Dodge_Taunt"),
    ("dodging right mirrored", "A_Dodge_SlipLeft"),
    ("dodging right", "A_Dodge_SlipRight"),
    ("dodging retreat", "A_Dodge_Retreat"),
    ("hard landing", "A_Dodge_HardLanding"),
    ("standing react small from front", "A_Dodge_Flinch"),
    # Button-combo moves (22 Dec 2026). First: "flip kick back" and "spin flip kick" also contain "flip".
    ("flip kick back", "A_Dodge_FlipKick"),
    ("spin flip kick", "A_Dodge_SpinFlipKick"),
    ("flip kick", "A_Dodge_FrontFlipKick"),  # "Flip Kick" (Front Flip To Kick), 25 Dec 2026
    ("hurricane kick", "A_Dodge_Hurricane"),
    ("inside crescent kick", "A_Dodge_Crescent"),
    ("butterfly kick", "A_Dodge_ButterflyKick"),
    ("armada", "A_Dodge_Armada"),
    ("dodging back", "A_Dodge_HopBack"),
    # Hit reactions and deaths (22 Dec 2026): Mixamo's unarmed "Standing React" set, one per side the hit comes from.
    ("standing react large from front", "A_Dodge_HitFront"),
    ("standing react large from back", "A_Dodge_HitBack"),
    ("standing react large from left", "A_Dodge_HitLeft"),
    ("standing react large from right", "A_Dodge_HitRight"),
    ("standing react death backward", "A_Dodge_DeathBackward"),
    ("standing react death forward", "A_Dodge_DeathForward"),
    ("standing react death left", "A_Dodge_DeathLeft"),
    ("standing react death right", "A_Dodge_DeathRight"),
    # Right-stick flicks (22 Dec 2026). Listed first: a file is matched to the first key its name contains, and
    # "front twist flip" and "stylish flip" also contain "flip".
    ("front twist flip", "A_Dodge_TwistFlip"),
    ("stylish flip", "A_Dodge_StylishFlip"),
    ("esquiva mirrored", "A_Dodge_EscapeB"),
    ("esquiva", "A_Dodge_EscapeA"),
    ("backflip", "A_Dodge_BackFlip"),
    ("flip", "A_Dodge_Flip"),
    ("roll", "A_Dodge_Roll"),
    ("slide", "A_Dodge_Slide"),
    ("corkscrew", "A_Dodge_Corkscrew"),
    ("cartwheel", "A_Dodge_Cartwheel"),
    ("aerial", "A_Dodge_Aerial"),
    # Side somersaults (capoeira "Macaco Side", and the same clip mirrored on Mixamo), one for each side.
    ("macaco mirrored", "A_Dodge_SideFlipB"),
    ("macaco", "A_Dodge_SideFlipA"),
]

# The part of each clip that is the move itself, in seconds of the Mixamo clip, and the highest the hips may go
# (cm above the floor; the game's jump already lifts the body, so the clip's own leap is flattened).
# These fit the clips picked on 21 Dec 2026: "Front Flip", "Dive Roll" (from standing) and "Running Slide".
# A different clip needs its own window: Tools/probe_moves.py prints the hips' path to find one.
WINDOWS = {
    "flip": (0.45, 1.50, 105.0),
    "roll": (1.40, 3.15, None),
    "slide": (0.05, 1.25, None),
    # Added the same day: "Backflip" (standing), "Corkscrew Evade" (it ends lying on the floor, so it is cut at
    # the landing) and "Cartwheel". "Aerial Evade" is imported but not used by the game.
    "backflip": (0.60, 1.45, 105.0),
    # "corkscrew" is now "Butterfly Twirl" (a butterfly twist, 21 Dec 2026): from take-off (1.30 s) to touch-down (1.85 s);
    # the game's leap is longer than the clip's, so the twist plays at about half speed, hanging in the air.
    "corkscrew": (1.30, 1.85, 110.0),
    # "Macaco Side" and its mirror: from the hand going down (0.85 s) to the feet landing (2.25 s).
    "macaco": (0.85, 2.25, None),
    "macaco mirrored": (0.85, 2.25, None),
    "cartwheel": (0.85, 2.50, None),
    # Right-stick flicks (22 Dec 2026). "Front Twist Flip": from the take-off out of the run (0.45 s) to the landing.
    "front twist flip": (0.45, 1.50, 110.0),
    # "Stylish Flip" starts already in the air (hips 2.5 m up); cut at the crouched landing.
    "stylish flip": (0.0, 1.35, 110.0),
    # "Aerial Evade": the spinning part only, without the wind-up and the walk-out.
    "aerial": (0.7, 2.5, 110.0),
    # "Esquiva 5" (the L1 escape since 22 Dec 2026; "Esquiva 1", a back-bend over the hands, warped on James):
    # a deep capoeira duck on the feet, from the start of the drop (0.1 s) to standing tall again (1.3 s).
    "esquiva": (0.1, 1.3, None),
    # Button combos (22 Dec 2026), windows from Tools/probe_moves.py.
    # "Hurricane Kick" spins in the air the whole clip: about two turns.
    "hurricane kick": (0.0, 1.1, 110.0),
    # "Inside Crescent Kick": the leap only, from take-off (0.95 s, after the crouch) to the crouched landing.
    "inside crescent kick": (0.95, 1.95, 110.0),
    # "Butterfly Kick Advancing": both butterfly kicks, from the first lean (0.35 s) to the second landing.
    "butterfly kick": (0.35, 2.55, None),
    # "Flip Kick" (backwards): take-off (0.35 s) to the crouched landing, before it sinks to the floor.
    "flip kick back": (0.35, 1.6, 110.0),
    # "Jumping Backwards Dodge": the drop, the hop back and the landing.
    "dodging back": (0.3, 1.5, None),
    # 23 Dec 2026, windows from the feet and hips (scratch probe of each clip every 1/30 s; mesh X is the body's LEFT).
    # "Dodging Right" and its mirror (checked: an exact mirror, the right foot steps out for one, the left for the
    # other): from the first lean to standing again; the head is off-line from about 0.35 s to 0.85 s.
    "dodging right": (0.1, 1.15, None),
    "dodging right mirrored": (0.1, 1.15, None),
    # "Boxing Dodge Retreat": two dips and a weave, stepping back 47 cm; it ends in the stance it starts in.
    "dodging retreat": (0.0, 2.23, None),
    # "Boxing Taunt" (loops: the last frame is the first) and the small flinch from the front.
    "taunt": (0.0, 1.63, None),
    "standing react small from front": (0.1, 1.1, None),
    # "Hard Landing": from just before the feet touch (0.58 s) through the crouch to standing (2.3 s).
    "hard landing": (0.58, 2.3, None),
    # "Quick Formal Bow": still, the bow (0.45 to 1.4 s), still again.
    "quick formal bow": (0.3, 1.75, None),
    # "Celebrating After A Win": both fists rise (1.1 s), held, lowered (5.5 to 6.4 s). The game skips most of the hold.
    "victory": (0.9, 6.6, None),
    # "Mma Kick Spinning Back": from the wind-up to the stance it ends in, 43 cm to the right and 25 forward.
    "mma kick spinning back": (0.12, 1.65, None),
    # "Back Flip To Uppercut": the crouch (1.3 s), the backflip (take-off 1.52, landing 2.08), the charge forward and
    # the right uppercut (3.0 s), cut as the stepping foot lands (3.42 s), before the next two punches.
    "back flip to uppercut": (1.3, 3.42, 110.0),
    # Standing dodges (23 Dec 2026), windows from the feet and hips (Tools/probe_moves.py and a scratch foot probe).
    # "Cocky Lean Back": from just before the lean (0.35 s) to upright again (1.95 s); deepened by BEND below.
    "cocky lean back": (0.45, 1.95, None),
    # "Boxing Dodge Advance": the first bob and weave only (dip at 0.4 s, the head across to the right by 0.8 s).
    "boxing dodge advance": (0.0, 0.8, None),
    # "Jumping In Place": from the bottom of the crouch to standing again; the game makes the leap, so the hips are
    # held level and only the tuck of the legs is kept.
    "jumping in place": (0.45, 1.45, 100.0),
    # "Esquiva 3": the low capoeira escape to the right, from the step out to back up.
    "esquiva 3": (0.4, 1.65, None),
    # Character select (25 Dec 2026), windows from the hips, feet and right hand (scratch probe every 1/15 s).
    # "Corkscrew Evade" lands on its back (the hips are on the floor by 1.33 s) and has no clean landing on the feet:
    # from the end of the crouch (0.53 s) through the twist to the last frame before the hips drop below 60% of
    # standing height (1.2 s, the right foot just down); the game lands it.
    "corkscrew evade": (0.53, 1.2, 110.0),
    # "Running Forward Flip": from the last stride (0.27 s) through take-off (0.33) to both feet down (0.97).
    "running forward flip": (0.27, 0.97, 110.0),
    # "Flip Kick" (front flip into a kick): the crouch (0.45 s), take-off (0.53), the flip and the kick at its top
    # (0.8-1.3), the landing (left foot 1.53, right 1.67), cut before it sinks into the deep crouch.
    "flip kick": (0.45, 1.75, 110.0),
    # "Standing Backflip" is the same clip as "Backflip" (A_Dodge_BackFlip is its 0.60-1.45 s); this keeps the whole
    # standing version: the crouch and arm swing, take-off (0.67), landing (1.33) and standing tall again (2.0).
    "standing backflip": (0.1, 2.0, 110.0),
    # "Sprint To Backslide": the drop onto the back (0.0-0.4 s), the slide on the back (hips 13 cm up, to 1.0), a
    # backward roll over the shoulders (the hands touch the floor about 1.3-1.55 s) and up on the feet (1.67-1.85).
    "sprint to backslide": (0.0, 1.85, None),
    # The capoeira kicks, from the stance to the stance: "Martelo 2" (the kick at its top 0.47-0.6 s),
    # "Chapa Giratoria 2" (a spinning back kick, its top at 1.87 s), "Queshada 1" (a step and a crescent kick,
    # its top at 2.07 s; the clip ends in the pose it starts in).
    "martelo": (0.0, 1.27, None),
    "chapa giratoria": (0.0, 2.33, None),
    "queshada": (0.0, 2.6, None),
    # Kaede's sword moves keep their whole clips (the right hand's path: mesh X is the body's left, Y forward):
    #   "Withdrawing Sword": reaches across to the left hip (0.27-0.73 s), draws in a rising arc out to the right
    #     (in front of the body at 0.81 s), then holds the blade low behind on the right (1.2 s to the end).
    #   "Sheathing Sword": lifts the blade across (0.3-0.7 s) and brings the hand to the left hip (1.13-1.27 s:
    #     the blade goes in), then back to the side.
    #   "Stable Sword Outward Slash": one cut from the right across the front to the left, in front at 0.87 s.
    #   "Stable Sword Inward Slash": two cuts, right to left (in front at 0.51 s) and back left to right (1.15 s).
    "withdrawing sword": (0.0, 1.5, None),
    "sheathing sword": (0.0, 1.67, None),
    "stable sword outward slash": (0.0, 2.03, None),
    "stable sword inward slash": (0.0, 2.2, None),
}
# A procedural bend added on top of a clip (23 Dec 2026): (bone, degrees) about the body's left-right axis, positive
# bending the top of the body BACK; it eases in over the first third of the window, holds, and eases out over the last.
# "Cocky Lean Back" only leans 10 degrees; this makes it a deep Matrix lean that really takes the chest and head out of
# a high blade's path (the game tests hits on these bones).
BEND = {
    "cocky lean back": [("spine_01", 8.0), ("spine_02", 10.0), ("spine_03", 12.0), ("spine_04", 12.0), ("spine_05", 10.0),
                        ("neck_01", 6.0)],
}
# A move that flies first and then works on the floor: its hips stay centred (it spins about the character) until this
# many seconds into its window, and keep their path after it (the KEEP_HIP_PATH way, measured from that moment).
KEEP_HIP_PATH_FROM = {"back flip to uppercut": 0.80}
# A move with no window yet keeps its whole clip.

# Moves done on the hands and feet: their hips keep their path across the body (minus the clip's overall travel,
# which the game makes by moving the character). Centring the hips of such a move swings the body around them,
# so the hands and feet slide and sink into the floor.
KEEP_HIP_PATH = {"esquiva", "esquiva mirrored", "standing react large from front", "standing react large from back",
                 "standing react large from left", "standing react large from right",
                 # 23 Dec 2026: the standing clips (stance, bow, celebration, taunt, slips, flinch, landing) sway their
                 # hips over planted feet; centring the hips would make the feet skate.
                 "mma idle", "quick formal bow", "victory", "taunt", "dodging right", "dodging right mirrored",
                 "dodging retreat", "standing react small from front", "hard landing", "mma kick spinning back",
                 # Standing dodges (23 Dec 2026): the feet stay planted (or, for the moonwalk, slide as they should)
                 # while the hips sway over them.
                 "hip hop moonwalk", "moonwalk walk", "slide hip hop walk", "hip hop shimmy", "ducking", "esquiva 2",
                 "esquiva 3", "esquiva 4", "cocky lean back", "high left boxing pivot", "high right boxing pivot",
                 "short left boxing side step", "short right boxing side step", "jumping in place",
                 "boxing dodge advance",
                 # 25 Dec 2026: the standing kicks and Kaede's sword moves (planted feet).
                 "martelo", "chapa giratoria", "queshada", "withdrawing sword", "sheathing sword",
                 "stable sword outward slash", "stable sword inward slash"}
# Deaths keep the hips' whole path, drift included: the body falls away from where it stood and stays there.
KEEP_FULL_HIP_PATH = {"standing react death backward", "standing react death forward", "standing react death left",
                      "standing react death right"}
BAKE_FPS = 30

tools = unreal.AssetToolsHelpers.get_asset_tools()
assets = unreal.EditorAssetLibrary
log_lines = []


def log(message):
    log_lines.append(message)
    unreal.log("MixamoImport: " + message)


def fail(message):
    log("FAILED: " + message)
    raise RuntimeError(message)


def fresh_folder(path):
    """Empties path, deleting animations before the meshes and skeletons they need (else the delete fails)."""
    if assets.does_directory_exist(path):
        def order(asset_path):
            data = assets.find_asset_data(asset_path)
            class_name = str(data.asset_class_path.asset_name)
            return {"AnimSequence": 0, "SkeletalMesh": 2, "Skeleton": 3}.get(class_name, 1)
        for asset_path in sorted(assets.list_assets(path, recursive=True), key=order):
            assets.delete_asset(asset_path)
        assets.delete_directory(path)
    assets.make_directory(path)


def import_fbx(filename, destination, skeleton=None):
    """Imports a character (skeleton is None) or an animation for the given skeleton. Returns the asset paths."""
    is_character = skeleton is None
    options = unreal.FbxImportUI()
    options.set_editor_property("import_as_skeletal", True)
    options.set_editor_property("import_mesh", is_character)
    options.set_editor_property("import_animations", not is_character)
    options.set_editor_property("import_materials", is_character)
    options.set_editor_property("import_textures", is_character)
    options.set_editor_property("create_physics_asset", False)
    options.set_editor_property(
        "mesh_type_to_import",
        unreal.FBXImportType.FBXIT_SKELETAL_MESH if is_character else unreal.FBXImportType.FBXIT_ANIMATION)
    if skeleton:
        options.set_editor_property("skeleton", skeleton)

    task = unreal.AssetImportTask()
    task.set_editor_property("filename", filename)
    task.set_editor_property("destination_path", destination)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", True)
    task.set_editor_property("options", options)
    tools.import_asset_tasks([task])
    return list(task.get_editor_property("imported_object_paths"))


def first_of_class(paths, cls):
    for path in paths:
        asset = assets.load_asset(path)
        if isinstance(asset, cls):
            return asset
    return None


def add_bend(keys, times, bend):
    """BEND: turns each listed bone back about the mesh's X axis (the body's left-right) by its degrees times an
    ease-in (the first quarter), hold, ease-out (the last 45%) weight over the clip. Done in component space, so each bone bends about its own joint."""
    def smooth(x):
        x = max(0.0, min(1.0, x))
        return x * x * (3.0 - 2.0 * x)
    count = len(times)
    for index in range(count):
        u = index / float(max(1, count - 1))
        weight = smooth(u / 0.25) * (1.0 - smooth((u - 0.55) / 0.45))
        parent = keys["pelvis"][index] * keys["root"][index]
        chain = ["spine_01", "spine_02", "spine_03", "spine_04", "spine_05", "neck_01"]
        amounts = dict(bend)
        for bone in chain:
            if bone not in keys:
                break
            local = keys[bone][index]
            comp = local * parent
            degrees = amounts.get(bone, 0.0) * weight
            if degrees != 0.0:
                # A negative roll about the mesh's X axis tips the chest back (the head goes to -Y, behind him).
                turn = unreal.Transform(unreal.Vector(0.0, 0.0, 0.0), unreal.Rotator(-degrees, 0.0, 0.0), unreal.Vector(1.0, 1.0, 1.0))
                turned = unreal.Transform(unreal.Vector(0.0, 0.0, 0.0), comp.rotation.rotator(), unreal.Vector(1.0, 1.0, 1.0)) * turn
                comp = unreal.Transform(comp.translation, turned.rotation.rotator(), comp.scale3d)
                new_local = comp * parent.inverse()
                keys[bone][index] = unreal.Transform(local.translation, new_local.rotation.rotator(), local.scale3d)
            parent = comp


def bake_in_place(anim, start, end, max_hip_height, keep_hip_path=False, keep_drift=False, keep_from=None, bend=None):
    """
    Rewrites anim to hold only [start, end] of itself at BAKE_FPS, with the body kept in place:
    the retargeter puts the clip's travel and its spin on the root bone, so the root is reset to identity and the
    spin goes onto the pelvis, which is held over the character (the game moves the character itself).
    """
    library = unreal.AnimationLibrary
    bones = [str(b) for b in library.get_animation_track_names(anim)]
    frames = max(1, int(round((end - start) * BAKE_FPS)))
    times = [min(start + i / float(BAKE_FPS), end) for i in range(frames + 1)]

    keys = {}
    for bone in bones:
        keys[bone] = [library.get_bone_pose_for_time(anim, bone, t, False) for t in times]
    if "root" in keys and "pelvis" in keys:
        travel = keys["root"][-1].translation - keys["root"][0].translation
        log("  %s travels (%.0f, %.0f) cm in mesh space (X the body's left, Y forward)" % (anim.get_name(), travel.x, travel.y))
        pelvis_keys = []
        first_hips = (keys["pelvis"][0] * keys["root"][0]).translation
        last_hips = (keys["pelvis"][-1] * keys["root"][-1]).translation
        # keep_from (KEEP_HIP_PATH_FROM): the hips stay centred before that frame and keep their path from it on.
        from_index = None
        if keep_from is not None:
            from_index = min(len(times) - 1, max(0, int(round(keep_from * BAKE_FPS))))
            first_hips = (keys["pelvis"][from_index] * keys["root"][from_index]).translation
            log("  %s hips drift (%.0f, %.0f) cm from %.2f s on: the game moves the body this far" % (
                anim.get_name(), last_hips.x - first_hips.x, last_hips.y - first_hips.y, keep_from))
        elif keep_hip_path:
            log("  %s hips drift (%.0f, %.0f) cm: the game moves the body this far" % (
                anim.get_name(), last_hips.x - first_hips.x, last_hips.y - first_hips.y))
        for index, (root, pelvis) in enumerate(zip(keys["root"], keys["pelvis"])):
            in_mesh = pelvis * root
            # Hips centred over the character (where hits are counted); only their height and turn are kept.
            location = unreal.Vector(0.0, 0.0, in_mesh.translation.z)
            if from_index is not None and index >= from_index:
                along = (index - from_index) / float(max(1, len(times) - 1 - from_index))
                location.x = in_mesh.translation.x - (first_hips.x + (last_hips.x - first_hips.x) * along)
                location.y = in_mesh.translation.y - (first_hips.y + (last_hips.y - first_hips.y) * along)
            elif keep_hip_path and from_index is None:
                # Their path across the body, less a steady drift from the first frame's hips to the last's.
                along = 0.0 if keep_drift else index / float(max(1, len(times) - 1))
                location.x = in_mesh.translation.x - (first_hips.x + (last_hips.x - first_hips.x) * along)
                location.y = in_mesh.translation.y - (first_hips.y + (last_hips.y - first_hips.y) * along)
            if max_hip_height is not None:
                location.z = min(location.z, max_hip_height)
            pelvis_keys.append(unreal.Transform(location, in_mesh.rotation.rotator(), in_mesh.scale3d))
        keys["pelvis"] = pelvis_keys
        keys["root"] = [unreal.Transform() for _ in times]
    if bend and "pelvis" in keys:
        add_bend(keys, times, bend)
        log("  %s bent back by %.0f degrees at its deepest" % (anim.get_name(), sum(d for _, d in bend)))

    controller = anim.get_editor_property("controller")
    controller.open_bracket(unreal.Text("Bake Dodge move in place"), False)
    controller.set_frame_rate(unreal.FrameRate(BAKE_FPS, 1), False)
    controller.set_number_of_frames(unreal.FrameNumber(frames), False)
    for bone in bones:
        transforms = keys[bone]
        controller.set_bone_track_keys(
            bone,
            [t.translation for t in transforms],
            [t.rotation for t in transforms],
            [t.scale3d for t in transforms],
            False)
    controller.close_bracket(False)


def main():
    # Use the classic FBX importer, which honours FbxImportUI (Interchange would ignore these options).
    unreal.SystemLibrary.execute_console_command(None, "Interchange.FeatureFlags.Import.FBX False")

    if not os.path.isdir(DOWNLOADS):
        fail("No folder " + DOWNLOADS)
    fbx_files = sorted(f for f in os.listdir(DOWNLOADS) if f.lower().endswith(".fbx"))
    log("Found: " + ", ".join(fbx_files))

    # The character: a file that is not one of the moves (Mixamo names animation files after the animation).
    def move_for(name):
        lower = name.lower()
        return next((key for key, _ in MOVES if key in lower), None)

    character_files = [f for f in fbx_files if move_for(f) is None]
    if not character_files:
        fail("No character FBX (downloaded With Skin) in MixamoDownloads")
    character_file = character_files[0]

    # The Mixamo folder is not emptied: re-importing replaces its assets, and deleting a skeleton that other
    # assets in it still use fails part-way.
    if not assets.does_directory_exist(MIXAMO_PATH):
        assets.make_directory(MIXAMO_PATH)
    fresh_folder(RETARGETED_PATH)

    imported = import_fbx(os.path.join(DOWNLOADS, character_file), MIXAMO_PATH)
    source_mesh = first_of_class(imported, unreal.SkeletalMesh)
    if not source_mesh:
        fail("Importing " + character_file + " made no skeletal mesh: " + str(imported))
    source_skeleton = source_mesh.get_editor_property("skeleton")
    log("Character: " + character_file + " -> " + source_mesh.get_path_name())

    # The move animations, on the Mixamo skeleton.
    move_sources = {}
    for name in fbx_files:
        key = move_for(name)
        if key is None or key in move_sources:
            continue
        imported = import_fbx(os.path.join(DOWNLOADS, name), MIXAMO_PATH, source_skeleton)
        animation = first_of_class(imported, unreal.AnimSequence)
        if not animation:
            log("Skipped " + name + ": no animation imported (" + str(imported) + ")")
            continue
        move_sources[key] = animation
        log("Move " + key + ": " + name + " -> " + animation.get_path_name()
            + " (" + str(round(animation.get_editor_property("sequence_length"), 2)) + " s)")
    if not move_sources:
        fail("No move animations imported; names must contain flip, roll or slide")

    # Retarget them onto the UE5 mannequin.
    target_mesh = assets.load_asset(MANNY_MESH)
    # The IK Rigs and retargeter are made once and kept: they only depend on the two skeletons.
    # (Delete /Game/Dodge/Retarget to make them again, for example after changing the Mixamo character.)
    retargeter_path = RETARGET_PATH + "/RTG_Mixamo_To_Manny"
    if assets.does_asset_exist(retargeter_path):
        retargeter = assets.load_asset(retargeter_path)
        log("Retargeter reused: " + retargeter.get_path_name())
    else:
        if not assets.does_directory_exist(RETARGET_PATH):
            assets.make_directory(RETARGET_PATH)
        source_rig = tools.create_asset("IK_Mixamo", RETARGET_PATH, unreal.IKRigDefinition, unreal.IKRigDefinitionFactory())
        target_rig = tools.create_asset("IK_Manny_Dodge", RETARGET_PATH, unreal.IKRigDefinition, unreal.IKRigDefinitionFactory())
        retargeter = tools.create_asset("RTG_Mixamo_To_Manny", RETARGET_PATH, unreal.IKRetargeter, unreal.IKRetargetFactory())
        unreal.IKRetargetBatchOperation.auto_generate_retarget_assets(source_mesh, target_mesh, source_rig, target_rig, retargeter)
        assets.save_directory(RETARGET_PATH)
        log("Retargeter generated: " + retargeter.get_path_name())

    inputs = unreal.IKRetargetBatchOperationInputs()
    inputs.set_editor_property("assets_to_retarget", [assets.find_asset_data(a.get_path_name()) for a in move_sources.values()])
    inputs.set_editor_property("source_mesh", source_mesh)
    inputs.set_editor_property("target_mesh", target_mesh)
    inputs.set_editor_property("ik_retarget_asset", retargeter)
    inputs.set_editor_property("target_path", RETARGETED_PATH)
    inputs.set_editor_property("suffix", "_Manny")
    inputs.set_editor_property("overwrite_existing_files", True)
    inputs.set_editor_property("include_referenced_assets", False)
    results = unreal.IKRetargetBatchOperation.run_batch_retarget(inputs)
    log("Retargeted: " + ", ".join(str(r.get_editor_property("package_name")) for r in results))

    # Give each move its fixed name, with root motion off: the game moves the character itself.
    for key, final_name in MOVES:
        source = move_sources.get(key)
        if not source:
            log("No animation for " + key + "; that move stays code-driven")
            continue
        retargeted_path = RETARGETED_PATH + "/" + source.get_name() + "_Manny"
        if not assets.does_asset_exist(retargeted_path):
            log("Missing retargeted asset " + retargeted_path)
            continue
        final_path = FINAL_PATH + "/" + final_name
        if assets.does_asset_exist(final_path):
            assets.delete_asset(final_path)
        final = assets.duplicate_asset(retargeted_path, final_path)
        final.set_editor_property("enable_root_motion", False)
        start, end, max_hip_height = WINDOWS.get(key, (0.0, final.get_editor_property("sequence_length"), None))
        bake_in_place(final, start, end, max_hip_height, key in KEEP_HIP_PATH or key in KEEP_FULL_HIP_PATH,
                      key in KEEP_FULL_HIP_PATH, KEEP_HIP_PATH_FROM.get(key), BEND.get(key))
        assets.save_asset(final_path)
        log(key + " -> " + final_path + " (" + str(round(final.get_editor_property("sequence_length"), 2)) + " s)")


try:
    main()
    log("DONE")
finally:
    os.makedirs(os.path.dirname(REPORT), exist_ok=True)
    with open(REPORT, "w") as report:
        report.write("\n".join(log_lines) + "\n")
