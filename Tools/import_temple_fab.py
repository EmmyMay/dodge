"""
Imports the Fab packs the mountain temple uses from Dodge/FabDownloads into /Game/Dodge/Fab/<folder>:

  cherry_tree         SM_CherryBlossomTree: LOD1 file as LOD 0, LOD2 file as LOD 1 (the 1.33 M triangle LOD0
                      file is too heavy for six trees). Vertex colours kept (the blossom's colours are in them),
                      the file's normals kept, no collision, no Nanite. Bark textures.
  shrine_roof_bottom  Megascans Modular Shrine Roof pieces (mesh UVs) and their maps.
  shrine_roof_top
  shrine_roof_apex
  shrine_stairs       Megascans Japanese Shrine Stairs (mesh UVs), for the flight up to the hall's platform.
  roof_tiles          Megascans surfaces: maps only. The game puts them on its own meshes, whose UVs
  wooden_facade       (Tools/make_temple.py) are box-projected in metres.
  shrine_stone_floor

No materials are made here: the game builds its own from M_DodgeTemplePBR with these textures.
Run it in a real editor (mesh build and LOD settings are ignored in a commandlet); it quits when done:
  UnrealEditor Dodge.uproject -ExecutePythonScript="$PWD/Tools/import_temple_fab.py" -unattended -nosplash -nosound -windowed -ResX=640 -ResY=360
Pass folder names after the script path to import only those. Writes Saved/temple_fab.txt, and the roof pieces'
vertices to Saved/fab_dump/<piece>.txt (for fitting them to the hall).
"""

import os
import sys
import unreal

PROJECT_DIR = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
SOURCE = os.path.join(PROJECT_DIR, "FabDownloads")
DEST = "/Game/Dodge/Fab"
tools = unreal.AssetToolsHelpers.get_asset_tools()
assets = unreal.EditorAssetLibrary
REPORT = []

FOLDERS = ["cherry_tree", "shrine_roof_bottom", "shrine_roof_top", "shrine_roof_apex", "roof_tiles", "wooden_facade",
           "shrine_stone_floor", "shrine_stairs"]
only = [a for a in sys.argv[1:] if not a.endswith(".py")]

MAPS = [("Normal", ["_normal", "_n."]), ("BaseColor", ["basecolor", "_d."]), ("Roughness", ["roughness"]), ("AO", ["_ao"])]
SKIP = ["gloss", "cavity", "specular", "bump", "displacement"]


def log(text):
    unreal.log("DodgeTempleFab: " + text)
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


def import_textures(folder, destination):
    done = {}
    for walk_root, _, files in os.walk(folder):
        for name in sorted(files):
            if not name.lower().endswith((".jpg", ".png")):
                continue
            kind = kind_of(name)
            if not kind or kind in done:
                continue
            task = task_for(os.path.join(walk_root, name), destination + "/Textures")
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
            assets.save_loaded_asset(texture)
            done[kind] = texture.get_path_name()
    for kind, path in sorted(done.items()):
        log("%s %s: %s" % (os.path.basename(folder), kind, path))


def fbx_options(uniform_scale=1.0):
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
    data.set_editor_property("vertex_color_import_option", unreal.VertexColorImportOption.REPLACE)
    data.set_editor_property("normal_import_method", unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS)
    data.set_editor_property("import_uniform_scale", uniform_scale)
    try:
        data.set_editor_property("build_nanite", False)
    except Exception:
        pass
    return options


def import_fbx(path, destination, uniform_scale=1.0):
    task = task_for(path, destination, fbx_options(uniform_scale))
    tools.import_asset_tasks([task])
    meshes = [unreal.load_asset(p) for p in task.get_editor_property("imported_object_paths")]
    return [m for m in meshes if isinstance(m, unreal.StaticMesh)]


