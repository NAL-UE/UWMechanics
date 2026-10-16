// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UWRaceProgress.generated.h"

/**
 * Pure race-progress logic: checkpoint gates, lap counting, wrong-way detection and ranking.
 * Nothing here touches a world, so every rule is testable with plain numbers; the race
 * subsystem only feeds in "distance along the centre line" and "lateral offset" per racer.
 *
 * ── The gate model ──
 *
 * A track is a centre line of length L with ordered gates at distances along it. Gate 0 is the
 * start line at distance 0. On a closed loop the gates are 0 = d0 < d1 < ... < dn-1 < L and
 * crossing gate 0 after all the others completes a lap. On a point-to-point track the last gate
 * sits at L and crossing it completes the (only) lap.
 *
 * A gate is passed when the racer's projected distance moves forward across it within one
 * update AND the racer is within the gate's half width of the centre line. Only the NEXT gate
 * in order can be passed, so a shortcut that skips a gate - or a projection jump across a
 * hairpin, or a teleport - never counts: the racer has to come back for the gate it missed.
 */

/** Ordered checkpoint gates on a track centre line. */
USTRUCT(BlueprintType)
struct UWRACING_API FUWRaceGateSet
{
	GENERATED_BODY()

	/** Distance along the centre line of each gate, ascending, first is 0. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	TArray<float> Distances;

	/** Per-gate half width (cm). Missing entries use DefaultHalfWidth. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	TArray<float> HalfWidths;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float DefaultHalfWidth = 1500.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float TrackLength = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	bool bClosedLoop = true;

	/**
	 * Evenly spaced gates. NumCheckpoints counts the gates of one lap including the start line
	 * (closed loop) or the segments between start and finish (point-to-point, which therefore
	 * has NumCheckpoints + 1 gates). Clamped to at least 2.
	 */
	static FUWRaceGateSet MakeEvenlySpaced(float Length, int32 NumCheckpoints, bool bClosed, float HalfWidth);

	int32 Num() const { return Distances.Num(); }
	bool IsValid() const;

	/** The gate whose crossing completes a lap. */
	int32 FinishGate() const { return bClosedLoop ? 0 : Num() - 1; }

	float GetHalfWidth(int32 Gate) const;

	/** Distance from Gate to the gate after it (wrapping on a loop; 0 after the finish of a
	 *  point-to-point track). */
	float SegmentLengthAfter(int32 Gate) const;

	/** Raw into [0, L) on a loop; unchanged otherwise. */
	float WrapForward(float Raw) const;
};

UENUM(BlueprintType)
enum class EUWLapEventType : uint8
{
	CheckpointPassed,
	LapCompleted
};

USTRUCT(BlueprintType)
struct UWRACING_API FUWLapEvent
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	EUWLapEventType Type = EUWLapEventType::CheckpointPassed;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	int32 Gate = 0;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	int32 LapsCompleted = 0;

	/** Where in the update step the gate was crossed, 0 (previous sample) .. 1 (this sample).
	 *  Lets lap and finish times be interpolated below the tick rate. */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	float StepFraction = 1.0f;
};

/** One racer's progress through a gate set. */
USTRUCT(BlueprintType)
struct UWRACING_API FUWLapTracker
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	int32 LapsCompleted = 0;

	/** Index of the last gate passed; 0 (the start line) at the start of a race. */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	int32 LastGate = 0;

	/** Every gate accepted this race, across laps. Monotonic; the primary ranking key. */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	int32 GatesPassed = 0;

	/** Latest projected distance along the centre line. */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	float CurrentDistance = 0.0f;

	/** A forward move longer than this in one update is treated as a jump (teleport, projection
	 *  flipping to another leg of the track) and never passes a gate. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float MaxStepDistance = 4000.0f;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	bool bHasDistance = false;

	/** Back to "standing behind the start line, nothing passed". */
	void Reset();

	/** Moves the racer without counting anything (grid placement, countdown creep). */
	void SetDistanceNoCount(float Distance);

	/**
	 * Feeds one new sample. Appends accepted gate passes to OutEvents (may be null).
	 * @return the number of gates accepted by this update.
	 */
	int32 Update(const FUWRaceGateSet& Gates, float NewDistance, float LateralOffset, TArray<FUWLapEvent>* OutEvents);

	/** INDEX_NONE once a point-to-point track has been finished. */
	int32 GetNextGate(const FUWRaceGateSet& Gates) const;

	/** Signed distance driven past the last gate: negative while behind it (e.g. on the grid),
	 *  clamped to the segment so a missed gate cannot be out-ranked from beyond it. */
	float GetDistanceSinceLastGate(const FUWRaceGateSet& Gates) const;

	/** Total distance driven in the race, cm, consistent across laps. */
	float GetRaceDistance(const FUWRaceGateSet& Gates) const;
};

/** Debounced "driving against the track direction". */
USTRUCT(BlueprintType)
struct UWRACING_API FUWWrongWayDetector
{
	GENERATED_BODY()

	/** Seconds of sustained reverse travel before the flag raises. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float HoldTime = 1.0f;

	/** Below this speed (cm/s) the state is held: a stationary or spinning racer is not
	 *  "driving the wrong way". */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float MinSpeed = 150.0f;

	/** Alignment (travel direction . track tangent) below -Threshold counts as reverse,
	 *  above +Threshold clears. The band in between holds the current state. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float Threshold = 0.25f;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	float Timer = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	bool bWrongWay = false;

	/** @return true when bWrongWay changed. */
	bool Update(float Alignment, float Speed, float DeltaSeconds);

	void Reset() { Timer = 0.0f; bWrongWay = false; }
};

/** What ranking needs to know about one racer. */
struct UWRACING_API FUWRankInput
{
	int32 Id = 0;
	bool bFinished = false;
	bool bDNF = false;
	float FinishTime = 0.0f;
	int32 GatesPassed = 0;
	float DistanceSinceGate = 0.0f;
};

namespace UWRaceRanking
{
	/**
	 * Strict "A is ahead of B". Finishers first by finish time, then everyone still racing by
	 * (gates passed, distance past the last gate), DNFs last. Ties fall back to Id so the order
	 * is total and stable between frames.
	 */
	UWRACING_API bool IsAhead(const FUWRankInput& A, const FUWRankInput& B);

	/** @return indices into Inputs, leader first. */
	UWRACING_API TArray<int32> ComputeOrder(const TArray<FUWRankInput>& Inputs);
}
