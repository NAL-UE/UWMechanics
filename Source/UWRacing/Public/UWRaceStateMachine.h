// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UWRaceTypes.h"
#include "UWRaceStateMachine.generated.h"

/**
 * The race clock and its Setup -> Countdown -> Racing -> Finished transitions, with no idea of
 * who is racing. The subsystem tells it when a racer finishes and when everyone is done; it
 * answers when the start signal fires and when the stragglers' DNF deadline has passed.
 */
USTRUCT(BlueprintType)
struct UWRACING_API FUWRaceStateMachine
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	EUWRaceState State = EUWRaceState::Setup;

	/** Seconds on the grid before the start signal. 0 starts immediately. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float CountdownDuration = 3.0f;

	/** After the first racer finishes, the others have this long before they are DNF.
	 *  0 disables (everyone must finish). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float DNFTimeoutAfterFirstFinish = 30.0f;

	/** Hard cap on race time; 0 disables. Reaching it marks every unfinished racer DNF. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float MaxRaceTime = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	float CountdownRemaining = 0.0f;

	/** Seconds since the start signal. */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	float RaceTime = 0.0f;

	/** Race time at which the remaining racers become DNF; negative until someone finishes. */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	float DNFDeadline = -1.0f;

	/** Setup -> Countdown (or straight to Racing with no countdown). False from any other state. */
	bool BeginCountdown();

	/** Advances the clock. @return true when the state changed (Countdown -> Racing). The
	 *  countdown overshoot is carried into RaceTime so a coarse tick does not lose time. */
	bool Tick(float DeltaSeconds);

	/** Starts the DNF window on the first call during Racing. */
	void NotifyRacerFinished();

	/** True during Racing once the DNF deadline or the race-time cap has been reached. */
	bool IsDNFDue() const;

	/** Racing -> Finished. False from any other state. */
	bool Finish();

	/** Back to Setup with a zeroed clock. */
	void Reset();
};
