using UnrealBuildTool;

public class Dodge : ModuleRules
{
	public Dodge(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// Compile each .cpp on its own. Many files keep small helpers in anonymous
		// namespaces with the same names (Margin, Ink, ...), which clash when unity
		// builds glue files together. Now that the project is in git, adaptive unity
		// would put files back together after every commit and break the build.
		bUseUnity = false;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "ProceduralMeshComponent", "ApplicationCore", "Slate", "SlateCore", "IKRig", "RenderCore", "AnimGraphRuntime" });
	}
}
