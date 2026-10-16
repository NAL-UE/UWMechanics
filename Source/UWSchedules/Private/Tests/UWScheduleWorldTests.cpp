// Copyright NALWorlds Team. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "UWScheduleAnchor.h"
#include "UWScheduleAsset.h"
#include "UWScheduleComponent.h"
#include "UWScheduleLuaExtension.h"
#include "UWScheduleSubsystem.h"
#include "UWScheduleTimeSource.h"
#include "UWSchedulesTags.h"

#include "AIController.h"
#include "Components/SceneComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Dom/JsonObject.h"
#include "GameFramework/DefaultPawn.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace UWScheduleWorldTest
{
	constexpr EAutomationTestFlags TestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter;

	/** A throwaway game world, destroyed on scope exit (TESTING.md §2). */
	struct FTestWorld
	{
		UWorld* World = nullptr;

		FTestWorld()
		{
			World = UWorld::CreateWorld(EWorldType::Game, false, MakeUniqueObjectName(GetTransientPackage(), UWorld::StaticClass(), TEXT("UWScheduleTestWorld")));
			World->InitializeActorsForPlay(FURL());
		}

		~FTestWorld()
		{
			if (World)
			{
				World->DestroyWorld(false);
			}
		}

		UUWScheduleSubsystem* Subsystem() const { return World ? World->GetSubsystem<UUWScheduleSubsystem>() : nullptr; }
	};

	/** 3-day loop, 100 real seconds per game hour, so TravelSpeed 50 cm/s = 5000 cm per game hour. */
	FUWCycleClock MakeClock()
	{
		FUWCycleClock Clock;
		Clock.Mode = EUWCycleMode::Loop;
		Clock.SecondsPerDay = 2400.f;
		Clock.DaysPerCycle = 3;
		return Clock;
	}

	FUWScheduleEntry MakeEntry(float Start, float End, const FGameplayTag& Activity, const FUWScheduleDestination& Dest)
	{
		FUWScheduleEntry E;
		E.StartHour = Start;
		E.EndHour = End;
		E.Activity = Activity;
		E.Destination = Dest;
		return E;
	}

	/** Home 00-08 at the origin, work 08-18 at x=10000, home again 18-24. */
	UUWScheduleAsset* MakeCommuterSchedule()
	{
		UUWScheduleAsset* Asset = NewObject<UUWScheduleAsset>();
		Asset->Entries.Add(MakeEntry(0.f, 8.f, UWScheduleTags::Activity_Sleep, FUWScheduleDestination::MakeLocation(FVector::ZeroVector)));
		Asset->Entries.Add(MakeEntry(8.f, 18.f, UWScheduleTags::Activity_Work, FUWScheduleDestination::MakeLocation(FVector(10000, 0, 0))));
		Asset->Entries.Add(MakeEntry(18.f, 24.f, UWScheduleTags::Activity_Eat, FUWScheduleDestination::MakeLocation(FVector::ZeroVector)));
		return Asset;
	}

	/** A plain actor with a scene root (so it has a location) and a schedule component. */
	UUWScheduleComponent* SpawnNpc(UWorld* World, const FVector& Location, UUWScheduleAsset* Schedule, FName Name = NAME_None)
	{
		FActorSpawnParameters Params;
		Params.Name = Name;
		AActor* Actor = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform(Location), Params);
		USceneComponent* Root = NewObject<USceneComponent>(Actor, TEXT("Root"));
		Actor->SetRootComponent(Root);
		Root->RegisterComponent();
		Actor->SetActorLocation(Location);

		UUWScheduleComponent* Component = NewObject<UUWScheduleComponent>(Actor, TEXT("Schedule"));
		Component->Schedule = Schedule;
		Component->TravelSpeed = 50.f;
		Component->RelevanceDistance = 0.f; // always simulated unless a test says otherwise
		Component->RegisterComponent();
		Actor->DispatchBeginPlay(); // BeginPlay registers the component with the subsystem
		return Component;
	}
}

using namespace UWScheduleWorldTest;

