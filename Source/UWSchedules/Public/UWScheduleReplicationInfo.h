// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Info.h"
#include "UWCycleClock.h"
#include "UWWorldFlags.h"
#include "UWScheduleReplicationInfo.generated.h"

/** The clock as the server last saw it, stamped with server world time for extrapolation. */
USTRUCT(BlueprintType)
struct UWSCHEDULES_API FUWReplicatedClockState
{
	GENERATED_BODY()

	UPROPERTY()
	double AbsoluteHours = 0.0;

	UPROPERTY()
	int32 CycleIndex = 0;

	UPROPERTY()
	float TimeScale = 1.f;

	UPROPERTY()
	float SecondsPerDay = 1440.f;

	UPROPERTY()
	int32 DaysPerCycle = 3;

	UPROPERTY()
	int32 DayStartHour = 0;

	UPROPERTY()
	EUWCycleMode Mode = EUWCycleMode::Loop;

	UPROPERTY()
	EUWCycleEndBehavior EndBehavior = EUWCycleEndBehavior::Wrap;

	UPROPERTY()
	bool bPaused = false;

	UPROPERTY()
	bool bHeldAtCycleEnd = false;

	/** Server world time (AGameStateBase::GetServerWorldTimeSeconds) when sampled. */
	UPROPERTY()
	double ServerTimeSeconds = 0.0;

	static FUWReplicatedClockState FromClock(const FUWCycleClock& Clock, double InServerTimeSeconds);

	/** Write into a client clock, extrapolated to NowServerSeconds. Calendar fields the
	 *  server does not send are left as configured locally. */
	void ApplyTo(FUWCycleClock& Clock, double NowServerSeconds) const;
};

/**
 * Carries the schedule clock and world flags to clients. Spawned by the server's
 * UUWScheduleSubsystem in networked games; a client's subsystem adopts it when it arrives.
 *
 * Kept deliberately coarse: the clock is sent a few times a second at most (clients
 * extrapolate between updates), flags only when they change. NPC activities replicate on
 * their own components.
 */
UCLASS(NotPlaceable, Transient)
class UWSCHEDULES_API AUWScheduleReplicationInfo : public AInfo
{
	GENERATED_BODY()

public:
	AUWScheduleReplicationInfo();

	/** Server only. */
	void ServerPublishClock(const FUWReplicatedClockState& State, bool bForceUpdate);
	void ServerPublishFlags(const TArray<FUWWorldFlagRecord>& Records);

	const FUWReplicatedClockState& GetClockState() const { return ClockState; }
	const TArray<FUWWorldFlagRecord>& GetFlagRecords() const { return FlagRecords; }

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;

	UFUNCTION()
	void OnRep_ClockState();

	UFUNCTION()
	void OnRep_FlagRecords();

private:
	UPROPERTY(ReplicatedUsing = OnRep_ClockState)
	FUWReplicatedClockState ClockState;

	UPROPERTY(ReplicatedUsing = OnRep_FlagRecords)
	TArray<FUWWorldFlagRecord> FlagRecords;
};
