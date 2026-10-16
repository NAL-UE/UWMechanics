// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "UWTargetingTypes.h"
#include "UWTargetingTestListener.generated.h"

class UUWLockOnComponent;
class UUWTargetableComponent;

/**
 * Records the lock-on delegates for the automation tests. Dynamic delegates only bind UFUNCTIONs,
 * so the tests need a UObject receiver; it holds nothing but counters and the last arguments.
 */
UCLASS(Transient, NotBlueprintable, HideDropdown)
class UUWTargetingTestListener : public UObject
{
	GENERATED_BODY()

public:
	void Bind(UUWLockOnComponent* LockOn);
	void BindTargetable(UUWTargetableComponent* Targetable);

	UFUNCTION()
	void HandleLocked(AActor* Target, UUWTargetableComponent* Targetable);

	UFUNCTION()
	void HandleUnlocked(AActor* PreviousTarget, EUWTargetUnlockReason Reason);

	UFUNCTION()
	void HandleSwitched(AActor* PreviousTarget, AActor* NewTarget);

	UFUNCTION()
	void HandleTargetableLocked(UUWLockOnComponent* LockOn, int32 PointIndex);

	UFUNCTION()
	void HandleTargetableUnlocked(UUWLockOnComponent* LockOn, EUWTargetUnlockReason Reason);

	int32 LockedCount = 0;
	int32 UnlockedCount = 0;
	int32 SwitchedCount = 0;
	int32 TargetableLockedCount = 0;
	int32 TargetableUnlockedCount = 0;

	TWeakObjectPtr<AActor> LastLocked;
	TWeakObjectPtr<AActor> LastUnlocked;
	TWeakObjectPtr<AActor> LastSwitchedFrom;
	TWeakObjectPtr<AActor> LastSwitchedTo;
	EUWTargetUnlockReason LastUnlockReason = EUWTargetUnlockReason::None;
	EUWTargetUnlockReason LastTargetableUnlockReason = EUWTargetUnlockReason::None;
};
