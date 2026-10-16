// Copyright NALWorlds Team. All Rights Reserved.

#include "UWRaceVehicle.h"

#include "Components/ActorComponent.h"
#include "GameFramework/Actor.h"

namespace UWRaceVehicle
{
	IUWRaceVehicle* Resolve(AActor* Actor)
	{
		if (!Actor)
		{
			return nullptr;
		}
		if (IUWRaceVehicle* Self = Cast<IUWRaceVehicle>(Actor))
		{
			return Self;
		}
		for (UActorComponent* Component : Actor->GetComponents())
		{
			if (IUWRaceVehicle* Vehicle = Cast<IUWRaceVehicle>(Component))
			{
				return Vehicle;
			}
		}
		return nullptr;
	}
}

void FUWSpeedModifierStack::Apply(float Multiplier, float Duration, FGameplayTag Source)
{
	const int32 Existing = Modifiers.IndexOfByPredicate([&](const FUWSpeedModifier& M) { return M.Source == Source; });
	if (Duration <= 0.0f)
	{
		if (Existing != INDEX_NONE)
		{
			Modifiers.RemoveAt(Existing);
		}
		return;
	}
	FUWSpeedModifier& Mod = Existing != INDEX_NONE ? Modifiers[Existing] : Modifiers.AddDefaulted_GetRef();
	Mod.Source = Source;
	Mod.Multiplier = FMath::Max(Multiplier, 0.0f);
	Mod.Remaining = Duration;
}

void FUWSpeedModifierStack::Tick(float DeltaSeconds)
{
	for (int32 i = Modifiers.Num() - 1; i >= 0; --i)
	{
		Modifiers[i].Remaining -= DeltaSeconds;
		if (Modifiers[i].Remaining <= 0.0f)
		{
			Modifiers.RemoveAt(i);
		}
	}
}

float FUWSpeedModifierStack::GetMultiplier() const
{
	float Total = 1.0f;
	for (const FUWSpeedModifier& M : Modifiers)
	{
		Total *= M.Multiplier;
	}
	return FMath::Clamp(Total, MinTotal, MaxTotal);
}

float FUWSpeedModifierStack::GetMultiplierFor(FGameplayTag Source) const
{
	const FUWSpeedModifier* Found = Modifiers.FindByPredicate([&](const FUWSpeedModifier& M) { return M.Source == Source; });
	return Found ? Found->Multiplier : 1.0f;
}
