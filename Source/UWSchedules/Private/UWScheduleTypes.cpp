// Copyright NALWorlds Team. All Rights Reserved.

#include "UWScheduleTypes.h"

namespace
{
	double WrapDay(double Value)
	{
		double R = FMath::Fmod(Value, 24.0);
		if (R < 0.0)
		{
			R += 24.0;
		}
		return R;
	}
}

FUWScheduleDestination FUWScheduleDestination::MakeAnchor(FName AnchorName)
{
	FUWScheduleDestination D;
	D.Kind = EUWScheduleDestinationKind::Anchor;
	D.Name = AnchorName;
	return D;
}

FUWScheduleDestination FUWScheduleDestination::MakeActorTag(FName Tag)
{
	FUWScheduleDestination D;
	D.Kind = EUWScheduleDestinationKind::ActorTag;
	D.Name = Tag;
	return D;
}

FUWScheduleDestination FUWScheduleDestination::MakeLocation(const FVector& InLocation)
{
	FUWScheduleDestination D;
	D.Kind = EUWScheduleDestinationKind::Location;
	D.Location = InLocation;
	return D;
}

int32 FUWScheduleEntry::GetSpecificity() const
{
	return (RequiredFlags.Num() + ForbiddenFlags.Num() + Conditions.Num()) * 2 + (DayMask != 0 ? 1 : 0);
}

double FUWScheduleEntry::GetDurationHours() const
{
	const double Duration = WrapDay(static_cast<double>(EndHour) - static_cast<double>(StartHour));
	return Duration <= KINDA_SMALL_NUMBER ? 24.0 : Duration;
}

bool FUWScheduleEvaluator::DayMaskContains(int32 DayMask, int32 ScheduleDay)
{
	if (ScheduleDay < 1 || ScheduleDay > 32)
	{
		return false;
	}
	if (DayMask == 0)
	{
		return true;
	}
	return (static_cast<uint32>(DayMask) & (1u << (ScheduleDay - 1))) != 0;
}

bool FUWScheduleEvaluator::IsInWindow(const FUWScheduleEntry& Entry, const FUWScheduleTimeContext& Time,
                                      double& OutHoursSinceStart)
{
	// Work in day-relative hours (0 = the moment the day starts), where "the day an entry
	// starts on" is unambiguous even when the day boundary is not midnight.
	const double StartOffset = WrapDay(static_cast<double>(Entry.StartHour) - Time.DayStartHour);
	const double Duration = Entry.GetDurationHours();
	const double Now = Time.DayRelativeHours;

	if (DayMaskContains(Entry.DayMask, Time.ScheduleDay) && Now >= StartOffset && Now < StartOffset + Duration)
	{
		OutHoursSinceStart = Now - StartOffset;
		return true;
	}

	// The tail of an occurrence that began yesterday and runs past the day boundary.
	if (Time.PreviousScheduleDay > 0 && StartOffset + Duration > 24.0
		&& DayMaskContains(Entry.DayMask, Time.PreviousScheduleDay)
		&& Now + 24.0 < StartOffset + Duration)
	{
		OutHoursSinceStart = Now + 24.0 - StartOffset;
		return true;
	}
	return false;
}

FUWScheduleMatch FUWScheduleEvaluator::Evaluate(const TArray<FUWScheduleEntry>& Entries,
                                                const FUWScheduleTimeContext& Time,
                                                const FUWWorldFlags& Flags)
{
	FUWScheduleMatch Best;
	int32 BestPriority = 0;
	int32 BestSpecificity = 0;

	for (int32 Index = 0; Index < Entries.Num(); ++Index)
	{
		const FUWScheduleEntry& Entry = Entries[Index];
		double Since = 0.0;
		if (!IsInWindow(Entry, Time, Since))
		{
			continue;
		}
		if (!Flags.EvaluateAll(Entry.RequiredFlags, Entry.ForbiddenFlags, Entry.Conditions))
		{
			continue;
		}

		const int32 Specificity = Entry.GetSpecificity();
		// Strictly greater only: an equal candidate later in the list never displaces an
		// earlier one, which is the "then order" rule.
		const bool bBetter = !Best.IsValid()
			|| Entry.Priority > BestPriority
			|| (Entry.Priority == BestPriority && Specificity > BestSpecificity);
		if (bBetter)
		{
			Best.EntryIndex = Index;
			Best.HoursSinceStart = Since;
			Best.HoursRemaining = FMath::Max(0.0, Entry.GetDurationHours() - Since);
			BestPriority = Entry.Priority;
			BestSpecificity = Specificity;
		}
	}
	return Best;
}

FVector FUWScheduleEvaluator::InterpolateTravel(const FVector& Origin, const FVector& Destination,
                                                double HoursTravelling, double SpeedPerGameHour, bool& bOutArrived)
{
	const double Distance = FVector::Dist(Origin, Destination);
	if (Distance <= KINDA_SMALL_NUMBER)
	{
		bOutArrived = true;
		return Destination;
	}
	if (SpeedPerGameHour <= 0.0)
	{
		// No speed means "teleports": a schedule without travel modelling should still put
		// people where they belong instead of leaving them stranded at the origin.
		bOutArrived = true;
		return Destination;
	}
	const double Covered = FMath::Max(0.0, HoursTravelling) * SpeedPerGameHour;
	if (Covered >= Distance)
	{
		bOutArrived = true;
		return Destination;
	}
	bOutArrived = false;
	return Origin + (Destination - Origin) * (Covered / Distance);
}
