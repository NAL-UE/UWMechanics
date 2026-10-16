// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "UWRaceTypes.h"
#include "UWRaceVehicle.h"
#include "UWPawnRaceVehicleComponent.generated.h"

class APawn;

UENUM(BlueprintType)
enum class EUWPawnDriveMode : uint8
{
	/** MovementComponent when the pawn has one, else Kinematic. */
	Auto,
	/** Feed AddMovementInput and scale the movement component's max speed (characters,
	 *  floating pawns). Steering turns the pawn (or its control rotation). */
	MovementComponent,
	/** Integrate a simple car model and move the actor directly: no movement component, no
	 *  physics, deterministic. For prototypes, dedicated servers without vehicles, and tests. */
	Kinematic
};

/**
 * Ready-made IUWRaceVehicle for any APawn, so a race can be built from characters or bare
 * pawns before (or instead of) real vehicles. Drop it on the pawn; the race subsystem adds one
 * automatically to a participant that has no IUWRaceVehicle of its own.
 *
 * Driver input is applied only while it is fresh (written within InputTimeout), so a
 * human-controlled character keeps its own controls while still receiving speed multipliers
 * and spin-outs; an AI writes input every frame and therefore drives.
 */
UCLASS(ClassGroup = (UWMechanics), meta = (BlueprintSpawnableComponent), Blueprintable)
class UWRACING_API UUWPawnRaceVehicleComponent : public UActorComponent, public IUWRaceVehicle
{
	GENERATED_BODY()

public:
	UUWPawnRaceVehicleComponent();

	// IUWRaceVehicle
	virtual void SetDriverInput(float Throttle, float Steer, float Brake) override;
	virtual float GetSpeed() const override;
	virtual void ApplySpeedMultiplier(float Multiplier, float Duration, FGameplayTag Source) override;
	virtual void ApplySpinOut(float Duration) override;
	virtual bool IsSpinningOut() const override { return SpinOutRemaining > 0.0f; }
	virtual void SetInputLocked(bool bLocked) override;

	/** One simulation step; TickComponent forwards here. Public so a harness without a ticking
	 *  world can drive it. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Racing")
	void StepVehicle(float DeltaSeconds);

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	float GetSpeedMultiplier() const;

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	EUWPawnDriveMode GetResolvedDriveMode() const;

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	FUWDriverCommand GetLastCommand() const { return Command; }

	/** Instantly set the kinematic speed (grid start, respawn). */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Racing")
	void SetKinematicSpeed(float NewSpeed) { KinematicSpeed = NewSpeed; }

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	EUWPawnDriveMode DriveMode = EUWPawnDriveMode::Auto;

	/** Kinematic top speed, cm/s. In MovementComponent mode the component's own max speed is
	 *  the base instead. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing|Kinematic")
	float MaxSpeed = 2400.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing|Kinematic")
	float Acceleration = 1400.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing|Kinematic")
	float BrakeDeceleration = 3000.0f;

	/** Deceleration with no throttle. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing|Kinematic")
	float CoastDeceleration = 500.0f;

	/** Reverse speed cap as a fraction of MaxSpeed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing|Kinematic")
	float ReverseFraction = 0.3f;

	/** Yaw rate at full lock, degrees/s. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float TurnRate = 140.0f;

	/** Below this speed steering authority fades out (cars do not turn on the spot). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float FullSteerSpeed = 400.0f;

	/** Sweep the kinematic move against the world. Off by default: a pawn resting on a floor
	 *  would otherwise start every race in a blocking contact. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing|Kinematic")
	bool bSweepKinematic = false;

	/** Visual yaw rate while spun out, degrees/s. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float SpinOutYawRate = 720.0f;

	/** Speed kept (fraction of top speed) while spun out. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float SpinOutSpeedFraction = 0.25f;

	/** Seconds after the last SetDriverInput during which it is still applied. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float InputTimeout = 0.25f;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
	void StepKinematic(APawn* Pawn, float DeltaSeconds, bool bInputActive);
	void StepMovementComponent(APawn* Pawn, float DeltaSeconds, bool bInputActive);
	void ApplyYaw(APawn* Pawn, float DeltaYaw);
	void CaptureBaseSpeed(APawn* Pawn);
	void RefreshInputIgnore(APawn* Pawn);

	FUWDriverCommand Command;
	float InputAge = TNumericLimits<float>::Max();
	float KinematicSpeed = 0.0f;
	float BaseMovementMaxSpeed = -1.0f;
	bool bInputLocked = false;
	bool bAppliedIgnoreMoveInput = false;

	UPROPERTY(Transient)
	FUWSpeedModifierStack Modifiers;

	/** Replicated so clients can play spin and boost cosmetics. */
	UPROPERTY(Replicated, Transient)
	float SpinOutRemaining = 0.0f;

	UPROPERTY(Replicated, Transient)
	float ReplicatedMultiplier = 1.0f;
};
