// Copyright NALWorlds Team. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "UWCycleClock.h"
#include "UWScheduleTypes.h"
#include "UWSchedulesTags.h"
#include "UWWorldFlags.h"

namespace UWScheduleLogicTest
{
	constexpr EAutomationTestFlags TestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter;

	/** 3-day loop, 10 real seconds per game hour, day starts at midnight. */
	FUWCycleClock MakeLoopClock()
	{
		FUWCycleClock Clock;
		Clock.Mode = EUWCycleMode::Loop;
		Clock.SecondsPerDay = 240.f;
		Clock.DaysPerCycle = 3;
		Clock.DayStartHour = 0;
		return Clock;
	}

	int32 CountType(const FUWClockAdvanceResult& R, EUWClockBoundaryType Type)
	{
		int32 N = 0;
		for (const FUWClockBoundary& B : R.Boundaries)
		{
			N += B.Type == Type ? 1 : 0;
		}
		return N;
	}

	FUWScheduleEntry MakeEntry(FName Name, float Start, float End, const FGameplayTag& Activity, int32 Priority = 0, int32 DayMask = 0)
	{
		FUWScheduleEntry E;
		E.EntryName = Name;
		E.StartHour = Start;
		E.EndHour = End;
		E.Activity = Activity;
		E.Priority = Priority;
		E.DayMask = DayMask;
		return E;
	}

	FUWScheduleTimeContext At(const FUWCycleClock& Clock, int32 Day, float Hour)
	{
		return Clock.MakeTimeContextAt(Clock.ToAbsoluteHours(Day, Hour));
	}
}

using namespace UWScheduleLogicTest;

// ----------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWSchedTagsRegistered, "UWMechanics.Schedules.Tags.Registered", UWScheduleLogicTest::TestFlags)
bool FUWSchedTagsRegistered::RunTest(const FString&)
{
	TestTrue(TEXT("Sleep tag valid"), UWScheduleTags::Activity_Sleep.GetTag().IsValid());
	TestTrue(TEXT("Work tag valid"), UWScheduleTags::Activity_Work.GetTag().IsValid());
	TestTrue(TEXT("Socialize tag valid"), UWScheduleTags::Activity_Socialize.GetTag().IsValid());
	TestTrue(TEXT("CycleReset channel valid"), UWScheduleTags::Event_CycleReset.GetTag().IsValid());
	TestTrue(TEXT("Timed channel is under UW.Schedule.Event"),
		UWScheduleTags::Event_Timed.GetTag().MatchesTag(UWScheduleTags::Event.GetTag()));
	TestTrue(TEXT("Sleep != Work (tags are distinct, not both empty)"),
		UWScheduleTags::Activity_Sleep.GetTag() != UWScheduleTags::Activity_Work.GetTag());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWSchedClockHours, "UWMechanics.Schedules.Clock.HourAndDayBoundaries", UWScheduleLogicTest::TestFlags)
bool FUWSchedClockHours::RunTest(const FString&)
{
	FUWCycleClock Clock = MakeLoopClock();

	FUWClockAdvanceResult R = Clock.Advance(25.f); // 2.5 game hours
	TestEqual(TEXT("abs hours"), Clock.AbsoluteHours, 2.5, 1e-6);
	TestEqual(TEXT("hours crossed"), R.HoursCrossed, 2);
	TestEqual(TEXT("two hour boundaries"), CountType(R, EUWClockBoundaryType::Hour), 2);
	TestEqual(TEXT("no day change"), R.DaysChanged, 0);
	TestEqual(TEXT("first boundary is 01:00"), R.Boundaries.Num() > 0 ? R.Boundaries[0].Hour : -1, 1);
	TestEqual(TEXT("hour"), Clock.GetHour(), 2);
	TestEqual(TEXT("minute"), Clock.GetMinute(), 30);

	// Exactly landing on an hour counts it; starting on one does not count it again.
	R = Clock.Advance(5.f); // to 3.0
	TestEqual(TEXT("landing on 03:00 crosses it"), R.HoursCrossed, 1);
	R = Clock.Advance(1.f); // to 3.1
	TestEqual(TEXT("leaving 03:00 crosses nothing"), R.HoursCrossed, 0);

	Clock.SetTime(1, 23.5f);
	R = Clock.AdvanceGameHours(1.0);
	TestEqual(TEXT("day changed once"), R.DaysChanged, 1);
	TestEqual(TEXT("day boundary reported"), CountType(R, EUWClockBoundaryType::DayChanged), 1);
	TestEqual(TEXT("now day 2"), Clock.GetDay(), 2);
	TestEqual(TEXT("time 00:30"), Clock.GetTimeOfDay(), 0.5, 1e-6);
	TestEqual(TEXT("no cycle end mid-loop"), R.CyclesEnded, 0);

	// Pause and scale.
	Clock.bPaused = true;
	R = Clock.Advance(100.f);
	TestEqual(TEXT("paused clock does not move"), R.GameHoursAdvanced, 0.0, 1e-9);
	Clock.bPaused = false;
	Clock.TimeScale = 3.f;
	const double Before = Clock.AbsoluteHours;
	Clock.Advance(10.f);
	TestEqual(TEXT("time scale 3 triples the step"), Clock.AbsoluteHours - Before, 3.0, 1e-6);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWSchedClockLoop, "UWMechanics.Schedules.Clock.LoopWrapAndHold", UWScheduleLogicTest::TestFlags)
