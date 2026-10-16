// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "UWScheduleTypes.h"
#include "UWScheduleAsset.generated.h"

/**
 * An NPC's timetable as data. Several NPCs may share one asset (all the town guards); the
 * per-NPC state lives on UUWScheduleComponent.
 *
 * Gaps are allowed: when no entry applies the component falls back to DefaultActivity at
 * the spot where the NPC stands.
 */
UCLASS(BlueprintType)
class UWSCHEDULES_API UUWScheduleAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "UW Mechanics|Schedules", meta = (TitleProperty = "EntryName"))
	TArray<FUWScheduleEntry> Entries;

	/** Activity reported when no entry applies. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "UW Mechanics|Schedules", meta = (Categories = "UW.Schedule.Activity"))
	FGameplayTag DefaultActivity;

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Schedules")
	FUWScheduleMatch EvaluateAt(const FUWScheduleTimeContext& Time, const FUWWorldFlags& Flags) const
	{
		return FUWScheduleEvaluator::Evaluate(Entries, Time, Flags);
	}

	virtual FPrimaryAssetId GetPrimaryAssetId() const override
	{
		return FPrimaryAssetId(TEXT("UWSchedule"), GetFName());
	}
};
