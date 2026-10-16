// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "UWCycleClock.h"
#include "UWWorldFlags.h"
#include "UWScheduleTypes.generated.h"

/** How a schedule entry names the place it happens at. */
UENUM(BlueprintType)
enum class EUWScheduleDestinationKind : uint8
{
	/** Stay wherever the NPC is. */
	None,
	/** An AUWScheduleAnchor with this AnchorName. Survives level edits that move the spot. */
	Anchor,
	/** The first actor carrying this actor tag. */
	ActorTag,
	/** An explicit world position. */
	Location
};

USTRUCT(BlueprintType)
struct UWSCHEDULES_API FUWScheduleDestination
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules")
	EUWScheduleDestinationKind Kind = EUWScheduleDestinationKind::None;

	/** Anchor name (Kind = Anchor) or actor tag (Kind = ActorTag). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules",
		meta = (EditCondition = "Kind == EUWScheduleDestinationKind::Anchor || Kind == EUWScheduleDestinationKind::ActorTag"))
	FName Name;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules",
		meta = (EditCondition = "Kind == EUWScheduleDestinationKind::Location"))
	FVector Location = FVector::ZeroVector;

	static FUWScheduleDestination MakeAnchor(FName AnchorName);
	static FUWScheduleDestination MakeActorTag(FName Tag);
	static FUWScheduleDestination MakeLocation(const FVector& InLocation);
};

/**
 * One line of an NPC's timetable: "on days 1 and 2, from 22:00 to 06:00, sleep at the inn,
 * unless the inn burned down".
 */
USTRUCT(BlueprintType)
struct UWSCHEDULES_API FUWScheduleEntry
{
	GENERATED_BODY()

	/** Optional label for debugging, logs and Lua. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules")
	FName EntryName;

	/** Bit (d-1) enables schedule day d: the cycle day in Loop mode, weekday + 1 in Calendar
	 *  mode. 0 means every day. Refers to the day the entry STARTS on: a 22:00-06:00 entry on
	 *  day 1 is still active at 03:00 on day 2. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules", meta = (Bitmask))
	int32 DayMask = 0;

	/** Clock hour the entry begins, [0, 24). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules", meta = (ClampMin = "0.0", ClampMax = "24.0"))
	float StartHour = 0.f;

	/** Clock hour the entry ends (exclusive). An end at or before the start wraps past
	 *  midnight; an end equal to the start means a full 24 hours. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules", meta = (ClampMin = "0.0", ClampMax = "24.0"))
	float EndHour = 24.f;

	/** What the NPC is doing (UW.Schedule.Activity.*). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules", meta = (Categories = "UW.Schedule.Activity"))
	FGameplayTag Activity;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules")
	FUWScheduleDestination Destination;

	/** Every one of these flags must be set. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules")
	TArray<FName> RequiredFlags;

	/** None of these flags may be set. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules")
	TArray<FName> ForbiddenFlags;

	/** Numeric conditions (counter >= 3 ...). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules")
	TArray<FUWFlagCondition> Conditions;

	/** Higher wins. Specificity and then list order break ties. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules")
	int32 Priority = 0;

	/** How narrowly this entry is targeted: two points per flag test, one for a day mask. A
	 *  flag test outweighs a day restriction because a story branch is the more deliberate
	 *  authoring decision. */
	int32 GetSpecificity() const;

	/** Duration in hours (0, 24]. */
	double GetDurationHours() const;
};

/** The result of evaluating a schedule at one moment. */
USTRUCT(BlueprintType)
struct UWSCHEDULES_API FUWScheduleMatch
{
	GENERATED_BODY()

	/** Index into the entry list, INDEX_NONE when nothing applies. */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Schedules")
	int32 EntryIndex = INDEX_NONE;

	/** How long ago the current occurrence of the entry began, in game hours. */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Schedules")
	double HoursSinceStart = 0.0;

	/** Hours left until the occurrence ends. */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Schedules")
	double HoursRemaining = 0.0;

	bool IsValid() const { return EntryIndex != INDEX_NONE; }
};

