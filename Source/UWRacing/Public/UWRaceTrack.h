// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "UWRaceProgress.h"
#include "UWRaceTrack.generated.h"

class UBoxComponent;
class USplineComponent;

/**
 * A placed checkpoint gate. Its position along the track is where its location projects onto
 * the centre line; its half width is the box's Y extent. Crossing is detected from the racer's
 * projected progress, not from overlap events, so it works identically on a dedicated server,
 * in a replay and in a headless test - the box is the designer's handle and the gate's size.
 */
UCLASS(Blueprintable)
class UWRACING_API AUWRaceCheckpoint : public AActor
{
	GENERATED_BODY()

public:
	AUWRaceCheckpoint();

	/** Gates are taken in ascending OrderIndex; it must agree with the direction of the spline. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	int32 OrderIndex = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UW Mechanics|Racing")
	TObjectPtr<UBoxComponent> Gate;

	float GetHalfWidth() const;
};

/**
 * A race track: a spline centre line (closed loop or point-to-point), ordered checkpoints,
 * a start grid and a lap count. The start/finish line is the first spline point on a loop;
 * a point-to-point track starts at the first point and finishes at the last.
 */
UCLASS(Blueprintable)
class UWRACING_API AUWRaceTrack : public AActor
{
	GENERATED_BODY()

public:
	AUWRaceTrack();

	virtual void OnConstruction(const FTransform& Transform) override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UW Mechanics|Racing")
	TObjectPtr<USplineComponent> TrackSpline;

	/** Optional AI racing line. Used by AI racers when it has at least two points; the centre
	 *  line otherwise. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UW Mechanics|Racing")
	TObjectPtr<USplineComponent> RacingLine;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	bool bClosedLoop = true;

	/** Laps of a closed loop. A point-to-point track is always one lap. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing", meta = (ClampMin = "1"))
	int32 LapCount = 3;

	/** Gates generated along the spline when PlacedCheckpoints is empty. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing", meta = (ClampMin = "2"))
	int32 NumGeneratedCheckpoints = 8;

	/** Half width of generated gates (cm). A racer further than this from the centre line
	 *  when crossing does not pass the gate. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float GateHalfWidth = 1500.0f;

	/** Hand-placed gates. When non-empty they replace the generated ones (the start line at
	 *  spline distance 0 - and the finish of a point-to-point track - are always added). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	TArray<TObjectPtr<AUWRaceCheckpoint>> PlacedCheckpoints;

	/** Explicit grid slots relative to this actor. Generated behind the start line when empty. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing", meta = (MakeEditWidget))
	TArray<FTransform> GridSlots;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing|Grid")
	int32 GridColumns = 2;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing|Grid")
	float GridRowSpacing = 700.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing|Grid")
	float GridColumnSpacing = 450.0f;

	/** Rows reserved for the generated grid of a point-to-point track (see GetGridTransform). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing|Grid", meta = (ClampMin = "1"))
	int32 PointToPointGridRows = 6;

	/** Distance from the start line to the first grid row. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing|Grid")
	float GridStartOffset = 300.0f;

	/** Replace the centre line with these world-space points (AI Editor / Lua / tests). */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Racing")
	void SetTrackPoints(const TArray<FVector>& WorldPoints, bool bInClosedLoop);

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	float GetTrackLength() const;

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	int32 GetEffectiveLapCount() const { return bClosedLoop ? FMath::Max(LapCount, 1) : 1; }

	/** The ordered gates a race will use. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Racing")
	FUWRaceGateSet BuildGateSet() const;

	/**
	 * Projects a world location onto the centre line.
	 * @param OutDistance  distance along the spline, cm.
	 * @param OutLateral   signed horizontal offset, positive to the right of travel.
	 * @param OutDirection unit track direction at that point.
	 */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Racing")
	void ProjectLocation(const FVector& WorldLocation, float& OutDistance, float& OutLateral, FVector& OutDirection) const;

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	FVector GetLocationAtDistance(float Distance) const;

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	FVector GetDirectionAtDistance(float Distance) const;

	/** World transform of grid slot SlotIndex (0 = pole). */
	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	FTransform GetGridTransform(int32 SlotIndex) const;

	/** The spline the AI should follow. */
	USplineComponent* GetAIRacingLine() const;

	/** Distance wrapped into [0, L) on a loop, clamped on a point-to-point track. */
	float NormaliseDistance(float Distance) const;
};
