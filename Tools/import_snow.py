"""
Imports Level 2's pieces (binary glTF) from SnowSource (made by Tools/make_snow.py) into /Game/Dodge/Level2.
A copy of Tools/import_temple.py with its own folders and Nanite / distance-field choices.

  UnrealEditor Dodge.uproject -ExecutePythonScript="$PWD/Tools/import_snow.py" -unattended -nosplash -nosound -windowed -ResX=640 -ResY=360

It runs in a real editor (it opens a small window and quits when done), because a mesh's build settings,
which decide whether the file's normals are kept, cannot be changed from a -run=pythonscript commandlet.
Pass piece names after the script path to import only some, e.g. -ExecutePythonScript="$PWD/Tools/import_temple.py Temple_Hall".

It imports through an Interchange pipeline of its own:
  - the files' own normals are kept (recomputing them would smooth every bevel and hard edge),
  - their vertex colours are kept (a tone per flagstone, darker bevels, the blossom's shades),
  - Nanite is on for the dense pieces, distance fields are off for the huge far ones (mountains, land),
  - no collision, no lightmap UVs, no materials (the game gives each slot its material by name).
Writes Saved/temple_import.txt with each mesh's bounds, slots and whether its normals were kept.
"""

import os
import sys
import unreal

PROJECT_DIR = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
SOURCE = os.path.join(PROJECT_DIR, "SnowSource")
DEST = "/Game/Dodge/Level2"
tools = unreal.AssetToolsHelpers.get_asset_tools()
REPORT = []

# Nanite on the big simple pieces only: on this Mac it scrambles pieces built from many small separate parts
# (the paving came out with missing triangles, the blossom as shards).
NANITE = set()  # Level 2 meshes stay non-Nanite: r.Shadow.Nanite is off there (GPU pass, 23 Dec 2026)
NO_DISTANCE_FIELD = {"Snow_Mist", "Snow_Flake", "FX_SoftDisc", "FX_Annulus", "Ice_Icicle", "Ice_Shard"}

only = [a for a in sys.argv[1:] if not a.endswith(".py")]


def try_set(obj, name, value):
    try:
        obj.set_editor_property(name, value)
        return True
    except Exception as error:
        REPORT.append("could not set %s: %s" % (name, error))
        return False


def make_pipeline(piece):
    pipeline = unreal.InterchangeGenericAssetsPipeline()
    common = pipeline.get_editor_property("common_meshes_properties")
    try_set(common, "recompute_normals", False)
    try_set(common, "recompute_tangents", False)
    try_set(common, "remove_degenerates", False)
    try_set(common, "compute_weighted_normals", False)
    try_set(common, "vertex_color_import_option", unreal.InterchangeVertexColorImportOption.IVCIO_REPLACE)
    mesh = pipeline.get_editor_property("mesh_pipeline")
    try_set(mesh, "build_nanite", piece in NANITE)
    try_set(mesh, "generate_lightmap_u_vs", False)
    if piece in NO_DISTANCE_FIELD:
        try_set(mesh, "distance_field_resolution_scale", 0.0)
    return pipeline


for name in sorted(os.listdir(SOURCE)):
    if not name.endswith(".glb"):
        continue
    piece = name[:-4]
    if only and piece not in only:
        continue
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", os.path.join(SOURCE, name))
    task.set_editor_property("destination_path", DEST)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("save", True)
    stack = unreal.InterchangePipelineStackOverride()
    stack.add_pipeline(make_pipeline(piece))
    task.set_editor_property("options", stack)
    tools.import_asset_tasks([task])
    imported = [unreal.load_asset(path) for path in task.get_editor_property("imported_object_paths")]
    meshes = [a for a in imported if isinstance(a, unreal.StaticMesh)]
    # The importer makes a material for each glTF material; the game sets its own, so clear the slots and
    # delete those.
    for asset in meshes:
        slots = asset.get_editor_property("static_materials")
        for slot in slots:
            slot.set_editor_property("material_interface", None)
        asset.set_editor_property("static_materials", slots)
        unreal.EditorAssetLibrary.save_loaded_asset(asset)
    for other in imported:
        if other and not isinstance(other, unreal.StaticMesh):
            unreal.EditorAssetLibrary.delete_asset(other.get_path_name())
    # Keep the file's normals. The build settings can only be changed from a running editor (not a commandlet),
    # so this script is run with -ExecutePythonScript (see the top).
    for asset in meshes:
        try:
            settings = unreal.EditorStaticMeshLibrary.get_lod_build_settings(asset, 0)
            settings.set_editor_property("recompute_normals", False)
            settings.set_editor_property("recompute_tangents", True)
            settings.set_editor_property("remove_degenerates", False)
            if piece in NO_DISTANCE_FIELD:
                settings.set_editor_property("distance_field_resolution_scale", 0.0)
            unreal.EditorStaticMeshLibrary.set_lod_build_settings(asset, 0, settings)
            subsystem = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
            nanite = asset.get_editor_property("nanite_settings")
            nanite.set_editor_property("enabled", piece in NANITE)
            nanite.set_editor_property("fallback_percent_triangles", 1.0)
            if subsystem:
                subsystem.set_nanite_settings(asset, nanite, True)
            else:
                REPORT.append("%s: no mesh editor subsystem" % name)
            unreal.EditorAssetLibrary.save_loaded_asset(asset)
        except Exception as error:
            REPORT.append("%s: build settings failed: %s" % (name, error))
    for asset in meshes:
        path = asset.get_path_name()
        box = asset.get_bounding_box()
        slots = [str(m.get_editor_property("material_slot_name")) for m in asset.static_materials]
        settings = unreal.EditorStaticMeshLibrary.get_lod_build_settings(asset, 0)
        nanite = asset.get_editor_property("nanite_settings").get_editor_property("enabled")
        REPORT.append("%s: %s  x %.0f..%.0f  y %.0f..%.0f  z %.0f..%.0f  recompute normals %s, nanite %s  slots %s" % (
            name, path, box.min.x, box.max.x, box.min.y, box.max.y, box.min.z, box.max.z,
            settings.get_editor_property("recompute_normals"), nanite, ", ".join(slots)))

with open(os.path.join(PROJECT_DIR, "Saved", "snow_import.txt"), "w") as out:
    out.write("\n".join(REPORT) + "\nDONE\n")

# Close the editor this ran in.
unreal.SystemLibrary.quit_editor()
