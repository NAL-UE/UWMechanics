// Copyright NALWorlds Team. All Rights Reserved.

#include "UWCycleClock.h"

namespace
{
	/** Positive modulo for hours; FMath::Fmod keeps the sign of the dividend. */
	double WrapHours(double Value, double Period)
	{
		double R = FMath::Fmod(Value, Period);
		if (R < 0.0)
		{
			R += Period;
		}
		return R;
	}
}

FUWClockAdvanceResult FUWCycleClock::Advance(float RealDeltaSeconds)
{
	if (bPaused || RealDeltaSeconds <= 0.f || TimeScale <= 0.f)
	{
		return FUWClockAdvanceResult();
	}
	const double SafeSecondsPerDay = FMath::Max(1.0, static_cast<double>(SecondsPerDay));
	const double GameHours = static_cast<double>(RealDeltaSeconds) * TimeScale * 24.0 / SafeSecondsPerDay;
	return AdvanceGameHours(GameHours);
}

FUWClockAdvanceResult FUWCycleClock::AdvanceGameHours(double GameHours)
{
	FUWClockAdvanceResult Result;
	if (GameHours <= 0.0 || bHeldAtCycleEnd)
	{
		return Result;
	}

	double Remaining = GameHours;
	const double CycleLength = GetCycleLengthHours();

	// One iteration per cycle touched. Bounded by the step size, but a pathological step of
	// millions of hours on a one-day loop would spin; past this many wraps the intermediate
	// cycles carry no information worth the time, so the rest is folded arithmetically.
	constexpr int32 MaxSegmentWraps = 64;

	while (Remaining > 0.0)
	{
		const double From = AbsoluteHours;
		if (Mode == EUWCycleMode::Loop && From + Remaining >= CycleLength)
		{
			const double Consumed = CycleLength - From;
			EmitBoundaries(From, CycleLength, Result);

			FUWClockSegment Segment;
			Segment.Cycle = CycleIndex;
			Segment.FromHours = From;
			Segment.ToHours = CycleLength;
			Segment.bEndsAtCycleEnd = true;
			Result.Segments.Add(Segment);

			++Result.CyclesEnded;
			Result.GameHoursAdvanced += Consumed;
			Remaining -= Consumed;

			if (EndBehavior == EUWCycleEndBehavior::Hold)
			{
				AbsoluteHours = CycleLength;
				bHeldAtCycleEnd = true;
				break;
			}

			AbsoluteHours = 0.0;
			++CycleIndex;

			if (Result.Segments.Num() >= MaxSegmentWraps && CycleLength > UE_SMALL_NUMBER && Remaining >= CycleLength)
			{
				const int32 WholeCycles = FMath::FloorToInt32(Remaining / CycleLength);
				Result.CyclesEnded += WholeCycles;
				CycleIndex += WholeCycles;
				Result.HoursCrossed += WholeCycles * SafeDaysPerCycle() * 24;
				Result.DaysChanged += WholeCycles * (SafeDaysPerCycle() - 1);
				Result.GameHoursAdvanced += WholeCycles * CycleLength;
				Remaining -= WholeCycles * CycleLength;
				Result.bBoundariesTruncated = true;
			}
			continue;
		}

		const double To = From + Remaining;
		EmitBoundaries(From, To, Result);

		FUWClockSegment Segment;
		Segment.Cycle = CycleIndex;
		Segment.FromHours = From;
		Segment.ToHours = To;
		Result.Segments.Add(Segment);

		Result.GameHoursAdvanced += Remaining;
		AbsoluteHours = To;
		Remaining = 0.0;
	}

	return Result;
}

void FUWCycleClock::EmitBoundaries(double From, double To, FUWClockAdvanceResult& Result) const
{
	// An hour mark h (in cycle-relative hours) is crossed when From < h <= To. Because a day
	// starts on a whole hour (DayStartHour is an integer), whole relative hours are exactly
	// whole clock hours, and every 24th one is a day boundary.
	const int64 First = static_cast<int64>(FMath::FloorToDouble(From)) + 1;
	const int64 Last = static_cast<int64>(FMath::FloorToDouble(To));
	if (Last < First)
	{
		return;
	}

	const bool bLoop = Mode == EUWCycleMode::Loop;
	const int64 CycleEndMark = bLoop ? static_cast<int64>(SafeDaysPerCycle()) * 24 : -1;

	Result.HoursCrossed += static_cast<int32>(Last - First + 1);

	// Day marks in (From, To]: multiples of 24, minus the cycle end which is reported as such.
	const int64 DayMarks = (Last / 24) - ((First - 1) / 24);
	const bool bTouchesCycleEnd = bLoop && Last >= CycleEndMark && First <= CycleEndMark;
	Result.DaysChanged += static_cast<int32>(DayMarks - (bTouchesCycleEnd ? 1 : 0));

	const int32 StartHour = SafeDayStartHour();
	for (int64 H = First; H <= Last; ++H)
	{
		if (Result.Boundaries.Num() >= FUWClockAdvanceResult::MaxReportedBoundaries)
		{
			Result.bBoundariesTruncated = true;
			break;
		}

		FUWClockBoundary HourMark;
		HourMark.Type = EUWClockBoundaryType::Hour;
		HourMark.Cycle = CycleIndex;
		HourMark.Day = DayAt(static_cast<double>(H));
		HourMark.Hour = static_cast<int32>((StartHour + H) % 24);
		Result.Boundaries.Add(HourMark);

		if (H % 24 == 0 && Result.Boundaries.Num() < FUWClockAdvanceResult::MaxReportedBoundaries)
		{
			FUWClockBoundary DayMark = HourMark;
			if (H == CycleEndMark)
			{
				DayMark.Type = EUWClockBoundaryType::CycleEnd;
				DayMark.Day = SafeDaysPerCycle();
			}
			else
			{
				DayMark.Type = EUWClockBoundaryType::DayChanged;
				DayMark.Day = static_cast<int32>(H / 24) + 1;
			}
			Result.Boundaries.Add(DayMark);
		}
	}
}

