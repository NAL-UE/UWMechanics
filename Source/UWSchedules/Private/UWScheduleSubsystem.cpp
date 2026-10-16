// Copyright NALWorlds Team. All Rights Reserved.

#include "UWScheduleSubsystem.h"

#include "UWScheduleAnchor.h"
#include "UWScheduleComponent.h"
#include "UWScheduleLuaExtension.h"
#include "UWScheduleReplicationInfo.h"
#include "UWScheduleTimeSource.h"
#include "UWSchedulesTags.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/GameplayMessageSubsystem.h"

DEFINE_LOG_CATEGORY_STATIC(LogUWSchedules, Log, All);

// ============================================================================
// Lifecycle
// ============================================================================

void UUWScheduleSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	FlagChangedHandle = Flags.OnChanged.AddUObject(this, &UUWScheduleSubsystem::HandleFlagChanged);

	// One process-wide uw.schedule table for however many game worlds exist (PIE with
	// several clients makes several); it resolves the world at call time.
	UWScheduleLua::AddRef();
	bRegisteredLua = true;
}

void UUWScheduleSubsystem::Deinitialize()
{
	Flags.OnChanged.Remove(FlagChangedHandle);
	if (bRegisteredLua)
	{
		UWScheduleLua::Release();
		bRegisteredLua = false;
	}
	Components.Reset();
	Anchors.Reset();
	Super::Deinitialize();
}

bool UUWScheduleSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UUWScheduleSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	const ENetMode NetMode = InWorld.GetNetMode();
	if (NetMode == NM_DedicatedServer || NetMode == NM_ListenServer)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Params.ObjectFlags |= RF_Transient;
		ReplicationInfo = InWorld.SpawnActor<AUWScheduleReplicationInfo>(Params);
		PublishToClients(true);
	}
}

TStatId UUWScheduleSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UUWScheduleSubsystem, STATGROUP_Tickables);
}

void UUWScheduleSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	StepSchedule(DeltaTime);
}

bool UUWScheduleSubsystem::IsClientMirror() const
{
	const UWorld* World = GetWorld();
	return World != nullptr && World->GetNetMode() == NM_Client;
}

// ============================================================================
// Stepping
// ============================================================================

void UUWScheduleSubsystem::StepSchedule(float DeltaSeconds)
{
	LastStepEvaluations = 0;

	if (IsClientMirror())
	{
		// Extrapolate between server updates. Boundaries still drive the local hour/day
		// delegates (HUD clocks), but events, flag resets and NPC decisions stay the server's.
		const FUWClockAdvanceResult Result = Clock.Advance(DeltaSeconds);
		if (Result.CyclesEnded > 0)
		{
			// Never run into the next loop ahead of the server: its wrap carries a flag reset
			// only the server performs. Wait just short of the end for the authoritative state.
			Clock.CycleIndex -= Clock.bHeldAtCycleEnd ? 0 : Result.CyclesEnded;
			Clock.bHeldAtCycleEnd = false;
			Clock.AbsoluteHours = Clock.GetCycleLengthHours() - KINDA_SMALL_NUMBER;
		}
		for (const FUWClockBoundary& Boundary : Result.Boundaries)
		{
			if (Boundary.Type == EUWClockBoundaryType::Hour)
			{
				OnHourChanged.Broadcast(Boundary.Day, Boundary.Hour);
			}
			else if (Boundary.Type == EUWClockBoundaryType::DayChanged)
			{
				OnDayChanged.Broadcast(Boundary.Day);
			}
		}
		return;
	}

	if (ExternalTimeSource.IsValid())
	{
		SyncFromExternalSource();
	}
	else
	{
		const FUWClockAdvanceResult Result = Clock.Advance(DeltaSeconds);
		ProcessAdvance(Result, true);
	}

	EvaluateBudgeted();

	SecondsSinceClockPublish += DeltaSeconds;
	PublishToClients(false);
}

