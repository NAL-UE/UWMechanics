// Copyright NALWorlds Team. All Rights Reserved.

#include "UWTargetingTestListener.h"
#include "UWLockOnComponent.h"
#include "UWTargetableComponent.h"

void UUWTargetingTestListener::Bind(UUWLockOnComponent* LockOn)
{
	if (LockOn)
	{
		LockOn->OnTargetLocked.AddDynamic(this, &UUWTargetingTestListener::HandleLocked);
		LockOn->OnTargetUnlocked.AddDynamic(this, &UUWTargetingTestListener::HandleUnlocked);
		LockOn->OnTargetSwitched.AddDynamic(this, &UUWTargetingTestListener::HandleSwitched);
	}
}

void UUWTargetingTestListener::BindTargetable(UUWTargetableComponent* Targetable)
{
	if (Targetable)
	{
		Targetable->OnLocked.AddDynamic(this, &UUWTargetingTestListener::HandleTargetableLocked);
		Targetable->OnUnlocked.AddDynamic(this, &UUWTargetingTestListener::HandleTargetableUnlocked);
	}
}

void UUWTargetingTestListener::HandleLocked(AActor* Target, UUWTargetableComponent* Targetable)
{
	++LockedCount;
	LastLocked = Target;
}

void UUWTargetingTestListener::HandleUnlocked(AActor* PreviousTarget, EUWTargetUnlockReason Reason)
{
	++UnlockedCount;
	LastUnlocked = PreviousTarget;
	LastUnlockReason = Reason;
}

void UUWTargetingTestListener::HandleSwitched(AActor* PreviousTarget, AActor* NewTarget)
{
	++SwitchedCount;
	LastSwitchedFrom = PreviousTarget;
	LastSwitchedTo = NewTarget;
}

void UUWTargetingTestListener::HandleTargetableLocked(UUWLockOnComponent* LockOn, int32 PointIndex)
{
	++TargetableLockedCount;
}

void UUWTargetingTestListener::HandleTargetableUnlocked(UUWLockOnComponent* LockOn, EUWTargetUnlockReason Reason)
{
	++TargetableUnlockedCount;
	LastTargetableUnlockReason = Reason;
}
