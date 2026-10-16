// Copyright NALWorlds Team. All Rights Reserved.
//
// Adapted from LockOnTarget (MIT, J1blCblu / Ivan Baktenkov) — see ThirdPartyLicenses/LockOnTarget-J1blCblu-MIT.txt

#include "UWTargetableComponent.h"
#include "UWLockOnComponent.h"
#include "UWTargetingSubsystem.h"
#include "UWTargetingTags.h"

#include "Components/SceneComponent.h"
#include "GameFramework/Actor.h"
#include "GameplayTagAssetInterface.h"
#include "Net/UnrealNetwork.h"

const FName UUWTargetableComponent::TargetableActorTag(TEXT("UW.Targeting.Targetable"));

UUWTargetableComponent::UUWTargetableComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	SetIsReplicatedByDefault(true);
}

void UUWTargetableComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UUWTargetableComponent, bTargetable);
}

void UUWTargetableComponent::OnRegister()
{
	Super::OnRegister();
	if (AActor* Owner = GetOwner())
	{
		Owner->Tags.AddUnique(TargetableActorTag);
	}
}

void UUWTargetableComponent::OnUnregister()
{
	if (AActor* Owner = GetOwner())
	{
		// Another targetable on the same actor keeps the tag.
		TInlineComponentArray<UUWTargetableComponent*> Others(Owner);
		const bool bOtherRemains = Others.ContainsByPredicate([this](const UUWTargetableComponent* Other)
		{
			return Other != this && Other->IsRegistered();
		});
		if (!bOtherRemains)
		{
			Owner->Tags.Remove(TargetableActorTag);
		}
	}
	Super::OnUnregister();
}

void UUWTargetableComponent::BeginPlay()
{
	Super::BeginPlay();
	bEndingPlay = false;
	if (UUWTargetingSubsystem* Subsystem = UUWTargetingSubsystem::Get(this))
	{
		Subsystem->RegisterTargetable(this);
	}
}

void UUWTargetableComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	bEndingPlay = true;
	DispatchInvalidation(EUWTargetUnlockReason::TargetDestroyed);
	if (UUWTargetingSubsystem* Subsystem = UUWTargetingSubsystem::Get(this))
	{
		Subsystem->UnregisterTargetable(this);
	}
	Super::EndPlay(EndPlayReason);
}

void UUWTargetableComponent::SetTargetable(bool bInTargetable)
{
	if (bTargetable == bInTargetable)
	{
		return;
	}
	bTargetable = bInTargetable;
	if (!bTargetable)
	{
		DispatchInvalidation(EUWTargetUnlockReason::TargetDisabled);
	}
}

void UUWTargetableComponent::OnRep_Targetable()
{
	if (!bTargetable)
	{
		DispatchInvalidation(EUWTargetUnlockReason::TargetDisabled);
	}
}

bool UUWTargetableComponent::IsTargetable() const
{
	return bTargetable && !bEndingPlay && IsValid(GetOwner()) && !GetOwner()->IsActorBeingDestroyed();
}

int32 UUWTargetableComponent::GetNumTargetPoints() const
{
	return FMath::Max(1, TargetPoints.Num());
}

USceneComponent* UUWTargetableComponent::GetAssociatedComponent() const
{
	const AActor* Owner = GetOwner();
	if (!Owner)
	{
		return nullptr;
	}
	USceneComponent* Cached = CachedAssociatedComponent.Get();
	const bool bCacheMatches = Cached && Cached->GetOwner() == Owner
		&& (AssociatedComponentName.IsNone() ? Cached == Owner->GetRootComponent() : Cached->GetFName() == AssociatedComponentName);
	if (bCacheMatches)
	{
		return Cached;
	}

	USceneComponent* Found = nullptr;
	if (!AssociatedComponentName.IsNone())
	{
		TInlineComponentArray<USceneComponent*> SceneComponents(Owner);
		for (USceneComponent* Component : SceneComponents)
		{
			if (Component && Component->GetFName() == AssociatedComponentName)
			{
				Found = Component;
				break;
			}
		}
	}
	if (!Found)
	{
		Found = Owner->GetRootComponent();
	}
	CachedAssociatedComponent = Found;
	return Found;
}

