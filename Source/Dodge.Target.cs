using UnrealBuildTool;
using System.Collections.Generic;

public class DodgeTarget : TargetRules
{
	public DodgeTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("Dodge");
	}
}
