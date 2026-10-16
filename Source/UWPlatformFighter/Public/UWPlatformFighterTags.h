// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "NativeGameplayTags.h"

/**
 * Gameplay tags owned by the platform-fighter module (UW.Fighter.*).
 *
 * Message channels are what other modules listen on through UGameplayMessageSubsystem, so a
 * HUD or a scoring system can react to KOs without linking against this module. Element tags
 * key the per-element hitlag multipliers in FUWFighterRules.
 */
namespace UWFighterTags
{
	// ========== Message channels (UW.Fighter.Message.*) ==========
	extern UWPLATFORMFIGHTER_API FNativeGameplayTag Message_Hit;
	extern UWPLATFORMFIGHTER_API FNativeGameplayTag Message_KO;
	extern UWPLATFORMFIGHTER_API FNativeGameplayTag Message_MatchStart;
	extern UWPLATFORMFIGHTER_API FNativeGameplayTag Message_MatchEnd;

	// ========== Hitbox elements (UW.Fighter.Element.*) ==========
	extern UWPLATFORMFIGHTER_API FNativeGameplayTag Element_Normal;
	extern UWPLATFORMFIGHTER_API FNativeGameplayTag Element_Electric;
	extern UWPLATFORMFIGHTER_API FNativeGameplayTag Element_Fire;
	extern UWPLATFORMFIGHTER_API FNativeGameplayTag Element_Ice;
	extern UWPLATFORMFIGHTER_API FNativeGameplayTag Element_Darkness;
	extern UWPLATFORMFIGHTER_API FNativeGameplayTag Element_Slash;
}