// ----------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWSchedWorldFixture, "UWMechanics.Schedules.World.FixtureAndRegistration", UWScheduleWorldTest::TestFlags)
bool FUWSchedWorldFixture::RunTest(const FString&)
{
	FTestWorld TW;
	UUWScheduleSubsystem* S = TW.Subsystem();
	if (!TestNotNull(TEXT("subsystem exists in a Game world"), S))
	{
		return false;
	}
	UUWScheduleComponent* C = SpawnNpc(TW.World, FVector(123, 456, 0), MakeCommuterSchedule());
	TestEqual(TEXT("actor keeps its spawn location (has a root)"), C->GetOwner()->GetActorLocation().X, 123.0, 1e-3);
	TestTrue(TEXT("authority in a standalone test world"), C->GetOwner()->HasAuthority());
	TestEqual(TEXT("BeginPlay registered the component"), S->GetScheduleComponents().Num(), 1);
	TestEqual(TEXT("home captured at spawn"), C->GetHomeLocation().Y, 456.0, 1e-3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWSchedWorldActivity, "UWMechanics.Schedules.World.ComponentFollowsSchedule", UWScheduleWorldTest::TestFlags)
bool FUWSchedWorldActivity::RunTest(const FString&)
{
	FTestWorld TW;
	UUWScheduleSubsystem* S = TW.Subsystem();
	if (!TestNotNull(TEXT("subsystem"), S))
	{
		return false;
	}
	S->ConfigureClock(MakeClock());

	// An anchor-driven schedule: sleep at the inn, resolved by name.
	FActorSpawnParameters AnchorParams;
	AUWScheduleAnchor* Inn = TW.World->SpawnActor<AUWScheduleAnchor>(AUWScheduleAnchor::StaticClass(), FTransform(FVector(300, 400, 0)), AnchorParams);
	Inn->AnchorName = TEXT("Inn.Bed");
	Inn->DispatchBeginPlay();

	UUWScheduleAsset* Asset = NewObject<UUWScheduleAsset>();
	Asset->Entries.Add(MakeEntry(22.f, 6.f, UWScheduleTags::Activity_Sleep, FUWScheduleDestination::MakeAnchor(TEXT("Inn.Bed"))));
	Asset->Entries.Add(MakeEntry(6.f, 22.f, UWScheduleTags::Activity_Work, FUWScheduleDestination::MakeLocation(FVector(-1000, 0, 0))));
	Asset->DefaultActivity = UWScheduleTags::Activity_Idle;

	UUWScheduleComponent* C = SpawnNpc(TW.World, FVector(5000, 5000, 0), Asset, TEXT("Innkeeper_1"));

	// Observe the effect (the activity) rather than binding the dynamic delegate (TESTING.md §5).
	TestTrue(TEXT("set day 1 23:00"), S->SetTime(1, 23.f));
	TestTrue(TEXT("activity Sleep"), C->GetCurrentActivity() == UWScheduleTags::Activity_Sleep.GetTag());
	const FVector AtInn = C->GetOwner()->GetActorLocation();
	TestEqual(TEXT("placed at the anchor X (catch-up from a jump)"), AtInn.X, 300.0, 1.0);
	TestEqual(TEXT("placed at the anchor Y"), AtInn.Y, 400.0, 1.0);

	// Lua sees the same thing through the actor id.
	FUWScheduleLuaExtension Lua(S);
	FString Out;
	TestTrue(TEXT("lua npc_activity ok"), Lua.CallFunction(TEXT("npc_activity"), {TEXT("Innkeeper_1")}, Out));
	TestEqual(TEXT("lua npc_activity value"), Out, FString(TEXT("UW.Schedule.Activity.Sleep")));
	TestFalse(TEXT("lua npc_activity unknown actor fails"), Lua.CallFunction(TEXT("npc_activity"), {TEXT("Nobody")}, Out));

	// Negative control: an anchor name nobody placed resolves to nothing.
	FVector Unused;
	TestFalse(TEXT("unknown anchor does not resolve"), S->ResolveDestination(FUWScheduleDestination::MakeAnchor(TEXT("Nowhere")), Unused));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWSchedWorldCatchUp, "UWMechanics.Schedules.World.SkipToCatchUp", UWScheduleWorldTest::TestFlags)
bool FUWSchedWorldCatchUp::RunTest(const FString&)
{
	FTestWorld TW;
	UUWScheduleSubsystem* S = TW.Subsystem();
	if (!TestNotNull(TEXT("subsystem"), S))
	{
		return false;
	}
	S->ConfigureClock(MakeClock());
	UUWScheduleComponent* C = SpawnNpc(TW.World, FVector(777, 0, 0), MakeCommuterSchedule());

	TestTrue(TEXT("07:00"), S->SetTime(1, 7.f));
	TestEqual(TEXT("asleep at home"), C->GetOwner()->GetActorLocation().X, 0.0, 1.0);

	// Left at 08:00 at 5000 cm per game hour: by 08:30 he is 2500 cm down the road.
	TestTrue(TEXT("skip to 08:30"), S->SkipTo(1, 8.5f));
	TestTrue(TEXT("activity Work"), C->GetCurrentActivity() == UWScheduleTags::Activity_Work.GetTag());
	TestEqual(TEXT("half an hour of walking"), C->GetOwner()->GetActorLocation().X, 2500.0, 1.0);
	TestTrue(TEXT("still walking (relevant, mid-road)"), C->IsTraveling());

	TestTrue(TEXT("skip to 11:00"), S->SkipTo(1, 11.f));
	TestEqual(TEXT("arrived at work long ago"), C->GetOwner()->GetActorLocation().X, 10000.0, 1.0);

	// Day 2, 08:15: the walk starts from the previous entry's destination (home), not from
	// wherever he last stood.
	TestTrue(TEXT("skip to day 2 08:15"), S->SkipTo(2, 8.25f));
	TestEqual(TEXT("a quarter hour from home"), C->GetOwner()->GetActorLocation().X, 1250.0, 1.0);

	// Negative controls: skipping backwards or out of the loop is refused and moves nothing.
	TestFalse(TEXT("skip backwards refused"), S->SkipTo(1, 9.f));
	TestFalse(TEXT("skip past the cycle refused"), S->SkipTo(4, 1.f));
	TestEqual(TEXT("time unchanged after refusals"), S->GetDay(), 2);
	TestEqual(TEXT("position unchanged after refusals"), C->GetOwner()->GetActorLocation().X, 1250.0, 1.0);

	// Not relevant (no player anywhere) -> placed, not walked, even without a skip.
	C->RelevanceDistance = 100.f;
	TestFalse(TEXT("no players -> not relevant"), C->IsRelevantForSimulation());
	S->SetTime(2, 9.f);
	S->EvaluateComponentNow(C, false);
	TestEqual(TEXT("irrelevant NPC is where it would be"), C->GetOwner()->GetActorLocation().X, 5000.0, 1.0);
	TestFalse(TEXT("and is not simulated"), C->IsTraveling());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWSchedWorldOverride, "UWMechanics.Schedules.World.OverridePushPopResume", UWScheduleWorldTest::TestFlags)
bool FUWSchedWorldOverride::RunTest(const FString&)
{
	FTestWorld TW;
	UUWScheduleSubsystem* S = TW.Subsystem();
	if (!TestNotNull(TEXT("subsystem"), S))
	{
		return false;
	}
	S->ConfigureClock(MakeClock());
	UUWScheduleComponent* C = SpawnNpc(TW.World, FVector::ZeroVector, MakeCommuterSchedule());
	S->SetTime(1, 7.f);
	TestTrue(TEXT("sleeping before the talk"), C->GetCurrentActivity() == UWScheduleTags::Activity_Sleep.GetTag());

	const int32 Talk = C->PushOverride(UWScheduleTags::Override_Conversation, UWScheduleTags::Activity_Socialize);
	TestTrue(TEXT("overridden"), C->IsOverridden());
	TestTrue(TEXT("shows the override activity"), C->GetCurrentActivity() == UWScheduleTags::Activity_Socialize.GetTag());

	// Time moves on during the conversation: the schedule switches entry underneath.
	S->SkipTo(1, 9.f);
	TestTrue(TEXT("still shows Socialize while talking"), C->GetCurrentActivity() == UWScheduleTags::Activity_Socialize.GetTag());
	TestTrue(TEXT("but knows the schedule says Work"), C->GetScheduledActivity() == UWScheduleTags::Activity_Work.GetTag());
	TestEqual(TEXT("entry index tracked under the override"), C->GetCurrentEntryIndex(), 1);
	TestEqual(TEXT("not teleported while overridden"), C->GetOwner()->GetActorLocation().X, 0.0, 1.0);
	TestFalse(TEXT("not walking while overridden"), C->IsTraveling());

	// Nested cutscene; popping the conversation underneath it keeps things suspended.
	const int32 Cut = C->PushOverride(UWScheduleTags::Override_Cutscene, FGameplayTag());
	TestTrue(TEXT("pop the lower override"), C->PopOverride(Talk));
	TestTrue(TEXT("still overridden by the cutscene"), C->IsOverridden());
	TestFalse(TEXT("unknown handle refused"), C->PopOverride(9999));

	TestTrue(TEXT("pop the last override"), C->PopOverride(Cut));
	TestFalse(TEXT("resumed"), C->IsOverridden());
	TestTrue(TEXT("activity back to the schedule"), C->GetCurrentActivity() == UWScheduleTags::Activity_Work.GetTag());
	TestTrue(TEXT("walks on from where the talk left him"), C->IsTraveling());
	TestEqual(TEXT("no teleport on resume"), C->GetOwner()->GetActorLocation().X, 0.0, 1.0);

	C->TickComponent(10.f, LEVELTICK_All, nullptr);
	TestEqual(TEXT("10 s at 50 cm/s"), C->GetOwner()->GetActorLocation().X, 500.0, 1.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWSchedWorldAIFallback, "UWMechanics.Schedules.World.AIControllerWithoutNavFallsBack", UWScheduleWorldTest::TestFlags)
bool FUWSchedWorldAIFallback::RunTest(const FString&)
{
	FTestWorld TW;
	UUWScheduleSubsystem* S = TW.Subsystem();
	if (!TestNotNull(TEXT("subsystem"), S))
	{
		return false;
	}
	S->ConfigureClock(MakeClock());

	ADefaultPawn* Pawn = TW.World->SpawnActor<ADefaultPawn>(ADefaultPawn::StaticClass(), FTransform(FVector::ZeroVector));
	AAIController* AI = TW.World->SpawnActor<AAIController>(AAIController::StaticClass(), FTransform::Identity);
	if (!TestNotNull(TEXT("pawn"), Pawn) || !TestNotNull(TEXT("controller"), AI))
	{
		return false;
	}
	AI->Possess(Pawn);
	TestTrue(TEXT("possessed"), Pawn->GetController() == AI);

	UUWScheduleComponent* C = NewObject<UUWScheduleComponent>(Pawn, TEXT("Schedule"));
	C->Schedule = MakeCommuterSchedule();
	C->TravelSpeed = 50.f;
	C->RelevanceDistance = 0.f;
	C->bCatchUpOnFirstEvaluation = false;
	C->RegisterComponent();
	S->RegisterScheduleComponent(C);

	S->SetTime(1, 9.f);
	// SetTime catches everyone up; then a fresh entry change exercises the move path.
	S->SkipTo(1, 18.5f);
	// The catch-up puts him partway home and asks to keep walking. With no navigation data
	// the AI path request fails and the component must not leave him stranded.
	TestTrue(TEXT("moving"), C->IsTraveling());
	TestFalse(TEXT("not via the AI controller (no navmesh in a test world)"), C->IsUsingAIController());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWSchedWorldEvents, "UWMechanics.Schedules.World.TimedEventsOncePerCycle", UWScheduleWorldTest::TestFlags)
bool FUWSchedWorldEvents::RunTest(const FString&)
{
	FTestWorld TW;
	UUWScheduleSubsystem* S = TW.Subsystem();
	if (!TestNotNull(TEXT("subsystem"), S))
	{
		return false;
	}
	FUWCycleClock Clock = MakeClock();
	Clock.SecondsPerDay = 240.f; // 10 s per game hour
	S->ConfigureClock(Clock);

	FUWTimedEvent Fireworks;
	Fireworks.EventId = TEXT("Fireworks");
	Fireworks.Day = 1;
	Fireworks.Hour = 20.f;
	S->RegisterTimedEvent(Fireworks);

	FUWTimedEvent Gate;
	Gate.EventId = TEXT("GateOpens");
	Gate.Day = 2;
	Gate.Hour = 6.f;
	Gate.RequiredFlags.Add(TEXT("HasKey"));
	S->RegisterTimedEvent(Gate);

	FUWTimedEvent Dawn;
	Dawn.EventId = TEXT("Dawn");
	Dawn.Day = 1;
	Dawn.Hour = 0.f; // the very first instant of the cycle
	S->RegisterTimedEvent(Dawn);

	TMap<FName, int32> Fired;
	S->OnTimedEventNative.AddLambda([&Fired](FName Id, const FUWScheduleMessage&) { Fired.FindOrAdd(Id)++; });
	int32 Resets = 0;
	S->OnCycleResetNative.AddLambda([&Resets](int32) { ++Resets; });

	S->SetFlagBool(TEXT("MetGuard"), true, EUWFlagScope::Cycle);
	S->SetFlagBool(TEXT("Ocarina"), true, EUWFlagScope::Permanent);

	S->StepSchedule(0.5f); // from 00:00: Dawn fires
	TestEqual(TEXT("Dawn fired at the cycle's first instant"), Fired.FindRef(TEXT("Dawn")), 1);

	S->SetTime(1, 19.f);
	S->StepSchedule(15.f); // 19:00 -> 20:30
	TestEqual(TEXT("Fireworks fired once"), Fired.FindRef(TEXT("Fireworks")), 1);
	TestTrue(TEXT("recorded as fired"), S->HasEventFired(TEXT("Fireworks"), 1));

	// Rewind past 20:00 within the cycle: once per cycle means it does not fire again.
	S->SetTime(1, 19.5f);
	S->StepSchedule(10.f);
	TestEqual(TEXT("not re-fired in the same cycle"), Fired.FindRef(TEXT("Fireworks")), 1);

	// Negative control: the gate needs a flag nobody set.
	S->SkipTo(2, 12.f);
	TestEqual(TEXT("GateOpens missed without HasKey"), Fired.FindRef(TEXT("GateOpens")), 0);

	// Run off the end of day 3 -> loop wraps.
	S->SetTime(3, 23.f);
	for (int32 i = 0; i < 4; ++i)
	{
		S->StepSchedule(5.f); // 2 game hours total
	}
	TestEqual(TEXT("one reset"), Resets, 1);
	TestEqual(TEXT("cycle index 1"), S->GetCycleIndex(), 1);
	TestEqual(TEXT("day 1 again"), S->GetDay(), 1);
	TestFalse(TEXT("Cycle flag wiped"), S->GetFlagBool(TEXT("MetGuard")));
	TestTrue(TEXT("Permanent flag kept"), S->GetFlagBool(TEXT("Ocarina")));
	TestFalse(TEXT("fired set cleared"), S->HasEventFired(TEXT("Fireworks")));
	TestEqual(TEXT("Dawn re-fired as the wrap passed 00:00"), Fired.FindRef(TEXT("Dawn")), 2);

	// The new cycle re-arms Fireworks; with the key the gate opens this time.
	S->SetFlagBool(TEXT("HasKey"), true, EUWFlagScope::Permanent);
	S->SkipTo(2, 7.f);
	TestEqual(TEXT("Fireworks fires again in cycle 1"), Fired.FindRef(TEXT("Fireworks")), 2);
	TestEqual(TEXT("GateOpens fired with the key"), Fired.FindRef(TEXT("GateOpens")), 1);

	// ResetCycle ("song of time") behaves like a wrap.
	S->SetFlagBool(TEXT("MetGuard"), true, EUWFlagScope::Cycle);
	S->ResetCycle();
	TestEqual(TEXT("second reset"), Resets, 2);
	TestEqual(TEXT("cycle 2"), S->GetCycleIndex(), 2);
	TestFalse(TEXT("ResetCycle wipes Cycle flags"), S->GetFlagBool(TEXT("MetGuard")));
	S->SkipTo(1, 21.f, /*bFireSkippedEvents*/ false);
	TestEqual(TEXT("skip without events does not fire Fireworks"), Fired.FindRef(TEXT("Fireworks")), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWSchedWorldSaveLoad, "UWMechanics.Schedules.World.SaveLoadRoundTrip", UWScheduleWorldTest::TestFlags)
bool FUWSchedWorldSaveLoad::RunTest(const FString&)
{
	FTestWorld TW;
	UUWScheduleSubsystem* S = TW.Subsystem();
	if (!TestNotNull(TEXT("subsystem"), S))
	{
		return false;
	}
	FUWCycleClock Clock = MakeClock();
	Clock.SecondsPerDay = 240.f;
	S->ConfigureClock(Clock);
	UUWScheduleComponent* C = SpawnNpc(TW.World, FVector::ZeroVector, MakeCommuterSchedule());

	FUWTimedEvent Bell;
	Bell.EventId = TEXT("Bell");
	Bell.Day = 2;
	Bell.Hour = 12.f;
	S->RegisterTimedEvent(Bell);
	int32 Bells = 0;
	S->OnTimedEventNative.AddLambda([&Bells](FName, const FUWScheduleMessage&) { ++Bells; });

	S->ResetCycle(); // cycle 1
	S->SetFlagInt(TEXT("Rupees"), 120, EUWFlagScope::Cycle);
	S->SetFlagBool(TEXT("Mask.Bunny"), true, EUWFlagScope::Permanent);
	S->SkipTo(2, 13.25f);
	S->SetTimeScale(2.f);
	TestEqual(TEXT("bell rang"), Bells, 1);

	const FUWScheduleSaveState Saved = S->SaveState();
	TestEqual(TEXT("saved cycle"), Saved.CycleIndex, 1);
	TestEqual(TEXT("saved hours"), Saved.AbsoluteHours, 24.0 + 13.25, 1e-6);
	TestEqual(TEXT("saved flags"), Saved.Flags.Num(), 2);
	TestEqual(TEXT("saved fired events"), Saved.FiredEvents.Num(), 1);

	// Wreck the state.
	S->ResetCycle();
	S->SetFlagInt(TEXT("Rupees"), 3, EUWFlagScope::Cycle);
	S->SetFlagBool(TEXT("Junk"), true, EUWFlagScope::Permanent);
	S->SetTimeScale(1.f);
	S->SetTime(1, 2.f);

	S->LoadState(Saved);
	TestEqual(TEXT("day restored"), S->GetDay(), 2);
	TestEqual(TEXT("time restored"), S->GetTimeOfDay(), 13.25f, 1e-4f);
	TestEqual(TEXT("cycle restored"), S->GetCycleIndex(), 1);
	TestEqual(TEXT("int flag restored"), S->GetFlagInt(TEXT("Rupees")), 120);
	TestTrue(TEXT("permanent flag restored"), S->GetFlagBool(TEXT("Mask.Bunny")));
	TestFalse(TEXT("flags not in the save are gone"), S->GetFlagBool(TEXT("Junk")));
	TestEqual(TEXT("time scale restored"), S->GetClock().TimeScale, 2.f, 1e-6f);
	TestTrue(TEXT("fired event restored"), S->HasEventFired(TEXT("Bell"), 2));
	TestTrue(TEXT("NPC placed from the restored time"), C->GetCurrentActivity() == UWScheduleTags::Activity_Work.GetTag());
	// 240 s days at scale 2 = 5 real seconds per game hour, so a 50 cm/s walker covers only
	// 250 cm per game hour: 5.25 hours after leaving home at 08:00 he is 1312.5 cm out.
	TestEqual(TEXT("NPC placed on the road from the restored time and scale"), C->GetOwner()->GetActorLocation().X, 50.0 * 5.0 * 5.25, 1.0);
	TestTrue(TEXT("save -> load -> save is identical"),
		S->SaveState().Flags == Saved.Flags && S->SaveState().FiredEvents == Saved.FiredEvents);

	// The restored fired-set keeps the bell from ringing twice when time is replayed.
	S->SetTime(2, 11.5f);
	S->StepSchedule(10.f);
	TestEqual(TEXT("bell does not re-ring after load"), Bells, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWSchedWorldBudget, "UWMechanics.Schedules.World.BudgetedEvaluation", UWScheduleWorldTest::TestFlags)
bool FUWSchedWorldBudget::RunTest(const FString&)
{
	FTestWorld TW;
	UUWScheduleSubsystem* S = TW.Subsystem();
	if (!TestNotNull(TEXT("subsystem"), S))
	{
		return false;
	}
	S->ConfigureClock(MakeClock());
	S->MaxEvaluationsPerTick = 16;
	UUWScheduleAsset* Asset = MakeCommuterSchedule();
	TArray<UUWScheduleComponent*> Npcs;
	for (int32 i = 0; i < 40; ++i)
	{
		Npcs.Add(SpawnNpc(TW.World, FVector(i * 100.0, 0, 0), Asset));
	}
	S->StepSchedule(0.01f);
	TestEqual(TEXT("one tick evaluates exactly the budget"), S->GetLastStepEvaluationCount(), 16);
	int32 StillDirty = 0;
	for (UUWScheduleComponent* C : Npcs)
	{
		StillDirty += C->bScheduleDirty ? 1 : 0;
	}
	TestEqual(TEXT("dirty ones went first: 24 still waiting"), StillDirty, 24);
	S->StepSchedule(0.01f);
	S->StepSchedule(0.01f);
	StillDirty = 0;
	for (UUWScheduleComponent* C : Npcs)
	{
		StillDirty += C->bScheduleDirty ? 1 : 0;
	}
	TestEqual(TEXT("three ticks cover all 40"), StillDirty, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWSchedWorldExternal, "UWMechanics.Schedules.World.ExternalTimeSource", UWScheduleWorldTest::TestFlags)
bool FUWSchedWorldExternal::RunTest(const FString&)
{
	FTestWorld TW;
	UUWScheduleSubsystem* S = TW.Subsystem();
	if (!TestNotNull(TEXT("subsystem"), S))
	{
		return false;
	}
	S->ConfigureClock(MakeClock());
	FUWTimedEvent Market;
	Market.EventId = TEXT("Market");
	Market.Day = 1;
	Market.Hour = 8.f;
	S->RegisterTimedEvent(Market);
	int32 Markets = 0;
	S->OnTimedEventNative.AddLambda([&Markets](FName, const FUWScheduleMessage&) { ++Markets; });

	AddExpectedMessagePlain(TEXT("does not implement IUWScheduleTimeSource"), ELogVerbosity::Warning);
	TestFalse(TEXT("an object without the interface is refused"), S->SetExternalTimeSource(NewObject<UUWScheduleAsset>()));

	UUWManualScheduleTimeSource* Sky = NewObject<UUWManualScheduleTimeSource>();
	Sky->Day = 1;
	Sky->ClockHour = 6.f;
	TestTrue(TEXT("manual source accepted"), S->SetExternalTimeSource(Sky));
	S->StepSchedule(1000.f); // the internal clock would run far; the source pins it
	TestEqual(TEXT("follows the source: 06:00"), S->GetTimeOfDay(), 6.f, 1e-3f);

	Sky->ClockHour = 9.f;
	S->StepSchedule(0.1f);
	TestEqual(TEXT("follows the source: 09:00"), S->GetTimeOfDay(), 9.f, 1e-3f);
	TestEqual(TEXT("events between the samples fire"), Markets, 1);

	// The source starts its next loop: our loop wraps (and resets) with it.
	Sky->Day = 3;
	Sky->ClockHour = 20.f;
	S->StepSchedule(0.1f);
	Sky->Day = 1;
	Sky->ClockHour = 7.f;
	S->StepSchedule(0.1f);
	TestEqual(TEXT("wrapped with the source"), S->GetCycleIndex(), 1);
	TestEqual(TEXT("day 1 07:00"), S->GetTimeOfDay(), 7.f, 1e-3f);

	TestTrue(TEXT("detach"), S->SetExternalTimeSource(nullptr));
	S->StepSchedule(100.f); // 1 game hour at 100 s/hour
	TestEqual(TEXT("internal clock runs again"), S->GetTimeOfDay(), 8.f, 1e-3f);
	TestEqual(TEXT("and fires the 08:00 event of the new cycle"), Markets, 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWSchedWorldLua, "UWMechanics.Schedules.World.LuaSurface", UWScheduleWorldTest::TestFlags)
bool FUWSchedWorldLua::RunTest(const FString&)
{
	FTestWorld TW;
	UUWScheduleSubsystem* S = TW.Subsystem();
	if (!TestNotNull(TEXT("subsystem"), S))
	{
		return false;
	}
	S->ConfigureClock(MakeClock());
	FUWScheduleLuaExtension Lua(S);
	FString Out;

	TestEqual(TEXT("table name"), Lua.GetTableName(), FString(TEXT("schedule")));
	TestTrue(TEXT("reference mentions skip_to"), FString::Join(Lua.GetApiReferenceLines(), TEXT("\n")).Contains(TEXT("uw.schedule.skip_to")));

	TestTrue(TEXT("set_time"), Lua.CallFunction(TEXT("set_time"), {TEXT("2"), TEXT("13:30")}, Out));
	TestEqual(TEXT("day 2"), S->GetDay(), 2);
	TestEqual(TEXT("13:30"), S->GetTimeOfDay(), 13.5f, 1e-4f);
	TestTrue(TEXT("get_time"), Lua.CallFunction(TEXT("get_time"), {}, Out));
	TSharedPtr<FJsonObject> Json;
	TestTrue(TEXT("get_time returns JSON"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Out), Json) && Json.IsValid());
	if (Json.IsValid())
	{
		TestEqual(TEXT("json day"), Json->GetNumberField(TEXT("day")), 2.0, 1e-9);
		TestEqual(TEXT("json hour"), Json->GetNumberField(TEXT("hour")), 13.5, 1e-6);
		TestEqual(TEXT("json mode"), Json->GetStringField(TEXT("mode")), FString(TEXT("Loop")));
	}

	TestTrue(TEXT("set_flag permanent"), Lua.CallFunction(TEXT("set_flag"), {TEXT("Bridge"), TEXT("true"), TEXT("permanent")}, Out));
	TestTrue(TEXT("set_flag int default scope"), Lua.CallFunction(TEXT("set_flag"), {TEXT("Coins"), TEXT("7")}, Out));
	TestTrue(TEXT("get_flag"), Lua.CallFunction(TEXT("get_flag"), {TEXT("Coins")}, Out));
	TestEqual(TEXT("Coins = 7"), Out, FString(TEXT("7")));

	TestTrue(TEXT("skip_to forward"), Lua.CallFunction(TEXT("skip_to"), {TEXT("3"), TEXT("6")}, Out));
	TestTrue(TEXT("reset_cycle"), Lua.CallFunction(TEXT("reset_cycle"), {}, Out));
	TestEqual(TEXT("Coins was a cycle flag"), S->GetFlagInt(TEXT("Coins")), 0);
	TestTrue(TEXT("Bridge was permanent"), S->GetFlagBool(TEXT("Bridge")));

	// Negative controls: bad input is an error message, not a silent default.
	TestFalse(TEXT("skip_to backwards fails"), Lua.CallFunction(TEXT("skip_to"), {TEXT("1"), TEXT("0")}, Out));
	TestTrue(TEXT("with an explanation"), Out.Contains(TEXT("not ahead")));
	TestFalse(TEXT("non-numeric hour fails"), Lua.CallFunction(TEXT("set_time"), {TEXT("1"), TEXT("noon")}, Out));
	TestFalse(TEXT("bad scope fails"), Lua.CallFunction(TEXT("set_flag"), {TEXT("X"), TEXT("1"), TEXT("forever")}, Out));
	TestFalse(TEXT("day outside the loop fails"), Lua.CallFunction(TEXT("set_time"), {TEXT("9"), TEXT("1")}, Out));
	TestEqual(TEXT("flag X was not written"), S->GetFlagInt(TEXT("X")), 0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
