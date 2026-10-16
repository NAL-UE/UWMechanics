// Copyright NALWorlds Team. All Rights Reserved.

using UnrealBuildTool;

public class UWSchedules : ModuleRules
{
	public UWSchedules(ReadOnlyTargetRules Target) : base(Target)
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
			"AIModule",
			"NetCore",
			"Json",
			"GameplayMessageRuntime"
		});
	}
}