void UUWScheduleSubsystem::ProcessAdvance(const FUWClockAdvanceResult& Result, bool bFireEvents)
{
	if (Result.Segments.Num() == 0)
	{
		return;
	}

	int32 BoundaryCursor = 0;
	for (const FUWClockSegment& Segment : Result.Segments)
	{
		// Boundaries of this segment's cycle, in order, before the events at the same hours:
		// a listener that hears "06:00" and then "the 06:00 event" sees the world as it reads.
		while (BoundaryCursor < Result.Boundaries.Num() && Result.Boundaries[BoundaryCursor].Cycle <= Segment.Cycle)
		{
			const FUWClockBoundary& Boundary = Result.Boundaries[BoundaryCursor++];
			FUWScheduleMessage Message = MakeMessage(NAME_None);
			Message.Cycle = Boundary.Cycle;
			Message.Day = Boundary.Day;
			Message.Hour = static_cast<float>(Boundary.Hour);
			switch (Boundary.Type)
			{
			case EUWClockBoundaryType::Hour:
				OnHourChanged.Broadcast(Boundary.Day, Boundary.Hour);
				if (bBroadcastHourMessages)
				{
					Broadcast(UWScheduleTags::Event_HourChanged, Message);
				}
				break;
			case EUWClockBoundaryType::DayChanged:
				if (Clock.Mode == EUWCycleMode::Calendar)
				{
					// Calendar events are keyed by absolute day; yesterday's keys can never
					// match again, so keeping them would only grow the list forever.
					FiredEvents.RemoveAll([Day = Boundary.Day](const FUWFiredEventRecord& R) { return R.Day != 0 && R.Day < Day; });
				}
				OnDayChanged.Broadcast(Boundary.Day);
				Broadcast(UWScheduleTags::Event_DayChanged, Message);
				break;
			case EUWClockBoundaryType::CycleEnd:
				break;
			}
		}

		if (bFireEvents)
		{
			FireEventsInSegment(Segment);
		}

		if (Segment.bEndsAtCycleEnd)
		{
			OnCycleEnded.Broadcast(Segment.Cycle);
			if (!Clock.bHeldAtCycleEnd)
			{
				// The clock already wrapped itself; the world catches up with it here.
				HandleCycleRestart();
			}
			else
			{
				bClockDiscontinuity = true;
			}
		}
	}
}

void UUWScheduleSubsystem::FireEventsInSegment(const FUWClockSegment& Segment)
{
	struct FPending
	{
		double At;
		int32 EventIndex;
		int32 Day;
	};
	TArray<FPending> Pending;

	const bool bLoop = Clock.Mode == EUWCycleMode::Loop;
	const int32 FirstDay = Clock.DayAt(Segment.FromHours);
	const int32 LastDay = FMath::Max(FirstDay, FMath::FloorToInt32(Segment.ToHours / 24.0) + 1);

	for (int32 Index = 0; Index < TimedEvents.Num(); ++Index)
	{
		const FUWTimedEvent& Event = TimedEvents[Index];
		int32 DayFrom = Event.Day;
		int32 DayTo = Event.Day;
		if (Event.Day <= 0)
		{
			DayFrom = FirstDay;
			DayTo = bLoop ? FMath::Min(LastDay, Clock.SafeDaysPerCycle()) : LastDay;
		}
		for (int32 Day = DayFrom; Day <= DayTo; ++Day)
		{
			if (bLoop && Day > Clock.SafeDaysPerCycle())
			{
				break;
			}
			const double At = Clock.ToAbsoluteHours(Day, Event.Hour);
			// Inclusive at both ends: the fired-set makes double delivery impossible, and an
			// event pinned to the very first instant of a cycle (hour 0 of day 1) has no
			// earlier moment to be crossed from.
			if (At < Segment.FromHours || At > Segment.ToHours)
			{
				continue;
			}
			const int32 Key = Event.Day <= 0 ? Day : Event.Day;
			if (FiredEvents.Contains(FUWFiredEventRecord{Event.EventId, Key}))
			{
				continue;
			}
			Pending.Add({At, Index, Key});
		}
	}

	Pending.StableSort([](const FPending& A, const FPending& B) { return A.At < B.At; });
	for (const FPending& Entry : Pending)
	{
		if (!TimedEvents.IsValidIndex(Entry.EventIndex))
		{
			continue;
		}
		// Copy: a listener may register or remove events while being notified.
		const FUWTimedEvent Event = TimedEvents[Entry.EventIndex];
		// Conditions are judged at the moment the event's time comes. Failing them is a miss
		// for this cycle, not a postponement - the carnival does not wait for the hero.
		if (!Flags.EvaluateAll(Event.RequiredFlags, Event.ForbiddenFlags, Event.Conditions))
		{
			continue;
		}
		FiredEvents.Add(FUWFiredEventRecord{Event.EventId, Entry.Day});
		FireTimedEvent(Event, Entry.Day);
	}
}

