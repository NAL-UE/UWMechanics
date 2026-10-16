// Copyright NALWorlds Team. All Rights Reserved.

#include "UWTargetingTags.h"

namespace UWTargetingTags
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Targetable, "UW.Targeting.Targetable",
		"Owner can be locked onto by a UUWLockOnComponent.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Message_LockChanged, "UW.Targeting.Message.LockChanged",
		"GameplayMessageSubsystem channel carrying FUWLockChangedMessage.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Locked, "UW.Targeting.State.Locked",
		"The lock-on owner currently holds a target.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Targeted, "UW.Targeting.State.Targeted",
		"The targetable is currently held by at least one locker.");
}
