// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "NativeGameplayTags.h"

/**
 * UWPlatformerTags - gameplay tags for platformer movement state and events.
 *
 * State.*  exactly one is present while the component is active; mirrors EUWPlatformerState.
 * Move.*   the airborne motion currently in progress (a long jump stays a long jump until
 *          landing), so an animation graph can pick a fall pose without tracking history.
 * Event.*  one-shot GameplayMessageSubsystem channels and the EventTag of
 *          FUWPlatformerEventMessage. Listen on UW.Platformer.Event to receive all of them.
 */
namespace UWPlatformerTags
{
	// ========== State (UW.Platformer.State.*) ==========
	extern UWPLATFORMER_API FNativeGameplayTag State_Grounded;
	extern UWPLATFORMER_API FNativeGameplayTag State_Airborne;
	extern UWPLATFORMER_API FNativeGameplayTag State_WallSlide;
	extern UWPLATFORMER_API FNativeGameplayTag State_LedgeHang;
	extern UWPLATFORMER_API FNativeGameplayTag State_LedgeClimb;
	extern UWPLATFORMER_API FNativeGameplayTag State_GroundPound;

	// ========== Airborne motion (UW.Platformer.Move.*) ==========
	extern UWPLATFORMER_API FNativeGameplayTag Move_Jump;
	extern UWPLATFORMER_API FNativeGameplayTag Move_ChainJump;
	extern UWPLATFORMER_API FNativeGameplayTag Move_AirJump;
	extern UWPLATFORMER_API FNativeGameplayTag Move_WallKick;
	extern UWPLATFORMER_API FNativeGameplayTag Move_LongJump;

	// ========== Events (UW.Platformer.Event.*) ==========
	extern UWPLATFORMER_API FNativeGameplayTag Event;
	extern UWPLATFORMER_API FNativeGameplayTag Event_Jump;
	extern UWPLATFORMER_API FNativeGameplayTag Event_AirJump;
	extern UWPLATFORMER_API FNativeGameplayTag Event_LongJump;
	extern UWPLATFORMER_API FNativeGameplayTag Event_WallKick;
	extern UWPLATFORMER_API FNativeGameplayTag Event_WallSlideStart;
	extern UWPLATFORMER_API FNativeGameplayTag Event_LedgeGrab;
	extern UWPLATFORMER_API FNativeGameplayTag Event_LedgeClimb;
	extern UWPLATFORMER_API FNativeGameplayTag Event_LedgeDrop;
	extern UWPLATFORMER_API FNativeGameplayTag Event_GroundPoundStart;
	extern UWPLATFORMER_API FNativeGameplayTag Event_GroundPoundLand;
	extern UWPLATFORMER_API FNativeGameplayTag Event_CornerCorrect;
	extern UWPLATFORMER_API FNativeGameplayTag Event_Land;
}