void UUWScheduleSubsystem::FireTimedEvent(const FUWTimedEvent& Event, int32 Day)
{
	FUWScheduleMessage Message = MakeMessage(Event.EventId);
	Message.Day = Day;
	Message.Hour = Event.Hour;

	OnTimedEventNative.Broadcast(Event.EventId, Message);
	OnTimedEvent.Broadcast(Event.EventId, Message);
	Broadcast(Event.Channel.IsValid() ? Event.Channel : UWScheduleTags::Event_Timed.GetTag(), Message);
}

void UUWScheduleSubsystem::HandleCycleRestart()
{
	Flags.ResetScope(EUWFlagScope::Cycle);
	FiredEvents.Reset();
	bClockDiscontinuity = true;

	OnCycleResetNative.Broadcast(Clock.CycleIndex);
	OnCycleReset.Broadcast(Clock.CycleIndex);
	Broadcast(UWScheduleTags::Event_CycleReset, MakeMessage(NAME_None));

	// Everyone goes back to where day 1 finds them; nobody walks home across the reset.
	EvaluateAllNow(true);
}

void UUWScheduleSubsystem::SyncFromExternalSource()
{
	UObject* Source = ExternalTimeSource.Get();
	if (!Source || !Source->GetClass()->ImplementsInterface(UUWScheduleTimeSource::StaticClass()))
	{
		ExternalTimeSource.Reset();
		return;
	}

	const int32 Day = IUWScheduleTimeSource::Execute_GetScheduleDay(Source);
	const float Hour = FMath::Clamp(IUWScheduleTimeSource::Execute_GetScheduleClockHour(Source), 0.f, 23.9999f);
	if (Day < 1)
	{
		return;
	}

	const bool bLoop = Clock.Mode == EUWCycleMode::Loop;
	const int32 TargetDay = bLoop ? FMath::Min(Day, Clock.SafeDaysPerCycle()) : Day;
	const double Target = Clock.ToAbsoluteHours(TargetDay, Hour);
	const double Now = Clock.AbsoluteHours;

	if (Target > Now)
	{
		const double Delta = Target - Now;
		ProcessAdvance(Clock.AdvanceGameHours(Delta), true);
		if (Delta > 1.0)
		{
			EvaluateAllNow(true);
		}
	}
	else if (Target < Now)
	{
		if (bLoop && Clock.EndBehavior == EUWCycleEndBehavior::Wrap && TargetDay < Clock.GetDay())
		{
			// The source started its next loop: run to the end of ours and on into the new one,
			// so the wrap (and its flag reset) happens exactly as if we had kept time ourselves.
			ProcessAdvance(Clock.AdvanceGameHours(Clock.GetCycleLengthHours() - Now + Target), true);
			EvaluateAllNow(true);
		}
		else if (Now - Target > 1.0 / 60.0)
		{
			// Rewound within the day (or a calendar reload): adopt it without replaying anything.
			Clock.SetTime(TargetDay, Hour);
			bClockDiscontinuity = true;
			EvaluateAllNow(true);
		}
	}
}

// ============================================================================
// Time API
// ============================================================================

void UUWScheduleSubsystem::ConfigureClock(const FUWCycleClock& NewClock)
{
	Clock = NewClock;
	bClockDiscontinuity = true;
	MarkAllDirty();
}

bool UUWScheduleSubsystem::SetTime(int32 Day, float ClockHour)
{
	if (IsClientMirror() || !Clock.SetTime(Day, ClockHour))
	{
		return false;
	}
	bClockDiscontinuity = true;
	EvaluateAllNow(true);
	return true;
}

bool UUWScheduleSubsystem::SkipTo(int32 Day, float ClockHour, bool bFireSkippedEvents)
{
	if (IsClientMirror() || Day < 1 || ClockHour < 0.f || ClockHour >= 24.f)
	{
		return false;
	}
	if (Clock.Mode == EUWCycleMode::Loop && Day > Clock.SafeDaysPerCycle())
	{
		return false;
	}
	const double Target = Clock.ToAbsoluteHours(Day, ClockHour);
	if (Target <= Clock.AbsoluteHours || Clock.bHeldAtCycleEnd)
	{
		return false;
	}

	ProcessAdvance(Clock.AdvanceGameHours(Target - Clock.AbsoluteHours), bFireSkippedEvents);
	bClockDiscontinuity = true;
	EvaluateAllNow(true);
	return true;
}

void UUWScheduleSubsystem::ResetCycle()
{
	if (IsClientMirror())
	{
		return;
	}
	Clock.ResetCycle();
	HandleCycleRestart();
}

