"""
Imports the Fab downloads unpacked in Dodge/FabDownloads/<name>/ into /Game/Dodge/Fab/<name>.

Each folder holds one mesh (.fbx or .obj) and its texture maps. The script:
  1. imports the maps as textures (base colour in sRGB, the rest linear, normals as normal maps),
  2. makes the master material M_DodgePBR (once), from the first set of maps it finds,
  3. imports the mesh without its own materials and gives it an instance of M_DodgePBR with its maps.

Surfaces (texture sets with no mesh, for the floor and walls) get instances of M_DodgePBR_Floor or
M_DodgePBR_Wall, which map the texture by world position so it tiles across any size of block.

Run it headless (materials need a renderer, so no -nullrhi):
  UnrealEditor Dodge.uproject -run=pythonscript -script="$PWD/Tools/import_fab.py" -unattended -nosplash -nosound -AllowCommandletRendering
"""

import os
import unreal

PROJECT_DIR = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
SOURCE = os.path.join(PROJECT_DIR, "FabDownloads")
DEST = "/Game/Dodge/Fab"
MATERIALS = "/Game/Dodge/Materials"

lib = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
assets = unreal.EditorAssetLibrary

# Which file is which map, by words in its name. First match wins.
MAP_WORDS = [
    ("Normal", ["normal_directx", "normal"]),
    ("BaseColor", ["basecolor", "base_color", "albedo", "diffuse"]),
    ("Roughness", ["roughness"]),
    ("AO", ["mixed_ao", "_ao"]),
]
SKIP_WORDS = ["opengl", "gloss", "cavity", "specular", "bump", "displacement", "metallic", "internal_ground"]


REPORT = []


def log(text):
    unreal.log("DodgeFab: " + text)
    REPORT.append(text)


def already_imported(destination):
    return assets.does_directory_exist(destination) and any(
        isinstance(unreal.load_asset(p), unreal.StaticMesh) for p in assets.list_assets(destination, recursive=False))


def classify(filename):
    lower = filename.lower()
    if any(word in lower for word in SKIP_WORDS):
        return None
    for kind, words in MAP_WORDS:
        if any(word in lower for word in words):
            return kind
    return None


def import_files(files, destination):
    tasks = []
    for path in files:
        task = unreal.AssetImportTask()
        task.set_editor_property("filename", path)
        task.set_editor_property("destination_path", destination)
        task.set_editor_property("automated", True)
        task.set_editor_property("replace_existing", True)
        task.set_editor_property("save", True)
        tasks.append(task)
    tools.import_asset_tasks(tasks)
    imported = []
    for task in tasks:
        imported.extend(task.get_editor_property("imported_object_paths"))
    return imported


def import_maps(folder, destination):
    """Imports the texture maps in folder; returns {kind: texture}."""
    found = {}
    for name in sorted(os.listdir(folder)):
        if not name.lower().endswith((".png", ".jpg", ".jpeg", ".tga")):
            continue
        kind = classify(name)
        if kind and kind not in found:
            found[kind] = os.path.join(folder, name)
    maps = {}
    for kind, path in found.items():
        imported = import_files([path], destination + "/Textures")
        texture = unreal.load_asset(imported[0]) if imported else None
        if not texture:
            continue
        if kind == "Normal":
            texture.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
            texture.set_editor_property("srgb", False)
        elif kind in ("Roughness", "AO"):
            texture.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
            texture.set_editor_property("srgb", False)
        assets.save_loaded_asset(texture)
        maps[kind] = texture
    log("%s maps: %s" % (os.path.basename(folder), ", ".join(sorted(maps))))
    return maps


SAMPLERS = {
    "BaseColor": unreal.MaterialSamplerType.SAMPLERTYPE_COLOR,
    "Normal": unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL,
    "Roughness": unreal.MaterialSamplerType.SAMPLERTYPE_MASKS,
    "AO": unreal.MaterialSamplerType.SAMPLERTYPE_MASKS,
}


