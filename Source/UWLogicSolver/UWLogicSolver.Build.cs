// Copyright NALWorlds Team. All Rights Reserved.

using UnrealBuildTool;

public class UWLogicSolver : ModuleRules
{
	public UWLogicSolver(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"GameplayTags",
			"Json",
			"UEWorldsCore"
		});
	}
}