bool FUWSchedClockLoop::RunTest(const FString&)
{
	FUWCycleClock Clock = MakeLoopClock();
	TestTrue(TEXT("set day 3 23:00"), Clock.SetTime(3, 23.f));
	FUWClockAdvanceResult R = Clock.AdvanceGameHours(2.0);
	TestEqual(TEXT("one cycle ended"), R.CyclesEnded, 1);
	TestEqual(TEXT("cycle index bumped"), Clock.CycleIndex, 1);
	TestEqual(TEXT("back on day 1"), Clock.GetDay(), 1);
	TestEqual(TEXT("remainder carried: 01:00"), Clock.GetTimeOfDay(), 1.0, 1e-6);
	TestEqual(TEXT("the wrap is not a day change"), R.DaysChanged, 0);
	TestEqual(TEXT("CycleEnd boundary present"), CountType(R, EUWClockBoundaryType::CycleEnd), 1);
	TestEqual(TEXT("two segments"), R.Segments.Num(), 2);
	if (R.Segments.Num() == 2)
	{
		TestTrue(TEXT("first segment ends at cycle end"), R.Segments[0].bEndsAtCycleEnd);
		TestEqual(TEXT("first segment ends at 72h"), R.Segments[0].ToHours, 72.0, 1e-9);
		TestEqual(TEXT("second segment belongs to cycle 1"), R.Segments[1].Cycle, 1);
	}

	// Hold: stops at the end and refuses to move until reset.
	FUWCycleClock Held = MakeLoopClock();
	Held.EndBehavior = EUWCycleEndBehavior::Hold;
	Held.SetTime(3, 23.f);
	R = Held.AdvanceGameHours(5.0);
	TestTrue(TEXT("held"), Held.bHeldAtCycleEnd);
	TestEqual(TEXT("only the hour up to the end was consumed"), R.GameHoursAdvanced, 1.0, 1e-9);
	TestEqual(TEXT("still day 3"), Held.GetDay(), 3);
	TestEqual(TEXT("cycle index not bumped while holding"), Held.CycleIndex, 0);
	R = Held.Advance(1000.f);
	TestEqual(TEXT("held clock ignores Advance"), R.GameHoursAdvanced, 0.0, 1e-9);
	Held.ResetCycle();
	TestFalse(TEXT("reset releases hold"), Held.bHeldAtCycleEnd);
	TestEqual(TEXT("reset -> day 1"), Held.GetDay(), 1);
	TestEqual(TEXT("reset counts the cycle"), Held.CycleIndex, 1);

	// A huge step stays exact in its counters while capping the boundary list.
	FUWCycleClock Big = MakeLoopClock();
	R = Big.AdvanceGameHours(24000.0); // 1000 days on a 3-day loop
	TestEqual(TEXT("333 cycles"), R.CyclesEnded, 333);
	TestEqual(TEXT("cycle index 333"), Big.CycleIndex, 333);
	TestEqual(TEXT("24000 hours crossed"), R.HoursCrossed, 24000);
	TestEqual(TEXT("day changes = 1000 - 333 wraps"), R.DaysChanged, 667);
	TestEqual(TEXT("lands on day 2"), Big.GetDay(), 2);
	TestEqual(TEXT("at 00:00"), Big.GetTimeOfDay(), 0.0, 1e-6);
	TestTrue(TEXT("boundary list truncated"), R.bBoundariesTruncated);
	TestTrue(TEXT("boundary list capped"), R.Boundaries.Num() <= FUWClockAdvanceResult::MaxReportedBoundaries);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWSchedClockDayStart, "UWMechanics.Schedules.Clock.DayStartHourAndValidation", UWScheduleLogicTest::TestFlags)
