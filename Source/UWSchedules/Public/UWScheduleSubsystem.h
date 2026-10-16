// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "UWCycleClock.h"
#include "UWWorldFlags.h"
#include "UWScheduleTypes.h"
#include "UWScheduleSubsystem.generated.h"

class UUWScheduleComponent;
class AUWScheduleAnchor;
class AUWScheduleReplicationInfo;
struct FUWReplicatedClockState;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FUWOnScheduleCycleEvent, int32, CycleIndex);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FUWOnScheduleDayChanged, int32, NewDay);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FUWOnScheduleHourChanged, int32, Day, int32, Hour);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FUWOnScheduleTimedEvent, FName, EventId, const FUWScheduleMessage&, Message);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FUWOnScheduleFlagChanged, FName, Flag, int32, OldValue, int32, NewValue, EUWFlagScope, Scope);

/**
 * The world's clock, memory and timetable runner.
 *
 * Owns one FUWCycleClock and one FUWWorldFlags, the registered schedule components, the
 * anchors they walk to and the timed world events. On the server (or standalone) it advances
 * time, fires events, resets the loop and evaluates NPCs under a per-tick budget; on a client
 * it mirrors the server's clock and flags from AUWScheduleReplicationInfo and only
 * extrapolates time between updates.
 */
UCLASS()
class UWSCHEDULES_API UUWScheduleSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	// ---------------- USubsystem ----------------
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	// ---------------- configuration ----------------

	/** Components evaluated per tick outside of time jumps. Dirty ones go first. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules", meta = (ClampMin = "1"))
	int32 MaxEvaluationsPerTick = 16;

	/** Seconds between clock pushes to clients (discontinuities push immediately). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules", meta = (ClampMin = "0.05"))
	float ClockReplicationInterval = 1.f;

	/** Broadcast UW.Schedule.Event.HourChanged on the message router every game hour. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules")
	bool bBroadcastHourMessages = true;

	/** Replace the clock's configuration (mode, lengths, scale) and state. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Schedules")
	void ConfigureClock(const FUWCycleClock& NewClock);

	const FUWCycleClock& GetClock() const { return Clock; }
	const FUWWorldFlags& GetFlags() const { return Flags; }

	// ---------------- time ----------------

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Schedules")
	int32 GetDay() const { return Clock.GetDay(); }

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Schedules")
	float GetTimeOfDay() const { return static_cast<float>(Clock.GetTimeOfDay()); }

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Schedules")
	int32 GetCycleIndex() const { return Clock.CycleIndex; }

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Schedules")
	bool IsPaused() const { return Clock.bPaused; }

	/** Jump to a moment without firing the events in between; NPCs are placed where their
	 *  schedules put them. Server only. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Schedules")
	bool SetTime(int32 Day, float ClockHour);

	/** Move time FORWARD to (Day, ClockHour) as if it had passed: hour/day boundaries and, when
	 *  bFireSkippedEvents, timed events in between fire; NPCs are caught up. Returns false for a
	 *  moment that is not ahead of now in the current cycle. Server only. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Schedules")
	bool SkipTo(int32 Day, float ClockHour, bool bFireSkippedEvents = true);

	/** Restart the loop: day 1, Cycle flags wiped, events re-armed, NPCs back at their day-1
	 *  places. Server only. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Schedules")
	void ResetCycle();

	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Schedules")
	void Pause();

	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Schedules")
	void Resume();

	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Schedules")
	void SetTimeScale(float NewScale);

	/**
	 * Follow an external clock (an object implementing IUWScheduleTimeSource). Pass null to
	 * return to the internal clock. Returns false for an object that does not implement it.
	 */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Schedules")
	bool SetExternalTimeSource(UObject* Source);

	/** One schedule step; Tick calls it. Public so tests and tools can drive time. */
	void StepSchedule(float DeltaSeconds);

	// ---------------- flags ----------------

	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Schedules")
	void SetFlagInt(FName Flag, int32 Value, EUWFlagScope Scope);

	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Schedules")
	void SetFlagBool(FName Flag, bool bValue, EUWFlagScope Scope) { SetFlagInt(Flag, bValue ? 1 : 0, Scope); }

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Schedules")
	int32 GetFlagInt(FName Flag) const { return Flags.GetInt(Flag); }

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Schedules")
	bool GetFlagBool(FName Flag) const { return Flags.GetBool(Flag); }

	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Schedules")
	bool ClearFlag(FName Flag);

	// ---------------- timed events ----------------

	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Schedules")
	void RegisterTimedEvent(const FUWTimedEvent& Event);

	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Schedules")
	bool UnregisterTimedEvent(FName EventId);

	/** Day 0 asks whether it fired on any day of this cycle. */
	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Schedules")
	bool HasEventFired(FName EventId, int32 Day = 0) const;

	// ---------------- components and anchors ----------------

	void RegisterScheduleComponent(UUWScheduleComponent* Component);
	void UnregisterScheduleComponent(UUWScheduleComponent* Component);
	TArray<UUWScheduleComponent*> GetScheduleComponents() const;

	void RegisterAnchor(AUWScheduleAnchor* Anchor);
	void UnregisterAnchor(AUWScheduleAnchor* Anchor);

	/** Turn a destination into a world position. False when the anchor / tagged actor does
	 *  not exist or the destination is None. */
	bool ResolveDestination(const FUWScheduleDestination& Destination, FVector& OutLocation) const;

	/** Evaluate every registered component right now, ignoring the budget. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Schedules")
	void EvaluateAllNow(bool bCatchUp);

	void EvaluateComponentNow(UUWScheduleComponent* Component, bool bCatchUp);

	/** How many component evaluations the last StepSchedule performed (budget observability). */
	int32 GetLastStepEvaluationCount() const { return LastStepEvaluations; }

	// ---------------- save / load ----------------

	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Schedules")
	FUWScheduleSaveState SaveState() const;

	/** Restore time, flags and fired events, then place every NPC from the restored state. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Schedules")
	void LoadState(const FUWScheduleSaveState& State);

	// ---------------- replication ----------------

	bool IsClientMirror() const;
	void AdoptReplicationInfo(AUWScheduleReplicationInfo* Info);
	void ApplyReplicatedClock(const FUWReplicatedClockState& State);
	void ApplyReplicatedFlags(const TArray<FUWWorldFlagRecord>& Records);
	AUWScheduleReplicationInfo* GetReplicationInfo() const { return ReplicationInfo.Get(); }

	// ---------------- events ----------------

	/** The last day of a loop ran out (both Wrap and Hold). */
	UPROPERTY(BlueprintAssignable, Category = "UW Mechanics|Schedules")
	FUWOnScheduleCycleEvent OnCycleEnded;

	/** The loop restarted (wrap or ResetCycle); Cycle flags are already wiped. */
	UPROPERTY(BlueprintAssignable, Category = "UW Mechanics|Schedules")
	FUWOnScheduleCycleEvent OnCycleReset;

	UPROPERTY(BlueprintAssignable, Category = "UW Mechanics|Schedules")
	FUWOnScheduleDayChanged OnDayChanged;

	UPROPERTY(BlueprintAssignable, Category = "UW Mechanics|Schedules")
	FUWOnScheduleHourChanged OnHourChanged;

	UPROPERTY(BlueprintAssignable, Category = "UW Mechanics|Schedules")
	FUWOnScheduleTimedEvent OnTimedEvent;

	UPROPERTY(BlueprintAssignable, Category = "UW Mechanics|Schedules")
	FUWOnScheduleFlagChanged OnFlagChanged;

	/** Native mirror of OnTimedEvent for C++ listeners and tests. */
	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnTimedEventNative, FName, const FUWScheduleMessage&);
	FOnTimedEventNative OnTimedEventNative;

	DECLARE_MULTICAST_DELEGATE_OneParam(FOnCycleResetNative, int32);
	FOnCycleResetNative OnCycleResetNative;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	void ProcessAdvance(const FUWClockAdvanceResult& Result, bool bFireEvents);
	void FireEventsInSegment(const FUWClockSegment& Segment);
	void FireTimedEvent(const FUWTimedEvent& Event, int32 Day);
	void HandleCycleRestart();
	void SyncFromExternalSource();
	void EvaluateBudgeted();
	void HandleFlagChanged(FName Flag, int32 OldValue, int32 NewValue, EUWFlagScope Scope);
	void MarkAllDirty();
	void Broadcast(const FGameplayTag& Channel, const FUWScheduleMessage& Message) const;
	FUWScheduleMessage MakeMessage(FName EventId) const;
	void PublishToClients(bool bForce);
	double GetServerTimeSeconds() const;
	void CompactComponents();

	UPROPERTY()
	FUWCycleClock Clock;

	UPROPERTY()
	FUWWorldFlags Flags;

	UPROPERTY()
	TArray<FUWTimedEvent> TimedEvents;

	UPROPERTY()
	TArray<FUWFiredEventRecord> FiredEvents;

	TArray<TWeakObjectPtr<UUWScheduleComponent>> Components;
	int32 RoundRobinCursor = 0;
	int32 LastStepEvaluations = 0;

	TMap<FName, TWeakObjectPtr<AUWScheduleAnchor>> Anchors;

	TWeakObjectPtr<UObject> ExternalTimeSource;
	TWeakObjectPtr<AUWScheduleReplicationInfo> ReplicationInfo;

	float SecondsSinceClockPublish = 0.f;
	bool bClockDiscontinuity = true;
	bool bFlagsDirtyForClients = true;

	FDelegateHandle FlagChangedHandle;
	bool bRegisteredLua = false;
};
