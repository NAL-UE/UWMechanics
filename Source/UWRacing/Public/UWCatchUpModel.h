// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Curves/CurveFloat.h"
#include "UWCatchUpModel.generated.h"

/**
 * Catch-up ("rubber-banding"): a speed multiplier as a function of how far a racer is behind
 * (or ahead of) a reference racer, measured along the track.
 *
 *   gap <= DeadZone           -> 1.0 (close racing is left alone)
 *   gap grows to FullEffectGap -> 1 + MaxBoost   (behind)   /  1 - MaxSlowdown (ahead)
 *
 * The shape between is (normalised gap)^Exponent, or Curve when it has keys. Strength scales
 * the effect, but MaxBoost / MaxSlowdown are hard caps: a strength above 1 reaches the cap
 * sooner, it never exceeds it.
 *
 * Humans and AI get separate settings because the design goals differ: AI rubber-banding keeps
 * the pack around the human players (bots behind speed up, bots ahead of the best human ease
 * off), while human catch-up - if enabled at all - should be too subtle to feel.
 */
USTRUCT(BlueprintType)
struct UWRACING_API FUWCatchUpSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	bool bEnabled = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing", meta = (ClampMin = "0"))
	float Strength = 1.0f;

	/** Gap (cm) inside which nothing happens. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing", meta = (ClampMin = "0"))
	float DeadZone = 500.0f;

	/** Gap (cm) at which the full effect is reached. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing", meta = (ClampMin = "1"))
	float FullEffectGap = 10000.0f;

	/** Cap on the speed-up, as a fraction (0.15 = up to 115 % speed). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing", meta = (ClampMin = "0"))
	float MaxBoost = 0.15f;

	/** Cap on the slow-down of a racer AHEAD of the reference, as a fraction. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing", meta = (ClampMin = "0", ClampMax = "0.9"))
	float MaxSlowdown = 0.08f;

	/** Shape exponent when Curve is empty: 1 linear, >1 gentle near the dead zone. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing", meta = (ClampMin = "0.1"))
	float Exponent = 1.0f;

	/** Optional shape: X = normalised gap 0..1, Y = effect 0..1. Overrides Exponent when keyed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	FRuntimeFloatCurve Curve;

	/** AI defaults: noticeable both ways. */
	static FUWCatchUpSettings MakeAIDefault();

	/** Human defaults: off, and subtle if switched on (no slow-down for leading humans). */
	static FUWCatchUpSettings MakeHumanDefault();
};

struct UWRACING_API FUWCatchUpModel
{
	/** Effect fraction 0..1 for a normalised gap 0..1. */
	static float Shape(const FUWCatchUpSettings& Settings, float NormalisedGap);

	/**
	 * @param GapBehindReference  reference race distance minus own race distance, cm: positive
	 *                            when behind, negative when ahead.
	 * @return speed multiplier, 1.0 when disabled.
	 */
	static float ComputeMultiplier(const FUWCatchUpSettings& Settings, float GapBehindReference);
};

UENUM(BlueprintType)
enum class EUWRaceAIDifficulty : uint8
{
	Easy,
	Normal,
	Hard,
	Expert
};

/** How an AI racer drives. Presets via ForDifficulty; every field can be tuned per racer. */
USTRUCT(BlueprintType)
struct UWRACING_API FUWRaceAIProfile
{
	GENERATED_BODY()

	/** Multiplier on the vehicle's top speed, applied as a speed modifier. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float TopSpeedScale = 1.0f;

	/** Lookahead = LookaheadBase + speed * LookaheadTime (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float LookaheadBase = 600.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float LookaheadTime = 0.6f;

	/** Heading error (degrees) that produces full steering lock. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float FullLockAngle = 35.0f;

	/** How far ahead (seconds at current speed) the AI looks for corners to brake for. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float BrakeLookaheadTime = 1.2f;

	/** Track direction change (degrees) over the brake lookahead above which the AI lifts. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float CornerAngleThreshold = 40.0f;

	/** Throttle kept through a sharp corner (0..1); lower = more cautious. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float CornerThrottle = 0.55f;

	/** Seconds an item is held before the AI considers using it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float ItemUseDelay = 1.5f;

	/** Scales the AI catch-up strength for this racer. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float CatchUpStrength = 1.0f;

	/** Constant lateral offset band (cm) from the racing line, so bots do not drive in a file. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float LineOffsetRange = 150.0f;

	static FUWRaceAIProfile ForDifficulty(EUWRaceAIDifficulty Difficulty);
};
