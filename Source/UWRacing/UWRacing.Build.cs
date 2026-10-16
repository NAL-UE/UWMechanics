// Copyright NALWorlds Team. All Rights Reserved.

using UnrealBuildTool;

public class UWRacing : ModuleRules
{
	public UWRacing(ReadOnlyTargetRules Target) : base(Target)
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
			"GameplayMessageRuntime",
			"Json",
			"NetCore"
		});
	}
}
