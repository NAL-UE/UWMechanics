// Copyright NALWorlds Team. All Rights Reserved.

using UnrealBuildTool;

public class UWPlatformer : ModuleRules
{
	public UWPlatformer(ReadOnlyTargetRules Target) : base(Target)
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
			// Lyra GameplayMessageRouter: events go out on UW.Platformer.Event.* channels so
			// animation/VFX/audio can listen without a reference to the component.
			"GameplayMessageRuntime",
			"Json"
		});
	}
}
