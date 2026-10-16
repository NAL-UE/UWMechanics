// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "NativeGameplayTags.h"

/**
 * UWRacingTags - gameplay tags of the racing layer.
 *
 *   UW.Racing.Message.*  GameplayMessageSubsystem channels the race subsystem broadcasts on.
 *   UW.Racing.Item.*     the built-in item kinds. Any other tag is a legal "custom item": the
 *                        subsystem only broadcasts UW.Racing.Message.ItemUsed for it, so a
 *                        project implements the effect by listening on that channel.
 *   UW.Racing.Effect.*   source tags passed to IUWRaceVehicle::ApplySpeedMultiplier. A vehicle
 *                        keeps one modifier per source, so re-applying the same source refreshes
 *                        instead of stacking (catch-up is re-applied every tick that way).
 */
namespace UWRacingTags
{
	// ---- Message channels ----
	extern UWRACING_API FNativeGameplayTag Message_StateChanged;
	extern UWRACING_API FNativeGameplayTag Message_LapCompleted;
	extern UWRACING_API FNativeGameplayTag Message_PositionChanged;
	extern UWRACING_API FNativeGameplayTag Message_Finished;
	extern UWRACING_API FNativeGameplayTag Message_WrongWay;
	extern UWRACING_API FNativeGameplayTag Message_ItemPickedUp;
	extern UWRACING_API FNativeGameplayTag Message_ItemUsed;
	extern UWRACING_API FNativeGameplayTag Message_Hit;

	// ---- Built-in items ----
	extern UWRACING_API FNativeGameplayTag Item_Boost;
	extern UWRACING_API FNativeGameplayTag Item_TripleBoost;
	extern UWRACING_API FNativeGameplayTag Item_Banana;
	extern UWRACING_API FNativeGameplayTag Item_Shield;
	extern UWRACING_API FNativeGameplayTag Item_Seeker;
	extern UWRACING_API FNativeGameplayTag Item_Storm;

	// ---- Speed-modifier sources ----
	extern UWRACING_API FNativeGameplayTag Effect_Boost;
	extern UWRACING_API FNativeGameplayTag Effect_CatchUp;
	extern UWRACING_API FNativeGameplayTag Effect_Storm;
	extern UWRACING_API FNativeGameplayTag Effect_AIProfile;
}
