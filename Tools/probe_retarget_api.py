import unreal
out = []
for name in sorted(dir(unreal)):
    if any(k in name for k in ("Retarget", "IKRig", "IkRig")):
        obj = getattr(unreal, name)
        methods = [m for m in dir(obj) if not m.startswith("_")]
        out.append(f"{name}: {', '.join(m for m in methods if m not in ('cast','get_class','get_default_object','get_editor_property','get_fname','get_full_name','get_name','get_outer','get_outermost','get_path_name','get_typed_outer','get_world','is_package_external','modify','rename','set_editor_properties','set_editor_property','static_class','call_method','get_package'))}")
open(unreal.Paths.project_saved_dir() + "retarget_api.txt", "w").write("\n".join(out))
unreal.log("PROBE DONE: " + str(len(out)))
