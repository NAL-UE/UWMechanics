// Copyright NALWorlds Team. All Rights Reserved.

#include "UWBlueprintRaceVehicleComponent.h"

UUWBlueprintRaceVehicleComponent::UUWBlueprintRaceVehicleComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void UUWBlueprintRaceVehicleComponent::SetDriverInput(float Throttle, float Steer, float Brake)
{
	if (bInputLocked || SpinOutRemaining > 0.0f)
	{
		OnDriverInput(0.0f, 0.0f, 1.0f);
		return;
	}
	OnDriverInput(FMath::Clamp(Throttle, 0.0f, 1.0f), FMath::Clamp(Steer, -1.0f, 1.0f), FMath::Clamp(Brake, 0.0f, 1.0f));
}

float UUWBlueprintRaceVehicleComponent::GetSpeed() const
{
	return GetForwardSpeed();
}

void UUWBlueprintRaceVehicleComponent::ApplySpeedMultiplier(float Multiplier, float Duration, FGameplayTag Source)
{
	Modifiers.Apply(Multiplier, Duration, Source);
	const float Now = Modifiers.GetMultiplier();
	if (!FMath::IsNearlyEqual(Now, LastBroadcastMultiplier, 1.e-3f))
	{
		LastBroadcastMultiplier = Now;
		OnSpeedMultiplierChanged(Now);
	}
}

void UUWBlueprintRaceVehicleComponent::ApplySpinOut(float Duration)
{
	SpinOutRemaining = FMath::Max(SpinOutRemaining, Duration);
	OnSpinOut(Duration);
}

void UUWBlueprintRaceVehicleComponent::SetInputLocked(bool bLocked)
{
	if (bInputLocked != bLocked)
	{
		bInputLocked = bLocked;
		OnInputLockChanged(bLocked);
	}
}

void UUWBlueprintRaceVehicleComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	SpinOutRemaining = FMath::Max(SpinOutRemaining - DeltaTime, 0.0f);
	Modifiers.Tick(DeltaTime);
	const float Now = Modifiers.GetMultiplier();
	if (!FMath::IsNearlyEqual(Now, LastBroadcastMultiplier, 1.e-3f))
	{
		LastBroadcastMultiplier = Now;
		OnSpeedMultiplierChanged(Now);
	}
}