bool FUWSchedClockDayStart::RunTest(const FString&)
{
	FUWCycleClock Clock = MakeLoopClock();
	Clock.DayStartHour = 6; // the night belongs to the day before

	TestTrue(TEXT("day 1 02:00 is valid"), Clock.SetTime(1, 2.f));
	TestEqual(TEXT("02:00 on day 1 is 20h into the cycle"), Clock.AbsoluteHours, 20.0, 1e-6);
	TestEqual(TEXT("still day 1"), Clock.GetDay(), 1);
	TestEqual(TEXT("clock reads 02:00"), Clock.GetTimeOfDay(), 2.0, 1e-6);

	Clock.SetTime(1, 5.5f);
	FUWClockAdvanceResult R = Clock.AdvanceGameHours(1.0);
	TestEqual(TEXT("06:00 starts day 2"), Clock.GetDay(), 2);
	TestEqual(TEXT("one day change at 06:00"), R.DaysChanged, 1);
	bool bDayAtSix = false;
	for (const FUWClockBoundary& B : R.Boundaries)
	{
		bDayAtSix |= B.Type == EUWClockBoundaryType::DayChanged && B.Hour == 6 && B.Day == 2;
	}
	TestTrue(TEXT("DayChanged boundary at 06:00 for day 2"), bDayAtSix);

	// Negative controls: out-of-range requests change nothing.
	const double Before = Clock.AbsoluteHours;
	TestFalse(TEXT("day 4 rejected on a 3-day loop"), Clock.SetTime(4, 10.f));
	TestFalse(TEXT("day 0 rejected"), Clock.SetTime(0, 10.f));
	TestFalse(TEXT("hour 24 rejected"), Clock.SetTime(1, 24.f));
	TestFalse(TEXT("negative hour rejected"), Clock.SetTime(1, -0.5f));
	TestEqual(TEXT("rejected calls left time alone"), Clock.AbsoluteHours, Before, 1e-9);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWSchedClockCalendar, "UWMechanics.Schedules.Clock.Calendar", UWScheduleLogicTest::TestFlags)
