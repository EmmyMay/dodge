# Turns Nanite off on the small weapon and effect meshes in /Game/Dodge/Weapons.
# Nanite can't draw additive/translucent materials (glows, halos, edges), so they fell back to the default material.
import unreal
out = []
assets = unreal.EditorAssetLibrary.list_assets("/Game/Dodge/Weapons", recursive=True, include_folder=False)
for path in assets:
    asset = unreal.EditorAssetLibrary.load_asset(path)
    if not isinstance(asset, unreal.StaticMesh):
        continue
    settings = asset.get_editor_property("nanite_settings")
    if settings.enabled:
        asset.modify()
        settings.enabled = False
        asset.set_editor_property("nanite_settings", settings)
        ok = unreal.EditorAssetLibrary.save_asset(path, only_if_is_dirty=False)
        out.append("disabled %s saved=%s now=%s" % (path, ok, asset.get_editor_property("nanite_settings").enabled))
    else:
        out.append("already off " + path)
open("/private/tmp/claude-501/s/353066570780/scratchpad/nanitefix/report.txt", "w").write("\n".join(out))