void UUWScheduleSubsystem::Pause()
{
	Clock.bPaused = true;
	bClockDiscontinuity = true;
}

void UUWScheduleSubsystem::Resume()
{
	Clock.bPaused = false;
	bClockDiscontinuity = true;
}

void UUWScheduleSubsystem::SetTimeScale(float NewScale)
{
	Clock.TimeScale = FMath::Max(0.f, NewScale);
	bClockDiscontinuity = true;
}

bool UUWScheduleSubsystem::SetExternalTimeSource(UObject* Source)
{
	if (Source == nullptr)
	{
		ExternalTimeSource.Reset();
		return true;
	}
	if (!Source->GetClass()->ImplementsInterface(UUWScheduleTimeSource::StaticClass()))
	{
		UE_LOG(LogUWSchedules, Warning, TEXT("SetExternalTimeSource: %s does not implement IUWScheduleTimeSource."), *GetNameSafe(Source));
		return false;
	}
	ExternalTimeSource = Source;
	return true;
}

// ============================================================================
// Flags
// ============================================================================

void UUWScheduleSubsystem::SetFlagInt(FName Flag, int32 Value, EUWFlagScope Scope)
{
	if (IsClientMirror())
	{
		return;
	}
	Flags.SetInt(Flag, Value, Scope);
	// A scope change with an unchanged value fires no OnChanged but still has to reach clients.
	bFlagsDirtyForClients = true;
}

bool UUWScheduleSubsystem::ClearFlag(FName Flag)
{
	if (IsClientMirror())
	{
		return false;
	}
	bFlagsDirtyForClients = true;
	return Flags.Clear(Flag);
}

void UUWScheduleSubsystem::HandleFlagChanged(FName Flag, int32 OldValue, int32 NewValue, EUWFlagScope Scope)
{
	bFlagsDirtyForClients = true;
	// A flag can flip any entry of any schedule; re-evaluate everyone soon, not instantly,
	// so a script setting twenty flags in a row costs one pass rather than twenty.
	MarkAllDirty();
	OnFlagChanged.Broadcast(Flag, OldValue, NewValue, Scope);
}

// ============================================================================
// Timed events
// ============================================================================

void UUWScheduleSubsystem::RegisterTimedEvent(const FUWTimedEvent& Event)
{
	if (Event.EventId.IsNone())
	{
		UE_LOG(LogUWSchedules, Warning, TEXT("RegisterTimedEvent: an event needs an EventId."));
		return;
	}
	for (FUWTimedEvent& Existing : TimedEvents)
	{
		if (Existing.EventId == Event.EventId)
		{
			Existing = Event;
			return;
		}
	}
	TimedEvents.Add(Event);
}

bool UUWScheduleSubsystem::UnregisterTimedEvent(FName EventId)
{
	return TimedEvents.RemoveAll([EventId](const FUWTimedEvent& E) { return E.EventId == EventId; }) > 0;
}

bool UUWScheduleSubsystem::HasEventFired(FName EventId, int32 Day) const
{
	for (const FUWFiredEventRecord& Record : FiredEvents)
	{
		if (Record.EventId == EventId && (Day <= 0 || Record.Day == Day))
		{
			return true;
		}
	}
	return false;
}

// ============================================================================
// Components and anchors
// ============================================================================

void UUWScheduleSubsystem::RegisterScheduleComponent(UUWScheduleComponent* Component)
{
	if (Component && !Components.Contains(Component))
	{
		Component->bScheduleDirty = true;
		Components.Add(Component);
	}
}

void UUWScheduleSubsystem::UnregisterScheduleComponent(UUWScheduleComponent* Component)
{
	Components.Remove(Component);
}

TArray<UUWScheduleComponent*> UUWScheduleSubsystem::GetScheduleComponents() const
{
	TArray<UUWScheduleComponent*> Result;
	for (const TWeakObjectPtr<UUWScheduleComponent>& Weak : Components)
	{
		if (UUWScheduleComponent* C = Weak.Get())
		{
			Result.Add(C);
		}
	}
	return Result;
}

void UUWScheduleSubsystem::RegisterAnchor(AUWScheduleAnchor* Anchor)
{
	if (Anchor && !Anchor->AnchorName.IsNone())
	{
		Anchors.Add(Anchor->AnchorName, Anchor);
	}
}

void UUWScheduleSubsystem::UnregisterAnchor(AUWScheduleAnchor* Anchor)
{
	if (!Anchor)
	{
		return;
	}
	const TWeakObjectPtr<AUWScheduleAnchor>* Found = Anchors.Find(Anchor->AnchorName);
	if (Found && Found->Get() == Anchor)
	{
		Anchors.Remove(Anchor->AnchorName);
	}
}

