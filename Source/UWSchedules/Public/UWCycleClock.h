// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UWCycleClock.generated.h"

/** How the day counter behaves at the end of DaysPerCycle. */
UENUM(BlueprintType)
enum class EUWCycleMode : uint8
{
	/** A fixed-length loop (three days, a week...). At the end it wraps to day 1 and
	 *  Cycle-scoped world flags are wiped: the time-loop structure. */
	Loop,
	/** Days keep counting forever; weekday, season and year are derived from the day number:
	 *  the farming-calendar structure. */
	Calendar
};

/** What a Loop clock does when the last day of the cycle runs out. */
UENUM(BlueprintType)
enum class EUWCycleEndBehavior : uint8
{
	/** Wrap to day 1 immediately and keep running (the remainder of the step carries over). */
	Wrap,
	/** Stop at the end and wait for an explicit ResetCycle(): lets the game play a
	 *  "the world ended" sequence before the loop restarts. */
	Hold
};

UENUM(BlueprintType)
enum class EUWClockBoundaryType : uint8
{
	Hour,
	DayChanged,
	CycleEnd
};

/** One boundary the clock crossed during an Advance, in chronological order. */
USTRUCT(BlueprintType)
struct UWSCHEDULES_API FUWClockBoundary
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Schedules")
	EUWClockBoundaryType Type = EUWClockBoundaryType::Hour;

	/** Cycle index the boundary belongs to (the one that ended, for CycleEnd). */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Schedules")
	int32 Cycle = 0;

	/** Day number at the boundary: the new day for DayChanged, the day that ended for CycleEnd. */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Schedules")
	int32 Day = 1;

	/** Clock hour (0..23) reached at the boundary. */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Schedules")
	int32 Hour = 0;
};

/**
 * A continuous stretch of time inside one cycle, in cycle-relative hours. An Advance that
 * wraps the loop produces one segment per cycle touched; timed events are matched against
 * segments so an event inside a skipped stretch is neither lost nor fired in the wrong cycle.
 */
USTRUCT(BlueprintType)
struct UWSCHEDULES_API FUWClockSegment
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Schedules")
	int32 Cycle = 0;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Schedules")
	double FromHours = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Schedules")
	double ToHours = 0.0;

	/** True when the stretch ran into the end of the cycle (wrapped or held). */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Schedules")
	bool bEndsAtCycleEnd = false;
};

USTRUCT(BlueprintType)
struct UWSCHEDULES_API FUWClockAdvanceResult
{
	GENERATED_BODY()

	/** Hard cap on Boundaries so a step of a thousand game days cannot allocate 24k entries;
	 *  the counters below stay exact regardless. */
	static constexpr int32 MaxReportedBoundaries = 512;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Schedules")
	double GameHoursAdvanced = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Schedules")
	int32 HoursCrossed = 0;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Schedules")
	int32 DaysChanged = 0;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Schedules")
	int32 CyclesEnded = 0;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Schedules")
	bool bBoundariesTruncated = false;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Schedules")
	TArray<FUWClockBoundary> Boundaries;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Schedules")
	TArray<FUWClockSegment> Segments;
};

/** Where in the schedule week/cycle a moment falls; what the schedule evaluator consumes. */
USTRUCT(BlueprintType)
struct UWSCHEDULES_API FUWScheduleTimeContext
{
	GENERATED_BODY()

	/** 1-based day used by schedule day masks: the cycle day in Loop mode, the weekday + 1 in
	 *  Calendar mode. */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Schedules")
	int32 ScheduleDay = 1;

	/** The schedule day before ScheduleDay, or 0 when there is none (the first day of a loop:
	 *  nothing spills over from a cycle that was erased). */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Schedules")
	int32 PreviousScheduleDay = 0;

	/** Hours since the current day began (0..24), i.e. measured from DayStartHour. */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Schedules")
	double DayRelativeHours = 0.0;

	/** The day's start hour the context was built with; entry times are converted with it. */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Schedules")
	int32 DayStartHour = 0;
};

/**
 * A multi-day game clock, plain data plus arithmetic, testable without a world.
 *
 * Time is held as one number - hours since the start of day 1 of the current cycle - and
 * everything else (day, clock hour, weekday, season) is derived from it. Holding a day counter
 * and an hour separately is how clocks end up at "day 2, 25:30" after a large step.
 *
 * A day starts at DayStartHour, not necessarily midnight: with DayStartHour = 6 the hours
 * 00:00-05:59 still belong to the previous day, the way a time-loop game's "night of the
 * first day" does. Day numbers, day masks and the cycle boundary all use that convention.
 */
