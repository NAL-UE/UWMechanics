// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "UWRaceVehicle.h"
#include "UWBlueprintRaceVehicleComponent.generated.h"

/**
 * The Blueprint way to implement IUWRaceVehicle: subclass this component in Blueprint, add it
 * to the vehicle, and override the events. The component owns the multiplier stack and the
 * spin-out timer, so a Blueprint vehicle only has to read GetSpeedMultiplier() / IsSpinningOut()
 * when it drives, and answer GetForwardSpeed.
 */
UCLASS(Abstract, Blueprintable, ClassGroup = (UWMechanics), meta = (BlueprintSpawnableComponent))
class UWRACING_API UUWBlueprintRaceVehicleComponent : public UActorComponent, public IUWRaceVehicle
{
	GENERATED_BODY()

public:
	UUWBlueprintRaceVehicleComponent();

	// IUWRaceVehicle
	virtual void SetDriverInput(float Throttle, float Steer, float Brake) override;
	virtual float GetSpeed() const override;
	virtual void ApplySpeedMultiplier(float Multiplier, float Duration, FGameplayTag Source) override;
	virtual void ApplySpinOut(float Duration) override;
	virtual bool IsSpinningOut() const override { return SpinOutRemaining > 0.0f; }
	virtual void SetInputLocked(bool bLocked) override;

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	float GetSpeedMultiplier() const { return Modifiers.GetMultiplier(); }

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing", meta = (DisplayName = "Is Spinning Out"))
	bool K2_IsSpinningOut() const { return IsSpinningOut(); }

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	bool IsInputLocked() const { return bInputLocked; }

protected:
	/** AI (or any driver) wrote input. Feed it to your drivetrain. */
	UFUNCTION(BlueprintImplementableEvent, Category = "UW Mechanics|Racing")
	void OnDriverInput(float Throttle, float Steer, float Brake);

	/** Return the signed forward speed in cm/s. */
	UFUNCTION(BlueprintImplementableEvent, Category = "UW Mechanics|Racing")
	float GetForwardSpeed() const;

	/** The combined multiplier changed (a boost started or ended). */
	UFUNCTION(BlueprintImplementableEvent, Category = "UW Mechanics|Racing")
	void OnSpeedMultiplierChanged(float NewMultiplier);

	UFUNCTION(BlueprintImplementableEvent, Category = "UW Mechanics|Racing")
	void OnSpinOut(float Duration);

	UFUNCTION(BlueprintImplementableEvent, Category = "UW Mechanics|Racing")
	void OnInputLockChanged(bool bLocked);

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	FUWSpeedModifierStack Modifiers;
	float SpinOutRemaining = 0.0f;
	float LastBroadcastMultiplier = 1.0f;
	bool bInputLocked = false;
};
