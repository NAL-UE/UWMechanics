// Copyright NALWorlds Team. All Rights Reserved.

#include "UWScheduleReplicationInfo.h"

#include "UWScheduleSubsystem.h"

#include "Engine/World.h"
#include "Net/UnrealNetwork.h"

FUWReplicatedClockState FUWReplicatedClockState::FromClock(const FUWCycleClock& Clock, double InServerTimeSeconds)
{
	FUWReplicatedClockState State;
	State.AbsoluteHours = Clock.AbsoluteHours;
	State.CycleIndex = Clock.CycleIndex;
	State.TimeScale = Clock.TimeScale;
	State.SecondsPerDay = Clock.SecondsPerDay;
	State.DaysPerCycle = Clock.DaysPerCycle;
	State.DayStartHour = Clock.DayStartHour;
	State.Mode = Clock.Mode;
	State.EndBehavior = Clock.EndBehavior;
	State.bPaused = Clock.bPaused;
	State.bHeldAtCycleEnd = Clock.bHeldAtCycleEnd;
	State.ServerTimeSeconds = InServerTimeSeconds;
	return State;
}

void FUWReplicatedClockState::ApplyTo(FUWCycleClock& Clock, double NowServerSeconds) const
{
	Clock.Mode = Mode;
	Clock.EndBehavior = EndBehavior;
	Clock.SecondsPerDay = SecondsPerDay;
	Clock.DaysPerCycle = DaysPerCycle;
	Clock.DayStartHour = DayStartHour;
	Clock.TimeScale = TimeScale;
	Clock.bPaused = bPaused;
	Clock.bHeldAtCycleEnd = bHeldAtCycleEnd;
	Clock.CycleIndex = CycleIndex;

	double Hours = AbsoluteHours;
	if (!bPaused && !bHeldAtCycleEnd && TimeScale > 0.f)
	{
		// The packet is already old by the time it lands; move it forward by the latency so a
		// client's clock reads what the server's reads now, not what it read then.
		const double Latency = FMath::Clamp(NowServerSeconds - ServerTimeSeconds, 0.0, 5.0);
		Hours += Latency * TimeScale * 24.0 / FMath::Max(1.0, static_cast<double>(SecondsPerDay));
	}
	const double CycleLength = Clock.GetCycleLengthHours();
	if (CycleLength > 0.0)
	{
		// Never extrapolate across a wrap: the wrap carries a flag reset only the server knows.
		Hours = FMath::Min(Hours, bHeldAtCycleEnd ? CycleLength : CycleLength - KINDA_SMALL_NUMBER);
	}
	Clock.AbsoluteHours = FMath::Max(0.0, Hours);
}

AUWScheduleReplicationInfo::AUWScheduleReplicationInfo()
{
	bReplicates = true;
	bAlwaysRelevant = true;
	bNetLoadOnClient = false;
	SetNetUpdateFrequency(4.f);
	SetMinNetUpdateFrequency(1.f);
}

void AUWScheduleReplicationInfo::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AUWScheduleReplicationInfo, ClockState);
	DOREPLIFETIME(AUWScheduleReplicationInfo, FlagRecords);
}

void AUWScheduleReplicationInfo::BeginPlay()
{
	Super::BeginPlay();
	if (UWorld* World = GetWorld())
	{
		if (World->GetNetMode() == NM_Client)
		{
			if (UUWScheduleSubsystem* Subsystem = World->GetSubsystem<UUWScheduleSubsystem>())
			{
				Subsystem->AdoptReplicationInfo(this);
			}
		}
	}
}

void AUWScheduleReplicationInfo::ServerPublishClock(const FUWReplicatedClockState& State, bool bForceUpdate)
{
	if (!HasAuthority())
	{
		return;
	}
	ClockState = State;
	if (bForceUpdate)
	{
		ForceNetUpdate();
	}
}

void AUWScheduleReplicationInfo::ServerPublishFlags(const TArray<FUWWorldFlagRecord>& Records)
{
	if (!HasAuthority() || Records == FlagRecords)
	{
		return;
	}
	FlagRecords = Records;
	ForceNetUpdate();
}

void AUWScheduleReplicationInfo::OnRep_ClockState()
{
	if (UWorld* World = GetWorld())
	{
		if (UUWScheduleSubsystem* Subsystem = World->GetSubsystem<UUWScheduleSubsystem>())
		{
			Subsystem->ApplyReplicatedClock(ClockState);
		}
	}
}

void AUWScheduleReplicationInfo::OnRep_FlagRecords()
{
	if (UWorld* World = GetWorld())
	{
		if (UUWScheduleSubsystem* Subsystem = World->GetSubsystem<UUWScheduleSubsystem>())
		{
			Subsystem->ApplyReplicatedFlags(FlagRecords);
		}
	}
}