USTRUCT(BlueprintType)
struct UWSCHEDULES_API FUWCycleClock
{
	GENERATED_BODY()

	// ---------------- configuration ----------------

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules")
	EUWCycleMode Mode = EUWCycleMode::Loop;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules")
	EUWCycleEndBehavior EndBehavior = EUWCycleEndBehavior::Wrap;

	/** Real seconds one game day lasts at TimeScale 1. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules", meta = (ClampMin = "1.0"))
	float SecondsPerDay = 1440.f;

	/** Loop length in days. Calendar mode ignores it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules", meta = (ClampMin = "1", ClampMax = "32"))
	int32 DaysPerCycle = 3;

	/** Clock hour at which a day (and the cycle) begins. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules", meta = (ClampMin = "0", ClampMax = "23"))
	int32 DayStartHour = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules", meta = (ClampMin = "0.0"))
	float TimeScale = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules")
	bool bPaused = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules|Calendar", meta = (ClampMin = "1", ClampMax = "32"))
	int32 DaysPerWeek = 7;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules|Calendar", meta = (ClampMin = "1"))
	int32 DaysPerSeason = 28;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules|Calendar", meta = (ClampMin = "1"))
	int32 SeasonsPerYear = 4;

	// ---------------- state ----------------

	/** Hours since day 1 began, in the current cycle (Loop) or since the calendar began. */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Schedules")
	double AbsoluteHours = 0.0;

	/** How many loops have completed. Calendar clocks stay at 0. */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Schedules")
	int32 CycleIndex = 0;

	/** Set when EndBehavior is Hold and the cycle ran out; Advance does nothing until ResetCycle. */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Schedules")
	bool bHeldAtCycleEnd = false;

	// ---------------- stepping ----------------

	/** Advance by real seconds, honouring pause and TimeScale. */
	FUWClockAdvanceResult Advance(float RealDeltaSeconds);

	/** Advance by game hours, ignoring pause and TimeScale (skips and catch-up use this). */
	FUWClockAdvanceResult AdvanceGameHours(double GameHours);

	/** Back to day 1 at DayStartHour. In Loop mode this counts a completed cycle. */
	void ResetCycle();

	/** Jump without reporting boundaries. Returns false (and changes nothing) for a day
	 *  outside the cycle (Loop), a day < 1 or an hour outside [0, 24). */
	bool SetTime(int32 Day, float ClockHour);

	/** Convert (day, clock hour) to AbsoluteHours. Does not validate. */
	double ToAbsoluteHours(int32 Day, float ClockHour) const;

	// ---------------- queries ----------------

	/** Loop length in hours; 0 in Calendar mode (no end). */
	double GetCycleLengthHours() const;
	int32 GetDay() const { return DayAt(AbsoluteHours); }
	/** Clock-face hours in [0, 24). */
	double GetTimeOfDay() const;
	int32 GetHour() const;
	int32 GetMinute() const;
	float GetNormalizedTimeOfDay() const { return static_cast<float>(GetTimeOfDay() / 24.0); }
	/** Hours since the current day began, [0, 24]. */
	double GetDayRelativeHours() const;

	/** 0-based weekday and season, 1-based day-of-season and year, derived from GetDay(). */
	int32 GetWeekday() const;
	int32 GetSeason() const;
	int32 GetDayOfSeason() const;
	int32 GetYear() const;

	/** Real seconds one game hour takes at the current TimeScale. A stopped clock (scale 0)
	 *  reports the scale-1 value: callers use this to turn walking speed into game time, and
	 *  an infinite answer would freeze every NPC mid-road. */
	double GetRealSecondsPerGameHour() const;

	FUWScheduleTimeContext MakeTimeContext() const { return MakeTimeContextAt(AbsoluteHours); }
	FUWScheduleTimeContext MakeTimeContextAt(double InAbsoluteHours) const;

	/** Day number for an arbitrary AbsoluteHours value, clamped to the cycle in Loop mode. */
	int32 DayAt(double InAbsoluteHours) const;

	int32 SafeDaysPerCycle() const { return FMath::Clamp(DaysPerCycle, 1, 32); }
	int32 SafeDayStartHour() const { return FMath::Clamp(DayStartHour, 0, 23); }

private:
	int32 ScheduleDayForDay(int32 Day) const;
	void EmitBoundaries(double From, double To, FUWClockAdvanceResult& Result) const;
};
