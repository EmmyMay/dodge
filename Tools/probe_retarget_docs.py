import unreal
B = unreal.IKRetargetBatchOperation
lines = []
for n in ("auto_generate_retarget_assets", "run_batch_retarget", "run_batch_retarget_with_results", "duplicate_and_retarget"):
    lines.append("== " + n + "\n" + (getattr(B, n).__doc__ or ""))
lines.append("== AssetImportTask\n" + ", ".join(m for m in dir(unreal.AssetImportTask) if not m.startswith("_")))
lines.append("== FbxImportUI\n" + ", ".join(m for m in dir(unreal.FbxImportUI) if not m.startswith("_")))
lines.append("== FbxAnimSequenceImportData\n" + ", ".join(m for m in dir(unreal.FbxAnimSequenceImportData) if not m.startswith("_")))
lines.append("== Interchange classes: " + ", ".join(n for n in dir(unreal) if n.startswith("InterchangeGenericAnim") or n == "InterchangeGenericAssetsPipeline"))
open(unreal.Paths.project_saved_dir() + "retarget_docs.txt", "w").write("\n\n".join(lines))
