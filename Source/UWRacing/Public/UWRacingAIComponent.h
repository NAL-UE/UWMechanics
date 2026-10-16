// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "UWCatchUpModel.h"
#include "UWRaceTypes.h"
#include "UWRacingAIComponent.generated.h"

class USplineComponent;

/**
 * Pure driving and item decisions, so the AI's behaviour can be checked with numbers.
 * Coordinates are UE's: X forward, Y right, Z up; positive steer turns right.
 */
namespace UWRacingAI
{
	/** Signed heading error in degrees from Forward to ToTarget in the horizontal plane;
	 *  positive when the target is to the right. */
	UWRACING_API float HeadingErrorDegrees(const FVector& Forward, const FVector& ToTarget);

	/** Steering -1..1 proportional to the heading error, saturating at FullLockAngle. */
	UWRACING_API float ComputeSteer(const FVector& Forward, const FVector& ToTarget, float FullLockAngle);

	/**
	 * Full command toward a lookahead target.
	 * @param TrackDirNow / TrackDirAhead  track direction here and at the brake lookahead:
	 *                                     the angle between them is how sharp the coming corner is.
	 */
	UWRACING_API FUWDriverCommand ComputeCommand(const FVector& Forward, const FVector& ToTarget,
		const FVector& TrackDirNow, const FVector& TrackDirAhead, float Speed, const FUWRaceAIProfile& Profile);

	/**
	 * Whether to fire the held item now.
	 * @param GapAhead / GapBehind  track distance to the racer ahead / behind, negative when none.
	 * @param CornerAngle           sharpness of the coming corner, degrees.
	 */
	UWRACING_API bool ShouldUseItem(const FGameplayTag& Item, float HeldTime, const FUWRaceAIProfile& Profile,
		float GapAhead, float GapBehind, float CornerAngle);
}

/**
 * AI racer: follows the track's racing line (or RacingLineOverride) with a speed-dependent
 * lookahead, writes throttle/steer/brake into the owner's IUWRaceVehicle, recovers when stuck
 * and uses held items with simple situational rules. Catch-up is applied by the race
 * subsystem, scaled by Profile.CatchUpStrength; the profile's TopSpeedScale is applied here
 * as its own speed modifier.
 */
UCLASS(ClassGroup = (UWMechanics), meta = (BlueprintSpawnableComponent), Blueprintable)
class UWRACING_API UUWRacingAIComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UUWRacingAIComponent();

	/** Picks the preset into Profile (when bUseDifficultyPreset) at BeginPlay / first step. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	EUWRaceAIDifficulty Difficulty = EUWRaceAIDifficulty::Normal;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	bool bUseDifficultyPreset = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	FUWRaceAIProfile Profile;

	/** Line to follow instead of the track's. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	TObjectPtr<USplineComponent> RacingLineOverride;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	bool bAutoUseItems = true;

	/** Throttle after crossing the finish line (cool-down lap). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float FinishedThrottle = 0.4f;

	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Racing")
	void ApplyDifficulty(EUWRaceAIDifficulty NewDifficulty);

	/** One decision step; TickComponent forwards here. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Racing")
	void StepAI(float DeltaSeconds);

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	FUWDriverCommand GetLastCommand() const { return LastCommand; }

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	FVector GetLastTarget() const { return LastTarget; }

	/** This racer's constant offset from the line, cm (derived from its name, so stable). */
	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	float GetLineOffset() const { return LineOffset; }

protected:
	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	void EnsureInitialised();

	FUWDriverCommand LastCommand;
	FVector LastTarget = FVector::ZeroVector;
	float LineOffset = 0.0f;
	float StuckTime = 0.0f;
	float ReverseTime = 0.0f;
	bool bInitialised = false;
};
