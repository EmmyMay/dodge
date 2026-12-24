using UnrealBuildTool;

public class Dodge : ModuleRules
{
	public Dodge(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "ProceduralMeshComponent", "ApplicationCore", "Slate", "SlateCore", "IKRig", "RenderCore", "AnimGraphRuntime" });
	}
}
