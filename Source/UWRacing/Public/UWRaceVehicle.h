// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "UObject/Interface.h"
#include "UWRaceVehicle.generated.h"

class AActor;

/**
 * The racing layer's whole view of a vehicle. The race subsystem, the AI and the items only
 * ever talk to this, so any drivetrain - a Pacejka car, a hover bike, a running character -
 * can race once something implements it.
 *
 * ── Why plain C++ virtuals and not BlueprintNativeEvents ──
 *
 * Execute_* calls are dispatched through ProcessEvent, which silently drops them in a world
 * whose actors are not initialised (see UEWorldsCore/docs/TESTING.md §2.1) and costs a
 * reflection call per racer per frame. The interface is therefore C++-only; Blueprint vehicles
 * implement it by adding UUWBlueprintRaceVehicleComponent (or a subclass) and overriding its
 * events. Implementing it on the actor or on any of its components both work - see Resolve().
 *
 * ── Adapter for UWGameplay's advanced vehicles ──
 *
 * UWRacing may not depend on UWGameplay. To race an AUWAdvancedVehicle, add a small component
 * in the game module that implements IUWRaceVehicle and forwards: SetDriverInput -> the
 * vehicle's throttle/steer/brake setters, GetSpeed -> its forward speed, and scales its engine
 * torque/top speed by the product of the active multipliers. docs/UWRACING.md has the sketch.
 */
UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class UUWRaceVehicle : public UInterface
{
	GENERATED_BODY()
};

class UWRACING_API IUWRaceVehicle
{
	GENERATED_BODY()

public:
	/** Throttle 0..1, Steer -1..1 (positive = right), Brake 0..1. Written every frame by an AI
	 *  driver; a human-driven vehicle may ignore it and read its own input. */
	virtual void SetDriverInput(float Throttle, float Steer, float Brake) = 0;

	/** Signed forward speed, cm/s. */
	virtual float GetSpeed() const = 0;

	/**
	 * Scales top speed by Multiplier for Duration seconds. One modifier is kept per Source:
	 * applying an existing Source replaces it (so a per-frame catch-up refresh never stacks),
	 * different sources multiply. Duration <= 0 removes the Source.
	 */
	virtual void ApplySpeedMultiplier(float Multiplier, float Duration, FGameplayTag Source) = 0;

	/** Loses control for Duration seconds (item hit). */
	virtual void ApplySpinOut(float Duration) = 0;

	virtual bool IsSpinningOut() const { return false; }

	/** Grid hold during the countdown. Default: nothing to lock. */
	virtual void SetInputLocked(bool bLocked) {}
};

namespace UWRaceVehicle
{
	/** The actor itself if it implements IUWRaceVehicle, else its first component that does. */
	UWRACING_API IUWRaceVehicle* Resolve(AActor* Actor);
}

/** A per-source multiplier stack shared by the ready-made vehicle components. */
USTRUCT(BlueprintType)
struct UWRACING_API FUWSpeedModifier
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	FGameplayTag Source;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	float Multiplier = 1.0f;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	float Remaining = 0.0f;
};

USTRUCT(BlueprintType)
struct UWRACING_API FUWSpeedModifierStack
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	TArray<FUWSpeedModifier> Modifiers;

	/** Clamp on the combined product so a pile of boosts or slows stays drivable. */
	static constexpr float MinTotal = 0.1f;
	static constexpr float MaxTotal = 4.0f;

	void Apply(float Multiplier, float Duration, FGameplayTag Source);
	void Tick(float DeltaSeconds);
	float GetMultiplier() const;
	float GetMultiplierFor(FGameplayTag Source) const;
};