bool UUWScheduleSubsystem::ResolveDestination(const FUWScheduleDestination& Destination, FVector& OutLocation) const
{
	UWorld* World = GetWorld();
	switch (Destination.Kind)
	{
	case EUWScheduleDestinationKind::Location:
		OutLocation = Destination.Location;
		return true;

	case EUWScheduleDestinationKind::Anchor:
	{
		if (Destination.Name.IsNone())
		{
			return false;
		}
		if (const TWeakObjectPtr<AUWScheduleAnchor>* Found = Anchors.Find(Destination.Name))
		{
			if (const AUWScheduleAnchor* Anchor = Found->Get())
			{
				OutLocation = Anchor->GetStandLocation();
				return true;
			}
		}
		// Anchors register in BeginPlay; one evaluated before that (or spawned by a tool that
		// never begins play) is still findable, just more slowly.
		if (World)
		{
			for (TActorIterator<AUWScheduleAnchor> It(World); It; ++It)
			{
				if (It->AnchorName == Destination.Name)
				{
					OutLocation = It->GetStandLocation();
					return true;
				}
			}
		}
		return false;
	}

	case EUWScheduleDestinationKind::ActorTag:
		if (World && !Destination.Name.IsNone())
		{
			for (TActorIterator<AActor> It(World); It; ++It)
			{
				if (It->ActorHasTag(Destination.Name))
				{
					OutLocation = It->GetActorLocation();
					return true;
				}
			}
		}
		return false;

	case EUWScheduleDestinationKind::None:
	default:
		return false;
	}
}

void UUWScheduleSubsystem::MarkAllDirty()
{
	for (const TWeakObjectPtr<UUWScheduleComponent>& Weak : Components)
	{
		if (UUWScheduleComponent* C = Weak.Get())
		{
			C->bScheduleDirty = true;
		}
	}
}

void UUWScheduleSubsystem::CompactComponents()
{
	Components.RemoveAll([](const TWeakObjectPtr<UUWScheduleComponent>& Weak) { return !Weak.IsValid(); });
	if (RoundRobinCursor >= Components.Num())
	{
		RoundRobinCursor = 0;
	}
}

void UUWScheduleSubsystem::EvaluateComponentNow(UUWScheduleComponent* Component, bool bCatchUp)
{
	if (Component && !IsClientMirror())
	{
		Component->EvaluateSchedule(Clock, Flags, bCatchUp);
		Component->bScheduleDirty = false;
	}
}

void UUWScheduleSubsystem::EvaluateAllNow(bool bCatchUp)
{
	CompactComponents();
	// Copy: evaluation broadcasts OnActivityChanged, and a listener may register/unregister.
	const TArray<TWeakObjectPtr<UUWScheduleComponent>> Snapshot = Components;
	for (const TWeakObjectPtr<UUWScheduleComponent>& Weak : Snapshot)
	{
		EvaluateComponentNow(Weak.Get(), bCatchUp);
	}
}

void UUWScheduleSubsystem::EvaluateBudgeted()
{
	CompactComponents();
	const int32 Count = Components.Num();
	if (Count == 0)
	{
		return;
	}
	int32 Budget = FMath::Max(1, MaxEvaluationsPerTick);
	const TArray<TWeakObjectPtr<UUWScheduleComponent>> Snapshot = Components;

	// Dirty components first: they have a known reason to change.
	for (const TWeakObjectPtr<UUWScheduleComponent>& Weak : Snapshot)
	{
		if (Budget <= 0)
		{
			break;
		}
		UUWScheduleComponent* C = Weak.Get();
		if (C && C->bScheduleDirty)
		{
			EvaluateComponentNow(C, false);
			++LastStepEvaluations;
			--Budget;
		}
	}

	// Then round-robin, so time-driven entry changes are noticed within Count / budget ticks.
	for (int32 Visited = 0; Visited < Count && Budget > 0; ++Visited)
	{
		RoundRobinCursor = (RoundRobinCursor + 1) % Count;
		if (UUWScheduleComponent* C = Snapshot[RoundRobinCursor].Get())
		{
			EvaluateComponentNow(C, false);
			++LastStepEvaluations;
			--Budget;
		}
	}
}

// ============================================================================
// Save / load
// ============================================================================

