using UnrealBuildTool;

// Windows only: says why the game cannot start on a card without Direct3D 12 and Shader Model 6.6. It is apart
// because it has to come before the engine looks for the card.
public class ArelaCard : ModuleRules
{
	public ArelaCard(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PrivateDependencyModuleNames.AddRange(new string[] { "Core", "RHI" });
	}
}