bool FUWSchedClockCalendar::RunTest(const FString&)
{
	FUWCycleClock Clock;
	Clock.Mode = EUWCycleMode::Calendar;
	Clock.SecondsPerDay = 240.f;
	Clock.DaysPerWeek = 7;
	Clock.DaysPerSeason = 28;
	Clock.SeasonsPerYear = 4;

	TestTrue(TEXT("day 30 accepted in calendar mode"), Clock.SetTime(30, 9.f));
	TestEqual(TEXT("day"), Clock.GetDay(), 30);
	TestEqual(TEXT("weekday (0-based)"), Clock.GetWeekday(), 1);
	TestEqual(TEXT("season 1 (summer)"), Clock.GetSeason(), 1);
	TestEqual(TEXT("day of season"), Clock.GetDayOfSeason(), 2);
	TestEqual(TEXT("year 1"), Clock.GetYear(), 1);
	const FUWScheduleTimeContext Ctx = Clock.MakeTimeContext();
	TestEqual(TEXT("schedule day is weekday+1"), Ctx.ScheduleDay, 2);
	TestEqual(TEXT("previous schedule day"), Ctx.PreviousScheduleDay, 1);

	const FUWClockAdvanceResult R = Clock.AdvanceGameHours(24.0 * 100);
	TestEqual(TEXT("calendar never ends a cycle"), R.CyclesEnded, 0);
	TestEqual(TEXT("100 day changes"), R.DaysChanged, 100);
	TestEqual(TEXT("day 130"), Clock.GetDay(), 130);
	TestEqual(TEXT("year 2 (112 days per year)"), Clock.GetYear(), 2);
	TestEqual(TEXT("cycle index stays 0"), Clock.CycleIndex, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWSchedFlagScopes, "UWMechanics.Schedules.Flags.ScopesAndConditions", UWScheduleLogicTest::TestFlags)
bool FUWSchedFlagScopes::RunTest(const FString&)
{
	FUWWorldFlags Flags;
	int32 Changes = 0;
	Flags.OnChanged.AddLambda([&Changes](FName, int32, int32, EUWFlagScope) { ++Changes; });

	Flags.SetBool(TEXT("MetKafei"), true, EUWFlagScope::Cycle);
	Flags.SetBool(TEXT("SongOfHealing"), true, EUWFlagScope::Permanent);
	Flags.SetInt(TEXT("Rupees"), 50, EUWFlagScope::Cycle);
	TestEqual(TEXT("three changes"), Changes, 3);

	Flags.SetBool(TEXT("MetKafei"), true, EUWFlagScope::Cycle);
	TestEqual(TEXT("same value is silent"), Changes, 3);

	TestEqual(TEXT("AddInt"), Flags.AddInt(TEXT("Rupees"), 25, EUWFlagScope::Cycle), 75);
	TestEqual(TEXT("missing flag reads 0"), Flags.GetInt(TEXT("NeverSet")), 0);

	FUWFlagCondition Rich;
	Rich.Flag = TEXT("Rupees");
	Rich.Compare = EUWFlagCompare::GreaterOrEqual;
	Rich.Value = 75;
	TestTrue(TEXT(">= 75 holds"), Flags.Evaluate(Rich));
	Rich.Value = 76;
	TestFalse(TEXT(">= 76 fails"), Flags.Evaluate(Rich));

	TestTrue(TEXT("required set + forbidden unset"),
		Flags.EvaluateAll({TEXT("MetKafei")}, {TEXT("NeverSet")}, {}));
	TestFalse(TEXT("forbidden flag that IS set fails"),
		Flags.EvaluateAll({}, {TEXT("MetKafei")}, {}));

	Changes = 0;
	const int32 Removed = Flags.ResetScope(EUWFlagScope::Cycle);
	TestEqual(TEXT("two cycle flags removed"), Removed, 2);
	TestEqual(TEXT("two change events for the removed values"), Changes, 2);
	TestFalse(TEXT("cycle flag gone"), Flags.GetBool(TEXT("MetKafei")));
	TestTrue(TEXT("permanent flag survives"), Flags.GetBool(TEXT("SongOfHealing")));

	// Records round-trip, sorted by name.
	Flags.SetInt(TEXT("Alpha"), 3, EUWFlagScope::Cycle);
	const TArray<FUWWorldFlagRecord> Records = Flags.ToRecords();
	TestEqual(TEXT("two records"), Records.Num(), 2);
	TestTrue(TEXT("sorted: Alpha first"), Records.Num() > 0 && Records[0].Name == FName(TEXT("Alpha")));
	FUWWorldFlags Copy;
	int32 CopyChanges = 0;
	Copy.OnChanged.AddLambda([&CopyChanges](FName, int32, int32, EUWFlagScope) { ++CopyChanges; });
	Copy.ApplyRecords(Records);
	TestEqual(TEXT("apply fires per new value"), CopyChanges, 2);
	TestTrue(TEXT("records equal after round trip"), Copy.ToRecords() == Records);
	EUWFlagScope Scope = EUWFlagScope::Cycle;
	TestTrue(TEXT("scope readable"), Copy.GetScope(TEXT("SongOfHealing"), Scope));
	TestTrue(TEXT("scope preserved"), Scope == EUWFlagScope::Permanent);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWSchedEvalBranching, "UWMechanics.Schedules.Evaluator.PriorityFlagsAndOrder", UWScheduleLogicTest::TestFlags)
bool FUWSchedEvalBranching::RunTest(const FString&)
{
	const FUWCycleClock Clock = MakeLoopClock();
	const FGameplayTag Work = UWScheduleTags::Activity_Work;
	const FGameplayTag Wander = UWScheduleTags::Activity_Wander;
	const FGameplayTag Social = UWScheduleTags::Activity_Socialize;

	TArray<FUWScheduleEntry> Entries;
	Entries.Add(MakeEntry(TEXT("Deliver"), 8.f, 18.f, Work));                    // 0: baseline
	FUWScheduleEntry Hide = MakeEntry(TEXT("Hide"), 8.f, 18.f, Wander);           // 1: branch on a flag
	Hide.RequiredFlags.Add(TEXT("MoonFalling"));
	Entries.Add(Hide);
	Entries.Add(MakeEntry(TEXT("Festival"), 10.f, 12.f, Social, 5, 1 << 2));     // 2: day 3 only, high priority
	FUWScheduleEntry Blocked = MakeEntry(TEXT("Blocked"), 8.f, 18.f, Social, 10); // 3: forbidden flag
	Blocked.ForbiddenFlags.Add(TEXT("Injured"));
	FUWFlagCondition Never;
	Never.Flag = TEXT("Injured");
	Never.Compare = EUWFlagCompare::Equal;
	Never.Value = 42;
	Blocked.Conditions.Add(Never);
	Entries.Add(Blocked);

	FUWWorldFlags Flags;
	Flags.SetInt(TEXT("Injured"), 1, EUWFlagScope::Cycle);

	FUWScheduleMatch M = FUWScheduleEvaluator::Evaluate(Entries, At(Clock, 1, 9.f), Flags);
	TestEqual(TEXT("baseline: Deliver"), M.EntryIndex, 0);
	TestEqual(TEXT("one hour into it"), M.HoursSinceStart, 1.0, 1e-6);
	TestEqual(TEXT("nine hours left"), M.HoursRemaining, 9.0, 1e-6);

	Flags.SetBool(TEXT("MoonFalling"), true, EUWFlagScope::Cycle);
	M = FUWScheduleEvaluator::Evaluate(Entries, At(Clock, 1, 9.f), Flags);
	TestEqual(TEXT("flag branch: equal priority, more specific Hide wins"), M.EntryIndex, 1);

	M = FUWScheduleEvaluator::Evaluate(Entries, At(Clock, 3, 11.f), Flags);
	TestEqual(TEXT("day 3 festival outranks by priority"), M.EntryIndex, 2);
	M = FUWScheduleEvaluator::Evaluate(Entries, At(Clock, 2, 11.f), Flags);
	TestEqual(TEXT("festival is day-3 only"), M.EntryIndex, 1);

	// Negative control: the priority-10 entry never wins while its forbidden flag is set.
	TestNotEqual(TEXT("forbidden flag excludes Blocked"), M.EntryIndex, 3);
	Flags.SetInt(TEXT("Injured"), 0, EUWFlagScope::Cycle);
	M = FUWScheduleEvaluator::Evaluate(Entries, At(Clock, 2, 11.f), Flags);
	TestNotEqual(TEXT("condition Injured==42 still excludes it"), M.EntryIndex, 3);
	Entries[3].Conditions.Reset();
	M = FUWScheduleEvaluator::Evaluate(Entries, At(Clock, 2, 11.f), Flags);
	TestEqual(TEXT("with its conditions met, priority 10 wins"), M.EntryIndex, 3);

	// Order breaks exact ties.
	TArray<FUWScheduleEntry> Twins;
	Twins.Add(MakeEntry(TEXT("A"), 0.f, 24.f, Work));
	Twins.Add(MakeEntry(TEXT("B"), 0.f, 24.f, Wander));
	M = FUWScheduleEvaluator::Evaluate(Twins, At(Clock, 1, 3.f), Flags);
	TestEqual(TEXT("tie -> first in list"), M.EntryIndex, 0);

	// Outside every window.
	M = FUWScheduleEvaluator::Evaluate(Entries, At(Clock, 1, 20.f), Flags);
	TestFalse(TEXT("20:00 matches nothing"), M.IsValid());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWSchedEvalMidnight, "UWMechanics.Schedules.Evaluator.MidnightWrap", UWScheduleLogicTest::TestFlags)
bool FUWSchedEvalMidnight::RunTest(const FString&)
{
	FUWCycleClock Clock = MakeLoopClock();
	const FUWWorldFlags Flags;
	TArray<FUWScheduleEntry> Entries;
	Entries.Add(MakeEntry(TEXT("Sleep"), 22.f, 6.f, UWScheduleTags::Activity_Sleep, 0, 1 << 0)); // starts day 1 only

	double Since = 0.0;
	FUWScheduleMatch M = FUWScheduleEvaluator::Evaluate(Entries, At(Clock, 1, 23.f), Flags);
	TestEqual(TEXT("day 1 23:00 sleeping"), M.EntryIndex, 0);
	TestEqual(TEXT("for one hour"), M.HoursSinceStart, 1.0, 1e-6);

	M = FUWScheduleEvaluator::Evaluate(Entries, At(Clock, 2, 3.f), Flags);
	TestEqual(TEXT("day 2 03:00 still in day-1's sleep"), M.EntryIndex, 0);
	TestEqual(TEXT("five hours in"), M.HoursSinceStart, 5.0, 1e-6);
	TestEqual(TEXT("three hours left"), M.HoursRemaining, 3.0, 1e-6);

	M = FUWScheduleEvaluator::Evaluate(Entries, At(Clock, 2, 6.f), Flags);
	TestFalse(TEXT("ends at 06:00 (exclusive)"), M.IsValid());
	M = FUWScheduleEvaluator::Evaluate(Entries, At(Clock, 2, 22.5f), Flags);
	TestFalse(TEXT("day-2 night is not in the mask"), M.IsValid());
	M = FUWScheduleEvaluator::Evaluate(Entries, At(Clock, 1, 3.f), Flags);
	TestFalse(TEXT("day 1 early morning: nothing spills from before the loop"), M.IsValid());

	// Same entry with the day starting at 06:00: the small hours belong to day 1 itself.
	Clock.DayStartHour = 6;
	Entries[0].EndHour = 2.f;
	M = FUWScheduleEvaluator::Evaluate(Entries, At(Clock, 1, 1.f), Flags);
	TestEqual(TEXT("day 1 01:00 (before dawn) sleeping"), M.EntryIndex, 0);
	TestEqual(TEXT("three hours in"), M.HoursSinceStart, 3.0, 1e-6);
	TestTrue(TEXT("window helper agrees"), FUWScheduleEvaluator::IsInWindow(Entries[0], At(Clock, 1, 1.f), Since));
	TestFalse(TEXT("02:00 ends it"), FUWScheduleEvaluator::IsInWindow(Entries[0], At(Clock, 1, 2.f), Since));

	// Equal start and end = all day.
	FUWScheduleEntry AllDay = MakeEntry(TEXT("Guard"), 9.f, 9.f, UWScheduleTags::Activity_Work);
	TestEqual(TEXT("start == end is 24h"), AllDay.GetDurationHours(), 24.0, 1e-9);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWSchedTravelMath, "UWMechanics.Schedules.Evaluator.TravelInterpolation", UWScheduleLogicTest::TestFlags)
bool FUWSchedTravelMath::RunTest(const FString&)
{
	bool bArrived = true;
	FVector P = FUWScheduleEvaluator::InterpolateTravel(FVector::ZeroVector, FVector(10000, 0, 0), 0.5, 5000.0, bArrived);
	TestEqual(TEXT("half an hour at 5000/h"), P.X, 2500.0, 1e-3);
	TestFalse(TEXT("not arrived"), bArrived);
	P = FUWScheduleEvaluator::InterpolateTravel(FVector::ZeroVector, FVector(10000, 0, 0), 3.0, 5000.0, bArrived);
	TestEqual(TEXT("clamped to destination"), P.X, 10000.0, 1e-3);
	TestTrue(TEXT("arrived"), bArrived);
	P = FUWScheduleEvaluator::InterpolateTravel(FVector(0, 0, 0), FVector(300, 400, 0), 0.1, 1000.0, bArrived);
	TestEqual(TEXT("diagonal: 100 of 500 along (3,4,0)"), P.X, 60.0, 1e-3);
	TestEqual(TEXT("diagonal y"), P.Y, 80.0, 1e-3);
	P = FUWScheduleEvaluator::InterpolateTravel(FVector::ZeroVector, FVector(500, 0, 0), 0.0, 0.0, bArrived);
	TestTrue(TEXT("zero speed means instant placement"), bArrived && FMath::IsNearlyEqual(P.X, 500.0));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
