using UnrealBuildTool;
public class Calyx : ModuleRules
{
	public Calyx(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput", "NetCore", "AnimationCore", "AnimGraphRuntime", "RHI", "RenderCore", "SlateCore", "Slate" });
		PrivateDependencyModuleNames.AddRange(new string[] { "ApplicationCore", "NavigationSystem", "Json", "SQLiteCore", "MeshDescription", "StaticMeshDescription" });
		RuntimeDependencies.Add("$(ProjectDir)/Config/Jobs.json", StagedFileType.UFS);
	}
}