def make_master(name, uv_mode, defaults):
    """uv_mode: 'mesh' uses the mesh's UVs, 'floor' world X/Y, 'wall' world (X+Y)/Z. Tiling: cm per repeat."""
    path = MATERIALS + "/" + name
    if assets.does_asset_exist(path):
        return unreal.load_asset(path)
    mat = tools.create_asset(name, MATERIALS, unreal.Material, unreal.MaterialFactoryNew())

    if uv_mode == "mesh":
        coords = lib.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -1400, 0)
        scale = lib.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -1400, 150)
        scale.set_editor_property("parameter_name", "UVScale")
        scale.set_editor_property("default_value", 1.0)
        uv = lib.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1200, 0)
        lib.connect_material_expressions(coords, "", uv, "A")
        lib.connect_material_expressions(scale, "", uv, "B")
    else:
        world = lib.create_material_expression(mat, unreal.MaterialExpressionWorldPosition, -1700, 0)
        tiling = lib.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -1700, 200)
        tiling.set_editor_property("parameter_name", "Tiling")
        tiling.set_editor_property("default_value", 200.0)
        if uv_mode == "floor":
            plane = lib.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1500, 0)
            plane.set_editor_property("r", True)
            plane.set_editor_property("g", True)
            plane.set_editor_property("b", False)
            lib.connect_material_expressions(world, "", plane, "")
        else:
            # Walls run along X or Y: X+Y goes along either wall, Z goes up it.
            along_x = lib.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1550, -100)
            along_x.set_editor_property("r", True)
            along_y = lib.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1550, 0)
            along_y.set_editor_property("g", True)
            up = lib.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1550, 100)
            up.set_editor_property("b", True)
            for node in (along_x, along_y, up):
                lib.connect_material_expressions(world, "", node, "")
            along = lib.create_material_expression(mat, unreal.MaterialExpressionAdd, -1400, -50)
            lib.connect_material_expressions(along_x, "", along, "A")
            lib.connect_material_expressions(along_y, "", along, "B")
            down = lib.create_material_expression(mat, unreal.MaterialExpressionOneMinus, -1400, 100)
            lib.connect_material_expressions(up, "", down, "")
            plane = lib.create_material_expression(mat, unreal.MaterialExpressionAppendVector, -1300, 0)
            lib.connect_material_expressions(along, "", plane, "A")
            lib.connect_material_expressions(down, "", plane, "B")
        uv = lib.create_material_expression(mat, unreal.MaterialExpressionDivide, -1200, 0)
        lib.connect_material_expressions(plane, "", uv, "A")
        lib.connect_material_expressions(tiling, "", uv, "B")

    samples = {}
    for index, kind in enumerate(["BaseColor", "Normal", "Roughness", "AO"]):
        node = lib.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -900, index * 260)
        node.set_editor_property("parameter_name", kind + "Map")
        node.set_editor_property("sampler_type", SAMPLERS[kind])
        if defaults.get(kind):
            node.set_editor_property("texture", defaults[kind])
        lib.connect_material_expressions(uv, "", node, "UVs")
        samples[kind] = node

    tint = lib.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -700, -200)
    tint.set_editor_property("parameter_name", "Tint")
    tint.set_editor_property("default_value", unreal.LinearColor(1, 1, 1, 1))
    base = lib.create_material_expression(mat, unreal.MaterialExpressionMultiply, -500, 0)
    lib.connect_material_expressions(samples["BaseColor"], "RGB", base, "A")
    lib.connect_material_expressions(tint, "", base, "B")
    lib.connect_material_property(base, "", unreal.MaterialProperty.MP_BASE_COLOR)
    lib.connect_material_property(samples["Normal"], "RGB", unreal.MaterialProperty.MP_NORMAL)

    rough_scale = lib.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -700, 650)
    rough_scale.set_editor_property("parameter_name", "RoughnessScale")
    rough_scale.set_editor_property("default_value", 1.0)
    rough = lib.create_material_expression(mat, unreal.MaterialExpressionMultiply, -500, 550)
    lib.connect_material_expressions(samples["Roughness"], "R", rough, "A")
    lib.connect_material_expressions(rough_scale, "", rough, "B")
    lib.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    lib.connect_material_property(samples["AO"], "R", unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)

    lib.recompile_material(mat)
    assets.save_loaded_asset(mat)
    log("made master " + path)
    return mat


