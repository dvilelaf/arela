using UnrealBuildTool;

// What is seen while the game loads. It is apart because the engine needs it before the game itself.
public class ArelaOpening : ModuleRules
{
	public ArelaOpening(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PrivateDependencyModuleNames.AddRange(new string[] {
			"Core", "CoreUObject", "ImageWrapper", "MoviePlayer", "Slate", "SlateCore" });
		PublicIncludePaths.Add(ModuleDirectory);
	}
}
