"""
Imports the Megascans packs Level 2 (the frozen pass) uses from Dodge/FabDownloads into /Game/Dodge/Fab/Level2/<folder>:

  snow_surface       Fresh Windswept Snow: a 4K surface scan of 2 x 2 m. Maps only (BaseColor, Normal, Roughness,
                     AO); the level 2 materials (Tools/make_snow_materials.py) project it in world space onto
                     everything that carries snow.
  rock_cliff_large   Tundra Icelandic Rock Cliff Volcanic Large 08 (Mid FBX, 6.7 x 3.5 x 3.1 m) and its 2K maps.
  rock_cliff_medium  Tundra Icelandic Rock Cliff Volcanic Medium 08 (Mid FBX, 20.5 x 8 x 6.5 m) and its 2K maps.
  snow_embankment    Snow Embankment (Mid FBX, 4.7 x 2.1 x 1 m) and its 2K maps.

The meshes are opaque, single closed scans: Nanite off, no collision, no lightmap UVs, the file's normals kept, no
materials (the game dresses each slot, see DodgeArenaSnow.cpp). Textures: Normal as a normal map, Roughness and AO
as linear masks.

Run it in a real editor (mesh build and Nanite settings are ignored in a commandlet); it quits when done:
  UnrealEditor Dodge.uproject -ExecutePythonScript="$PWD/Tools/import_snow_fab.py" -unattended -nosplash -nosound -windowed -ResX=640 -ResY=360
Pass folder names after the script path to import only those. Writes Saved/snow_fab.txt with each mesh's bounds.
"""

import os
import sys
import unreal

PROJECT_DIR = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
SOURCE = os.path.join(PROJECT_DIR, "FabDownloads")
DEST = "/Game/Dodge/Fab/Level2"
tools = unreal.AssetToolsHelpers.get_asset_tools()
assets = unreal.EditorAssetLibrary
REPORT = []

FOLDERS = ["snow_surface", "rock_cliff_large", "rock_cliff_medium", "snow_embankment"]
only = [a for a in sys.argv[1:] if not a.endswith(".py")]

MAPS = [("Normal", ["_normal"]), ("BaseColor", ["basecolor"]), ("Roughness", ["roughness"]), ("AO", ["_ao."])]
SKIP = ["gloss", "cavity", "specular", "bump", "displacement", "transmission"]


def log(text):
    unreal.log("DodgeSnowFab: " + text)
    REPORT.append(text)


def kind_of(name):
    lower = name.lower()
    if any(w in lower for w in SKIP):
        return None
    for kind, words in MAPS:
        if any(w in lower for w in words):
            return kind
    return None


def task_for(path, destination, options=None):
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", path)
    task.set_editor_property("destination_path", destination)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", True)
    if options is not None:
        task.set_editor_property("options", options)
    return task


def save(asset):
    asset.modify()
    assets.save_asset(asset.get_path_name(), only_if_is_dirty=False)


def import_textures(folder, destination):
    done = {}
    for name in sorted(os.listdir(folder)):
        if not name.lower().endswith((".jpg", ".png")):
            continue
        kind = kind_of(name)
        if not kind or kind in done:
            continue
        task = task_for(os.path.join(folder, name), destination + "/Textures")
        tools.import_asset_tasks([task])
        paths = task.get_editor_property("imported_object_paths")
        texture = unreal.load_asset(paths[0]) if paths else None
        if not texture:
            log("%s: texture %s failed" % (os.path.basename(folder), name))
            continue
        if kind == "Normal":
            texture.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
            texture.set_editor_property("srgb", False)
        elif kind in ("Roughness", "AO"):
            texture.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
            texture.set_editor_property("srgb", False)
        save(texture)
        done[kind] = texture.get_path_name()
    for kind, path in sorted(done.items()):
        log("%s %s: %s" % (os.path.basename(folder), kind, path))


def fbx_options():
    options = unreal.FbxImportUI()
    options.set_editor_property("import_mesh", True)
    options.set_editor_property("import_as_skeletal", False)
    options.set_editor_property("import_materials", False)
    options.set_editor_property("import_textures", False)
    options.set_editor_property("import_animations", False)
    data = options.get_editor_property("static_mesh_import_data")
    data.set_editor_property("combine_meshes", True)
    data.set_editor_property("auto_generate_collision", False)
    data.set_editor_property("generate_lightmap_u_vs", False)
    data.set_editor_property("normal_import_method", unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS)
    try:
        data.set_editor_property("build_nanite", False)
    except Exception:
        pass
    return options


def import_fbx(path, destination):
    task = task_for(path, destination, fbx_options())
    tools.import_asset_tasks([task])
    meshes = [unreal.load_asset(p) for p in task.get_editor_property("imported_object_paths")]
    return [m for m in meshes if isinstance(m, unreal.StaticMesh)]


def finish_mesh(mesh):
    slots = mesh.get_editor_property("static_materials")
    for slot in slots:
        slot.set_editor_property("material_interface", None)
    mesh.set_editor_property("static_materials", slots)
    subsystem = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    if subsystem:
        for lod in range(subsystem.get_lod_count(mesh)):
            settings = subsystem.get_lod_build_settings(mesh, lod)
            settings.set_editor_property("recompute_normals", False)
            settings.set_editor_property("recompute_tangents", True)
            settings.set_editor_property("generate_lightmap_u_vs", False)
            subsystem.set_lod_build_settings(mesh, lod, settings)
        # Nanite off (Dec 2026, performance): the Mid scans are only 2.5-10k triangles, so Nanite buys nothing, and
        # level 2 turns Nanite shadows off (r.Shadow.Nanite 0, see DodgeArenaSnow.cpp): its fixed cost into the moon's
        # shadow cascades was ~1.4 ms a frame at 3200x1800. As ordinary meshes they cast ordinary shadows.
        nanite = mesh.get_editor_property("nanite_settings")
        nanite.set_editor_property("enabled", False)
        subsystem.set_nanite_settings(mesh, nanite, True)
        try:
            subsystem.remove_collisions(mesh)
        except Exception:
            pass
    save(mesh)


def describe(mesh):
    box = mesh.get_bounding_box()
    slots = [str(m.get_editor_property("material_slot_name")) for m in mesh.static_materials]
    try:
        tris = mesh.get_num_triangles(0)
    except Exception:
        tris = -1
    nanite = mesh.get_editor_property("nanite_settings").get_editor_property("enabled")
    log("%s: x %.0f..%.0f  y %.0f..%.0f  z %.0f..%.0f  tris %d  nanite %s  slots %s" % (
        mesh.get_path_name(), box.min.x, box.max.x, box.min.y, box.max.y, box.min.z, box.max.z, tris, nanite, ", ".join(slots)))


def main():
    unreal.SystemLibrary.execute_console_command(None, "Interchange.FeatureFlags.Import.FBX False")
    for folder in FOLDERS:
        if only and folder not in only:
            continue
        root = os.path.join(SOURCE, folder)
        destination = DEST + "/" + folder
        import_textures(root, destination)
        fbx = [f for f in os.listdir(root) if f.lower().endswith(".fbx")]
        if not fbx:
            continue
        for mesh in import_fbx(os.path.join(root, fbx[0]), destination):
            finish_mesh(mesh)
            describe(mesh)


main()
with open(os.path.join(PROJECT_DIR, "Saved", "snow_fab.txt"), "w") as out:
    out.write("\n".join(REPORT) + "\nDONE\n")
unreal.SystemLibrary.quit_editor()