def describe(mesh):
    box = mesh.get_bounding_box()
    subsystem = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    lods = subsystem.get_lod_count(mesh) if subsystem else -1
    tris = []
    for lod in range(max(lods, 1)):
        try:
            tris.append(str(mesh.get_num_triangles(lod)))
        except Exception:
            pass
    slots = [str(m.get_editor_property("material_slot_name")) for m in mesh.static_materials]
    sizes = ""
    if subsystem:
        try:
            sizes = " screen sizes %s" % ", ".join("%.3f" % s for s in subsystem.get_lod_screen_sizes(mesh))
        except Exception as error:
            sizes = " (screen sizes unknown: %s)" % error
    log("%s: x %.0f..%.0f  y %.0f..%.0f  z %.0f..%.0f  lods %d  tris %s%s  slots %s" % (
        mesh.get_path_name(), box.min.x, box.max.x, box.min.y, box.max.y, box.min.z, box.max.z, lods, "/".join(tris),
        sizes, ", ".join(slots)))


def finish_mesh(mesh, keep_normals=True):
    slots = mesh.get_editor_property("static_materials")
    for slot in slots:
        slot.set_editor_property("material_interface", None)
    mesh.set_editor_property("static_materials", slots)
    subsystem = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    if subsystem:
        for lod in range(subsystem.get_lod_count(mesh)):
            settings = subsystem.get_lod_build_settings(mesh, lod)
            settings.set_editor_property("recompute_normals", not keep_normals)
            settings.set_editor_property("recompute_tangents", True)
            settings.set_editor_property("generate_lightmap_u_vs", False)
            subsystem.set_lod_build_settings(mesh, lod, settings)
        nanite = mesh.get_editor_property("nanite_settings")
        nanite.set_editor_property("enabled", False)
        subsystem.set_nanite_settings(mesh, nanite, True)
        try:
            subsystem.remove_collisions(mesh)
        except Exception:
            pass
    assets.save_loaded_asset(mesh)


def dump(mesh, name):
    out_dir = os.path.join(PROJECT_DIR, "Saved", "fab_dump")
    os.makedirs(out_dir, exist_ok=True)
    with open(os.path.join(out_dir, name + ".txt"), "w") as out:
        sections = mesh.get_num_sections(0)
        for section in range(sections):
            data = unreal.ProceduralMeshLibrary.get_section_from_static_mesh(mesh, 0, section)
            vertices, triangles = data[0], data[1]
            uvs = data[3]
            out.write("section %d %d %d\n" % (section, len(vertices), len(triangles) // 3))
            for i, v in enumerate(vertices):
                uv = uvs[i] if i < len(uvs) else unreal.Vector2D(0, 0)
                out.write("v %.2f %.2f %.2f %.4f %.4f\n" % (v.x, v.y, v.z, uv.x, uv.y))
            for t in range(0, len(triangles), 3):
                out.write("f %d %d %d\n" % (triangles[t], triangles[t + 1], triangles[t + 2]))


def main():
    unreal.SystemLibrary.execute_console_command(None, "Interchange.FeatureFlags.Import.FBX False")
    subsystem = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    for folder in FOLDERS:
        if only and folder not in only:
            continue
        root = os.path.join(SOURCE, folder)
        destination = DEST + "/" + folder
        import_textures(root, destination)
        if folder == "cherry_tree":
            # The tree's FBX is in metres (it comes in 11 units wide), so scale it up to centimetres.
            meshes = import_fbx(os.path.join(root, "SM_CherryBlossomTree_LOD1.fbx"), destination, 100.0)
            if not meshes:
                log("cherry tree import failed")
                continue
            tree = meshes[0]
            if subsystem:
                result = subsystem.import_lod(tree, 1, os.path.join(root, "SM_CherryBlossomTree_LOD2.fbx"))
                log("cherry tree LOD 1 import: %s" % result)
            finish_mesh(tree)
            if subsystem:
                try:
                    subsystem.set_lod_screen_sizes(tree, [1.0, 0.45])
                except Exception as error:
                    log("could not set screen sizes: %s" % error)
            assets.save_loaded_asset(tree)
            describe(tree)
        elif folder.startswith("shrine_roof") or folder == "shrine_stairs":
            fbx = [f for f in os.listdir(root) if f.lower().endswith(".fbx")]
            meshes = import_fbx(os.path.join(root, fbx[0]), destination)
            for mesh in meshes:
                finish_mesh(mesh)
                describe(mesh)
                dump(mesh, folder)


main()
with open(os.path.join(PROJECT_DIR, "Saved", "temple_fab.txt"), "w") as out:
    out.write("\n".join(REPORT) + "\nDONE\n")
unreal.SystemLibrary.quit_editor()
