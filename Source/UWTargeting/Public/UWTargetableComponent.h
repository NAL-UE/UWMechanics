// Copyright NALWorlds Team. All Rights Reserved.
//
// Adapted from LockOnTarget (MIT, J1blCblu / Ivan Baktenkov) — see ThirdPartyLicenses/LockOnTarget-J1blCblu-MIT.txt
// (UTargetComponent: sockets, associated component, priority, invader list, exception dispatch).

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "UWTargetingTypes.h"
#include "UWTargetableComponent.generated.h"

class UUWLockOnComponent;
class USceneComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FUWOnTargetableLocked, UUWLockOnComponent*, LockOnComponent, int32, TargetPointIndex);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FUWOnTargetableUnlocked, UUWLockOnComponent*, LockOnComponent, EUWTargetUnlockReason, Reason);

/**
 * Makes its owner lockable by a UUWLockOnComponent. Add it to enemies, NPCs, switches,
 * grapple points — anything the player should be able to Z-target.
 *
 * The owner receives the actor tag "UW.Targeting.Targetable" and the component's tag view
 * (GetTargetTags) always carries the gameplay tag of the same name, so lockers can filter
 * with a FGameplayTagQuery (teams, factions, "Boss", ...).
 */
UCLASS(ClassGroup = (UWMechanics), meta = (BlueprintSpawnableComponent), HideCategories = (Activation, Cooking, Collision))
class UWTARGETING_API UUWTargetableComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UUWTargetableComponent();

	/** Lock points. Empty = a single point at the associated component's origin. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting")
	TArray<FUWTargetPoint> TargetPoints;

	/** Scene component used for socket lookup. None = the owner's root component. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting")
	FName AssociatedComponentName = NAME_None;

	/** [0,1]; raises (or lowers) this target against others at similar distance/angle. Bosses high, critters low. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting", meta = (ClampMin = 0.0, ClampMax = 1.0))
	float Priority = 0.5f;

	/** > 0 replaces the locker's MaxDistance for this target (a dragon can be locked from farther away). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting", meta = (ClampMin = 0.0, Units = "cm"))
	float MaxLockDistanceOverride = 0.f;

	/** How many lock-on components may hold this target at once. 0 = unlimited. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting", meta = (ClampMin = 0))
	int32 MaxLockers = 0;

	/** Tags lockers filter against (team, faction, class). UW.Targeting.Targetable is always added. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting")
	FGameplayTagContainer TargetTags;

	UPROPERTY(BlueprintAssignable, Category = "UW Mechanics|Targeting")
	FUWOnTargetableLocked OnLocked;

	UPROPERTY(BlueprintAssignable, Category = "UW Mechanics|Targeting")
	FUWOnTargetableUnlocked OnUnlocked;

	/** Enables / disables locking. Disabling releases every current locker with TargetDisabled. Replicated from the server. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Targeting")
	void SetTargetable(bool bInTargetable);

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Targeting")
	bool IsTargetable() const;

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Targeting")
	int32 GetNumTargetPoints() const;

	/** World location of a point; out-of-range indices clamp to point 0. */
	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Targeting")
	FVector GetTargetPointLocation(int32 PointIndex) const;

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Targeting")
	int32 GetLockerCount() const;

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Targeting")
	TArray<UUWLockOnComponent*> GetLockers() const;

	/** False when MaxLockers is reached by others. A locker already holding this target always has room. */
	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Targeting")
	bool HasCapacityFor(const UUWLockOnComponent* LockOn) const;

	/** TargetTags + UW.Targeting.Targetable (+ State.Targeted while held) + the owner's IGameplayTagAssetInterface tags. */
	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Targeting")
	FGameplayTagContainer GetTargetTags() const;

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Targeting")
	USceneComponent* GetAssociatedComponent() const;

	/** Called by UUWLockOnComponent when it starts / stops holding this target. */
	void NotifyLocked(UUWLockOnComponent* LockOn, int32 PointIndex);
	void NotifyUnlocked(UUWLockOnComponent* LockOn, EUWTargetUnlockReason Reason);

	/** The actor FName tag mirrored onto owners. */
	static const FName TargetableActorTag;

	//~ UActorComponent
	virtual void OnRegister() override;
	virtual void OnUnregister() override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, ReplicatedUsing = OnRep_Targetable, Category = "UW Mechanics|Targeting", meta = (AllowPrivateAccess = "true"))
	bool bTargetable = true;

	UFUNCTION()
	void OnRep_Targetable();

private:
	/** Tell every locker the target is gone; iterates a copy because lockers unlock (and remove themselves) synchronously. */
	void DispatchInvalidation(EUWTargetUnlockReason Reason);

	TArray<TWeakObjectPtr<UUWLockOnComponent>> Lockers;
	mutable TWeakObjectPtr<USceneComponent> CachedAssociatedComponent;
	bool bEndingPlay = false;
};
