using System.IO;
using UnrealBuildTool;

public class Arela : ModuleRules
{
	public Arela(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		// The core files have clashing anonymous names (kPi), so each one is its own unit.
		bUseUnity = false;
		PrivateIncludePaths.Add(ModuleDirectory);
		PrivateIncludePaths.Add(Path.Combine(ModuleDirectory, "../ArelaCore/Public"));
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "AudioMixer" });
		PrivateDependencyModuleNames.AddRange(new string[] {
			"InputCore", "EnhancedInput", "Json", "RenderCore", "Renderer", "RHI",
			"Slate", "SlateCore", "ArelaOpening" });
	}
}
