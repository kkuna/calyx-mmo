using UnrealBuildTool;
public class Calyx : ModuleRules
{
	public Calyx(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput", "NetCore", "AnimationCore", "AnimGraphRuntime", "RHI", "RenderCore", "SlateCore", "Slate" });
		PrivateDependencyModuleNames.AddRange(new string[] { "ApplicationCore", "NavigationSystem", "Json", "SQLiteCore", "MeshDescription", "StaticMeshDescription" });
		RuntimeDependencies.Add("$(ProjectDir)/Config/Jobs.json", StagedFileType.UFS);
		// The valley's heights, roads and walls, and the server's ready-made navigation. CalyxValley.cpp and ReachNavigation.cpp read them as they are.
		RuntimeDependencies.Add("$(ProjectDir)/Content/Hunt/Valley/Valley.ground", StagedFileType.UFS);
		RuntimeDependencies.Add("$(ProjectDir)/Content/Hunt/Valley/ValleyNav.bin", StagedFileType.UFS);
		// The runtime Slate font family uses raw files. Listing them here also
		// invalidates cached receipts when a fallback face joins the family.
		foreach (string Face in new[]
		{
			"FiraSans-Regular.ttf", "FiraSans-SemiBold.ttf", "FiraSans-OFL.txt",
			"YsabeauSC-ExtraBold.ttf", "YsabeauSC-OFL.txt",
			"NotoSans-Regular.ttf", "NotoSansArmenian-Regular.ttf", "NotoSansCoptic-Regular.ttf",
			"NotoSansDevanagari-Regular.ttf", "NotoSansGeorgian-Regular.ttf", "NotoSansHebrew-Regular.ttf",
			"NotoSans-OFL.txt"
		})
		{
			RuntimeDependencies.Add("$(ProjectDir)/Content/Calyx/Type/" + Face, StagedFileType.UFS);
		}
	}
}
