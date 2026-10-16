// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "UWScheduleTimeSource.generated.h"

UINTERFACE(BlueprintType, MinimalAPI)
class UUWScheduleTimeSource : public UInterface
{
	GENERATED_BODY()
};

/**
 * Lets something else own the time of day - a sky system, a server-wide calendar - while
 * schedules follow it. When a source is set the subsystem stops advancing its own clock and
 * each tick moves it forward to wherever the source says it is, reporting every boundary in
 * between, so events and NPCs behave exactly as if the clock had run by itself.
 *
 * The source only ever moves time forward from the schedule's point of view: a day number
 * that goes backwards is taken as a new loop (or a reload) and is applied with SetTime.
 */
class UWSCHEDULES_API IUWScheduleTimeSource
{
	GENERATED_BODY()

public:
	/** Clock hour in [0, 24). */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "UW Mechanics|Schedules")
	float GetScheduleClockHour() const;

	/** Day number, 1-based: the cycle day for a loop, the absolute day for a calendar. */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "UW Mechanics|Schedules")
	int32 GetScheduleDay() const;
};

/**
 * A time source whose day and hour are simply set - by a sequencer track, a dialogue
 * script, a debug menu or a level script that owns time in its own way. Also the reference
 * implementation of IUWScheduleTimeSource.
 */
UCLASS(BlueprintType, Blueprintable)
class UWSCHEDULES_API UUWManualScheduleTimeSource : public UObject, public IUWScheduleTimeSource
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules", meta = (ClampMin = "1"))
	int32 Day = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules", meta = (ClampMin = "0.0", ClampMax = "23.999"))
	float ClockHour = 0.f;

	virtual float GetScheduleClockHour_Implementation() const override { return ClockHour; }
	virtual int32 GetScheduleDay_Implementation() const override { return Day; }
};
