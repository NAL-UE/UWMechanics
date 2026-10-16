// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "NativeGameplayTags.h"

/**
 * Gameplay tags owned by the UWTargeting module (lock-on / Z-targeting).
 * Definitions live in Private/UWTargetingTags.cpp.
 */
namespace UWTargetingTags
{
	/** Carried by every UUWTargetableComponent's tag set, and mirrored as an actor FName tag on
	 *  its owner so tag-unaware lookups (uw.get_actors, TActorIterator + ActorHasTag) find it. */
	extern UWTARGETING_API FNativeGameplayTag Targetable;

	/** GameplayMessageSubsystem channel for FUWLockChangedMessage (lock, unlock, switch). */
	extern UWTARGETING_API FNativeGameplayTag Message_LockChanged;

	/** Added to a lock-on component's owner tag view while it holds a target; readable through
	 *  UUWLockOnComponent::GetLockStateTags for animation / ability gating. */
	extern UWTARGETING_API FNativeGameplayTag State_Locked;

	/** Added to a targetable's tag view while at least one locker holds it. */
	extern UWTARGETING_API FNativeGameplayTag State_Targeted;
}