void FUWCycleClock::ResetCycle()
{
	AbsoluteHours = 0.0;
	bHeldAtCycleEnd = false;
	if (Mode == EUWCycleMode::Loop)
	{
		++CycleIndex;
	}
}

bool FUWCycleClock::SetTime(int32 Day, float ClockHour)
{
	if (Day < 1 || ClockHour < 0.f || ClockHour >= 24.f)
	{
		return false;
	}
	if (Mode == EUWCycleMode::Loop && Day > SafeDaysPerCycle())
	{
		return false;
	}
	AbsoluteHours = ToAbsoluteHours(Day, ClockHour);
	bHeldAtCycleEnd = false;
	return true;
}

double FUWCycleClock::ToAbsoluteHours(int32 Day, float ClockHour) const
{
	const double Relative = WrapHours(static_cast<double>(ClockHour) - SafeDayStartHour(), 24.0);
	return static_cast<double>(FMath::Max(Day, 1) - 1) * 24.0 + Relative;
}

double FUWCycleClock::GetCycleLengthHours() const
{
	return Mode == EUWCycleMode::Loop ? static_cast<double>(SafeDaysPerCycle()) * 24.0 : 0.0;
}

int32 FUWCycleClock::DayAt(double InAbsoluteHours) const
{
	const int32 Day = FMath::FloorToInt32(FMath::Max(0.0, InAbsoluteHours) / 24.0) + 1;
	// The instant a Hold clock stops at is 24:00 of the last day, which arithmetic calls the
	// first moment of day N+1. It still belongs to the cycle that just ended.
	return Mode == EUWCycleMode::Loop ? FMath::Min(Day, SafeDaysPerCycle()) : Day;
}

double FUWCycleClock::GetDayRelativeHours() const
{
	if (Mode == EUWCycleMode::Loop && AbsoluteHours >= GetCycleLengthHours())
	{
		return 24.0;
	}
	return WrapHours(AbsoluteHours, 24.0);
}

double FUWCycleClock::GetTimeOfDay() const
{
	return WrapHours(SafeDayStartHour() + WrapHours(AbsoluteHours, 24.0), 24.0);
}

int32 FUWCycleClock::GetHour() const
{
	return FMath::Clamp(FMath::FloorToInt32(GetTimeOfDay()), 0, 23);
}

int32 FUWCycleClock::GetMinute() const
{
	const double Tod = GetTimeOfDay();
	return FMath::Clamp(FMath::FloorToInt32((Tod - FMath::FloorToDouble(Tod)) * 60.0), 0, 59);
}

int32 FUWCycleClock::GetWeekday() const
{
	return (GetDay() - 1) % FMath::Max(DaysPerWeek, 1);
}

int32 FUWCycleClock::GetSeason() const
{
	return ((GetDay() - 1) / FMath::Max(DaysPerSeason, 1)) % FMath::Max(SeasonsPerYear, 1);
}

int32 FUWCycleClock::GetDayOfSeason() const
{
	return (GetDay() - 1) % FMath::Max(DaysPerSeason, 1) + 1;
}

int32 FUWCycleClock::GetYear() const
{
	const int32 DaysPerYear = FMath::Max(DaysPerSeason, 1) * FMath::Max(SeasonsPerYear, 1);
	return (GetDay() - 1) / DaysPerYear + 1;
}

double FUWCycleClock::GetRealSecondsPerGameHour() const
{
	const double Scale = TimeScale > 0.f ? static_cast<double>(TimeScale) : 1.0;
	return FMath::Max(1.0, static_cast<double>(SecondsPerDay)) / (24.0 * Scale);
}

int32 FUWCycleClock::ScheduleDayForDay(int32 Day) const
{
	if (Mode == EUWCycleMode::Loop)
	{
		return Day;
	}
	return (Day - 1) % FMath::Max(DaysPerWeek, 1) + 1;
}

FUWScheduleTimeContext FUWCycleClock::MakeTimeContextAt(double InAbsoluteHours) const
{
	FUWScheduleTimeContext Context;
	Context.DayStartHour = SafeDayStartHour();

	const double Clamped = FMath::Max(0.0, InAbsoluteHours);
	const int32 Day = DayAt(Clamped);
	// Relative hours measured from the start of the (clamped) day, so the Hold instant reads
	// as "24 hours into the last day" rather than "0 hours into a day that does not exist".
	Context.DayRelativeHours = FMath::Clamp(Clamped - static_cast<double>(Day - 1) * 24.0, 0.0, 24.0);
	Context.ScheduleDay = ScheduleDayForDay(Day);
	Context.PreviousScheduleDay = Day > 1 ? ScheduleDayForDay(Day - 1) : 0;
	return Context;
}