def make_instance(master, name, destination, maps):
    path = destination + "/" + name
    if assets.does_asset_exist(path):
        assets.delete_asset(path)
    instance = tools.create_asset(name, destination, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    instance.set_editor_property("parent", master)
    for kind, texture in maps.items():
        lib.set_material_instance_texture_parameter_value(instance, kind + "Map", texture)
    lib.update_material_instance(instance)
    assets.save_loaded_asset(instance)
    return instance


def import_mesh(path, destination):
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", path)
    task.set_editor_property("destination_path", destination)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", True)
    if path.lower().endswith(".fbx"):
        options = unreal.FbxImportUI()
        options.set_editor_property("import_mesh", True)
        options.set_editor_property("import_as_skeletal", False)
        options.set_editor_property("import_materials", False)
        options.set_editor_property("import_textures", False)
        options.set_editor_property("import_animations", False)
        mesh_data = options.get_editor_property("static_mesh_import_data")
        mesh_data.set_editor_property("combine_meshes", True)
        task.set_editor_property("options", options)
    tools.import_asset_tasks([task])
    # An OBJ can come in as several meshes (one per object); they share one origin, so the game places them together.
    meshes = []
    for object_path in task.get_editor_property("imported_object_paths"):
        loaded = unreal.load_asset(object_path)
        if isinstance(loaded, unreal.StaticMesh):
            meshes.append(loaded)
    return meshes


def main():
    # The classic FBX importer honours FbxImportUI (no materials); OBJ goes through Interchange.
    unreal.SystemLibrary.execute_console_command(None, "Interchange.FeatureFlags.Import.FBX False")

    folders = sorted(f for f in os.listdir(SOURCE) if os.path.isdir(os.path.join(SOURCE, f)))
    for name in folders:
        root = os.path.join(SOURCE, name)
        destination = DEST + "/" + name
        mesh_files = []
        texture_folder = root
        for walk_root, _, files in os.walk(root):
            for f in files:
                lower = f.lower()
                if lower.endswith((".fbx", ".obj")):
                    mesh_files.append(os.path.join(walk_root, f))
                if classify(f) == "BaseColor":
                    texture_folder = walk_root
        if mesh_files and already_imported(destination):
            log("%s: already imported" % name)
            continue
        maps = import_maps(texture_folder, destination)
        if "BaseColor" not in maps:
            log("%s: no base colour map, skipped" % name)
            continue

        is_surface = not mesh_files
        uv_mode = "mesh" if not is_surface else ("wall" if "wall" in name else "floor")
        master = make_master({"mesh": "M_DodgePBR", "floor": "M_DodgePBR_Floor", "wall": "M_DodgePBR_Wall"}[uv_mode], uv_mode, maps)
        instance = make_instance(master, "MI_" + name, destination, maps)

        if is_surface:
            log("%s: surface material %s" % (name, instance.get_path_name()))
            continue
        if "wall" in name:
            # The wall's maps also make a world-mapped surface for plain wall blocks.
            wall_master = make_master("M_DodgePBR_Wall", "wall", maps)
            make_instance(wall_master, "MI_%s_surface" % name, destination, maps)
        meshes = import_mesh(mesh_files[0], destination)
        if not meshes:
            log("%s: mesh import failed" % name)
            continue
        for mesh in meshes:
            for slot in range(len(mesh.get_editor_property("static_materials"))):
                mesh.set_material(slot, instance)
            assets.save_loaded_asset(mesh)
            box = mesh.get_bounding_box()
            log("%s: mesh %s size %.1f x %.1f x %.1f, min z %.1f" % (
                name, mesh.get_path_name(), box.max.x - box.min.x, box.max.y - box.min.y, box.max.z - box.min.z, box.min.z))


main()
with open(os.path.join(PROJECT_DIR, "Saved", "DodgeFab.txt"), "w") as report:
    report.write("\n".join(REPORT) + "\n")