/**
 * Pure schedule logic. Deterministic: the same entries, moment and flags always give the
 * same answer, which is what lets a client derive an NPC's activity from the replicated clock
 * instead of receiving it, and lets catch-up reconstruct where someone "would have been".
 */
struct UWSCHEDULES_API FUWScheduleEvaluator
{
	/** Pick the active entry: highest Priority, then highest specificity, then lowest index. */
	static FUWScheduleMatch Evaluate(const TArray<FUWScheduleEntry>& Entries,
	                                 const FUWScheduleTimeContext& Time,
	                                 const FUWWorldFlags& Flags);

	/** Whether one entry's time window covers the moment (ignores flags). Writes how long ago
	 *  that occurrence began. */
	static bool IsInWindow(const FUWScheduleEntry& Entry, const FUWScheduleTimeContext& Time,
	                       double& OutHoursSinceStart);

	static bool DayMaskContains(int32 DayMask, int32 ScheduleDay);

	/**
	 * Straight-line travel progress: where someone who set off from Origin towards
	 * Destination HoursTravelling ago, at SpeedPerGameHour, is now. Used both by catch-up and
	 * by direct (controller-less) movement so the two always agree.
	 */
	static FVector InterpolateTravel(const FVector& Origin, const FVector& Destination,
	                                 double HoursTravelling, double SpeedPerGameHour, bool& bOutArrived);
};

/** A world event pinned to the clock: the carnival fireworks, the moon's last night. */
USTRUCT(BlueprintType)
struct UWSCHEDULES_API FUWTimedEvent
{
	GENERATED_BODY()

	/** Unique per subsystem; registering a second event with the same id replaces the first. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules")
	FName EventId;

	/** Day it fires on (cycle day in Loop mode, absolute day in Calendar mode). 0 = every
	 *  day, once per day. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules", meta = (ClampMin = "0"))
	int32 Day = 1;

	/** Clock hour it fires at, [0, 24). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules", meta = (ClampMin = "0.0", ClampMax = "24.0"))
	float Hour = 0.f;

	/** GameplayMessageSubsystem channel; UW.Schedule.Event.Timed when unset. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules")
	FGameplayTag Channel;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules")
	TArray<FName> RequiredFlags;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules")
	TArray<FName> ForbiddenFlags;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules")
	TArray<FUWFlagCondition> Conditions;
};

/** Payload broadcast on a timed event's channel and on the schedule lifecycle channels. */
USTRUCT(BlueprintType)
struct UWSCHEDULES_API FUWScheduleMessage
{
	GENERATED_BODY()

	/** The timed event's id; NAME_None for lifecycle broadcasts. */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Schedules")
	FName EventId;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Schedules")
	int32 Cycle = 0;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Schedules")
	int32 Day = 1;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Schedules")
	float Hour = 0.f;
};

/** Which (event, day) pairs already fired in the current cycle. */
USTRUCT(BlueprintType)
struct UWSCHEDULES_API FUWFiredEventRecord
{
	GENERATED_BODY()

	FUWFiredEventRecord() = default;
	FUWFiredEventRecord(FName InEventId, int32 InDay) : EventId(InEventId), Day(InDay) {}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules")
	FName EventId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules")
	int32 Day = 0;

	bool operator==(const FUWFiredEventRecord& Other) const { return EventId == Other.EventId && Day == Other.Day; }
};

/** Everything the schedule system needs to resume exactly where it was. */
USTRUCT(BlueprintType)
struct UWSCHEDULES_API FUWScheduleSaveState
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "UW Mechanics|Schedules")
	double AbsoluteHours = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "UW Mechanics|Schedules")
	int32 CycleIndex = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "UW Mechanics|Schedules")
	float TimeScale = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "UW Mechanics|Schedules")
	bool bPaused = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "UW Mechanics|Schedules")
	bool bHeldAtCycleEnd = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "UW Mechanics|Schedules")
	TArray<FUWWorldFlagRecord> Flags;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "UW Mechanics|Schedules")
	TArray<FUWFiredEventRecord> FiredEvents;
};
