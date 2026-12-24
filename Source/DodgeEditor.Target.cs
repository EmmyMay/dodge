using UnrealBuildTool;
using System.Collections.Generic;

public class DodgeEditorTarget : TargetRules
{
	public DodgeEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("Dodge");
	}
}
