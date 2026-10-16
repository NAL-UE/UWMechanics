// Copyright NALWorlds Team. All Rights Reserved.

using UnrealBuildTool;

public class UWTargeting : ModuleRules
{
	public UWTargeting(ReadOnlyTargetRules Target) : base(Target)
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
			// Lyra message router: lock changes are broadcast on UW.Targeting.Message.LockChanged.
			"GameplayMessageRuntime",
			"NetCore",
			"Json"
		});
	}
}