FVector UUWTargetableComponent::GetTargetPointLocation(int32 PointIndex) const
{
	const AActor* Owner = GetOwner();
	if (!Owner)
	{
		return FVector::ZeroVector;
	}

	const USceneComponent* Associated = GetAssociatedComponent();
	if (TargetPoints.Num() == 0)
	{
		return Associated ? Associated->GetComponentLocation() : Owner->GetActorLocation();
	}

	const FUWTargetPoint& Point = TargetPoints[TargetPoints.IsValidIndex(PointIndex) ? PointIndex : 0];
	FVector Location = Associated ? Associated->GetSocketLocation(Point.Socket) : Owner->GetActorLocation();
	if (!Point.Offset.IsNearlyZero())
	{
		Location += Owner->GetActorTransform().TransformVectorNoScale(Point.Offset);
	}
	return Location;
}

int32 UUWTargetableComponent::GetLockerCount() const
{
	int32 Count = 0;
	for (const TWeakObjectPtr<UUWLockOnComponent>& Locker : Lockers)
	{
		Count += Locker.IsValid() ? 1 : 0;
	}
	return Count;
}

TArray<UUWLockOnComponent*> UUWTargetableComponent::GetLockers() const
{
	TArray<UUWLockOnComponent*> Result;
	for (const TWeakObjectPtr<UUWLockOnComponent>& Locker : Lockers)
	{
		if (UUWLockOnComponent* Valid = Locker.Get())
		{
			Result.Add(Valid);
		}
	}
	return Result;
}

bool UUWTargetableComponent::HasCapacityFor(const UUWLockOnComponent* LockOn) const
{
	if (MaxLockers <= 0)
	{
		return true;
	}
	int32 Others = 0;
	for (const TWeakObjectPtr<UUWLockOnComponent>& Locker : Lockers)
	{
		const UUWLockOnComponent* Valid = Locker.Get();
		if (!Valid)
		{
			continue;
		}
		if (Valid == LockOn)
		{
			return true;
		}
		++Others;
	}
	return Others < MaxLockers;
}

FGameplayTagContainer UUWTargetableComponent::GetTargetTags() const
{
	FGameplayTagContainer Tags = TargetTags;
	Tags.AddTag(UWTargetingTags::Targetable);
	if (GetLockerCount() > 0)
	{
		Tags.AddTag(UWTargetingTags::State_Targeted);
	}
	if (const IGameplayTagAssetInterface* TagOwner = Cast<IGameplayTagAssetInterface>(GetOwner()))
	{
		FGameplayTagContainer OwnerTags;
		TagOwner->GetOwnedGameplayTags(OwnerTags);
		Tags.AppendTags(OwnerTags);
	}
	return Tags;
}

void UUWTargetableComponent::NotifyLocked(UUWLockOnComponent* LockOn, int32 PointIndex)
{
	if (!LockOn)
	{
		return;
	}
	Lockers.RemoveAll([](const TWeakObjectPtr<UUWLockOnComponent>& Entry) { return !Entry.IsValid(); });
	Lockers.AddUnique(LockOn);
	OnLocked.Broadcast(LockOn, PointIndex);
}

void UUWTargetableComponent::NotifyUnlocked(UUWLockOnComponent* LockOn, EUWTargetUnlockReason Reason)
{
	const int32 Removed = Lockers.RemoveAll([LockOn](const TWeakObjectPtr<UUWLockOnComponent>& Entry)
	{
		return !Entry.IsValid() || Entry.Get() == LockOn;
	});
	if (Removed > 0 && LockOn)
	{
		OnUnlocked.Broadcast(LockOn, Reason);
	}
}

void UUWTargetableComponent::DispatchInvalidation(EUWTargetUnlockReason Reason)
{
	const TArray<UUWLockOnComponent*> Snapshot = GetLockers();
	for (UUWLockOnComponent* Locker : Snapshot)
	{
		Locker->HandleTargetInvalidated(this, Reason);
	}
}