FUWScheduleSaveState UUWScheduleSubsystem::SaveState() const
{
	FUWScheduleSaveState State;
	State.AbsoluteHours = Clock.AbsoluteHours;
	State.CycleIndex = Clock.CycleIndex;
	State.TimeScale = Clock.TimeScale;
	State.bPaused = Clock.bPaused;
	State.bHeldAtCycleEnd = Clock.bHeldAtCycleEnd;
	State.Flags = Flags.ToRecords();
	State.FiredEvents = FiredEvents;
	return State;
}

void UUWScheduleSubsystem::LoadState(const FUWScheduleSaveState& State)
{
	if (IsClientMirror())
	{
		return;
	}
	const double CycleLength = Clock.GetCycleLengthHours();
	Clock.AbsoluteHours = CycleLength > 0.0 ? FMath::Clamp(State.AbsoluteHours, 0.0, CycleLength) : FMath::Max(0.0, State.AbsoluteHours);
	Clock.CycleIndex = State.CycleIndex;
	Clock.TimeScale = State.TimeScale;
	Clock.bPaused = State.bPaused;
	Clock.bHeldAtCycleEnd = State.bHeldAtCycleEnd;
	Flags.ApplyRecords(State.Flags);
	FiredEvents = State.FiredEvents;
	bClockDiscontinuity = true;
	bFlagsDirtyForClients = true;
	EvaluateAllNow(true);
}

// ============================================================================
// Replication
// ============================================================================

double UUWScheduleSubsystem::GetServerTimeSeconds() const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return 0.0;
	}
	if (const AGameStateBase* GameState = World->GetGameState())
	{
		return GameState->GetServerWorldTimeSeconds();
	}
	return World->GetTimeSeconds();
}

void UUWScheduleSubsystem::PublishToClients(bool bForce)
{
	AUWScheduleReplicationInfo* Info = ReplicationInfo.Get();
	if (!Info)
	{
		return;
	}
	if (bForce || bClockDiscontinuity || SecondsSinceClockPublish >= ClockReplicationInterval)
	{
		Info->ServerPublishClock(FUWReplicatedClockState::FromClock(Clock, GetServerTimeSeconds()), bForce || bClockDiscontinuity);
		SecondsSinceClockPublish = 0.f;
		bClockDiscontinuity = false;
	}
	if (bForce || bFlagsDirtyForClients)
	{
		Info->ServerPublishFlags(Flags.ToRecords());
		bFlagsDirtyForClients = false;
	}
}

void UUWScheduleSubsystem::AdoptReplicationInfo(AUWScheduleReplicationInfo* Info)
{
	if (!Info || !IsClientMirror())
	{
		return;
	}
	ReplicationInfo = Info;
	ApplyReplicatedClock(Info->GetClockState());
	ApplyReplicatedFlags(Info->GetFlagRecords());
}

void UUWScheduleSubsystem::ApplyReplicatedClock(const FUWReplicatedClockState& State)
{
	const int32 OldCycle = Clock.CycleIndex;
	State.ApplyTo(Clock, GetServerTimeSeconds());
	if (Clock.CycleIndex != OldCycle)
	{
		OnCycleResetNative.Broadcast(Clock.CycleIndex);
		OnCycleReset.Broadcast(Clock.CycleIndex);
	}
}

void UUWScheduleSubsystem::ApplyReplicatedFlags(const TArray<FUWWorldFlagRecord>& Records)
{
	// ApplyRecords fires OnChanged per difference, so client-side listeners hear flag changes
	// exactly as server-side ones do.
	Flags.ApplyRecords(Records);
}

// ============================================================================
// Messages
// ============================================================================

FUWScheduleMessage UUWScheduleSubsystem::MakeMessage(FName EventId) const
{
	FUWScheduleMessage Message;
	Message.EventId = EventId;
	Message.Cycle = Clock.CycleIndex;
	Message.Day = Clock.GetDay();
	Message.Hour = static_cast<float>(Clock.GetTimeOfDay());
	return Message;
}

void UUWScheduleSubsystem::Broadcast(const FGameplayTag& Channel, const FUWScheduleMessage& Message) const
{
	UWorld* World = GetWorld();
	// The router lives on the game instance; a world without one (tests, tools) simply has
	// no message listeners, and the native/dynamic delegates still fired.
	if (!Channel.IsValid() || World == nullptr || World->GetGameInstance() == nullptr)
	{
		return;
	}
	if (UGameplayMessageSubsystem::HasInstance(World))
	{
		UGameplayMessageSubsystem::Get(World).BroadcastMessage(Channel, Message);
	}
}
