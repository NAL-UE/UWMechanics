// Copyright NALWorlds Team. All Rights Reserved.

using UnrealBuildTool;

public class UWPlatformFighter : ModuleRules
{
	public UWPlatformFighter(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"GameplayTags",
			"UEWorldsCore"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"NetCore",
			"GameplayMessageRuntime"
		});
	}
}
