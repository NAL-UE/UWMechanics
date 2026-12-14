// Copyright NALWorlds Team. All Rights Reserved.

using UnrealBuildTool;

public class UWProcessor : ModuleRules
{
	public UWProcessor(ReadOnlyTargetRules Target) : base(Target)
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
			"Json",
			"NetCore"
		});
	}
}
