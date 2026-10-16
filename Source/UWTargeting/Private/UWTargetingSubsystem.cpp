// Copyright NALWorlds Team. All Rights Reserved.
//
// Adapted from LockOnTarget (MIT, J1blCblu / Ivan Baktenkov) — see ThirdPartyLicenses/LockOnTarget-J1blCblu-MIT.txt

#include "UWTargetingSubsystem.h"
#include "UWTargetableComponent.h"

#include "Engine/Engine.h"
#include "Engine/World.h"

UUWTargetingSubsystem* UUWTargetingSubsystem::Get(const UObject* WorldContextObject)
{
	const UWorld* World = WorldContextObject && GEngine
		? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull)
		: nullptr;
	return World ? World->GetSubsystem<UUWTargetingSubsystem>() : nullptr;
}

bool UUWTargetingSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE || WorldType == EWorldType::GamePreview;
}

void UUWTargetingSubsystem::Deinitialize()
{
	Targetables.Reset();
	Super::Deinitialize();
}

bool UUWTargetingSubsystem::RegisterTargetable(UUWTargetableComponent* Targetable)
{
	if (!Targetable || IsRegistered(Targetable))
	{
		return false;
	}
	// Reuse a slot freed by a destroyed component rather than growing for ever in long sessions.
	const int32 FreeSlot = Targetables.IndexOfByPredicate([](const TWeakObjectPtr<UUWTargetableComponent>& Entry) { return !Entry.IsValid(); });
	if (FreeSlot != INDEX_NONE)
	{
		Targetables[FreeSlot] = Targetable;
	}
	else
	{
		Targetables.Add(Targetable);
	}
	return true;
}

bool UUWTargetingSubsystem::UnregisterTargetable(UUWTargetableComponent* Targetable)
{
	return Targetables.RemoveAll([Targetable](const TWeakObjectPtr<UUWTargetableComponent>& Entry)
	{
		return !Entry.IsValid() || Entry.Get() == Targetable;
	}) > 0;
}

bool UUWTargetingSubsystem::IsRegistered(const UUWTargetableComponent* Targetable) const
{
	return Targetable && Targetables.ContainsByPredicate([Targetable](const TWeakObjectPtr<UUWTargetableComponent>& Entry)
	{
		return Entry.Get() == Targetable;
	});
}

TArray<UUWTargetableComponent*> UUWTargetingSubsystem::GetTargetables() const
{
	TArray<UUWTargetableComponent*> Result;
	Result.Reserve(Targetables.Num());
	for (const TWeakObjectPtr<UUWTargetableComponent>& Entry : Targetables)
	{
		if (UUWTargetableComponent* Targetable = Entry.Get())
		{
			Result.Add(Targetable);
		}
	}
	return Result;
}

int32 UUWTargetingSubsystem::GetNumRegistered() const
{
	return GetTargetables().Num();
}
