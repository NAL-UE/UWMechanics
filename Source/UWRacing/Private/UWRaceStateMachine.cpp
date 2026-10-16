// Copyright NALWorlds Team. All Rights Reserved.

#include "UWRaceStateMachine.h"

bool FUWRaceStateMachine::BeginCountdown()
{
	if (State != EUWRaceState::Setup)
	{
		return false;
	}
	RaceTime = 0.0f;
	DNFDeadline = -1.0f;
	if (CountdownDuration <= 0.0f)
	{
		CountdownRemaining = 0.0f;
		State = EUWRaceState::Racing;
	}
	else
	{
		CountdownRemaining = CountdownDuration;
		State = EUWRaceState::Countdown;
	}
	return true;
}

bool FUWRaceStateMachine::Tick(float DeltaSeconds)
{
	DeltaSeconds = FMath::Max(DeltaSeconds, 0.0f);
	switch (State)
	{
	case EUWRaceState::Countdown:
		CountdownRemaining -= DeltaSeconds;
		if (CountdownRemaining <= 0.0f)
		{
			RaceTime = -CountdownRemaining;
			CountdownRemaining = 0.0f;
			State = EUWRaceState::Racing;
			return true;
		}
		return false;

	case EUWRaceState::Racing:
		RaceTime += DeltaSeconds;
		return false;

	default:
		return false;
	}
}

void FUWRaceStateMachine::NotifyRacerFinished()
{
	if (State == EUWRaceState::Racing && DNFDeadline < 0.0f && DNFTimeoutAfterFirstFinish > 0.0f)
	{
		DNFDeadline = RaceTime + DNFTimeoutAfterFirstFinish;
	}
}

bool FUWRaceStateMachine::IsDNFDue() const
{
	if (State != EUWRaceState::Racing)
	{
		return false;
	}
	const bool bDeadline = DNFDeadline >= 0.0f && RaceTime >= DNFDeadline;
	const bool bCap = MaxRaceTime > 0.0f && RaceTime >= MaxRaceTime;
	return bDeadline || bCap;
}

bool FUWRaceStateMachine::Finish()
{
	if (State != EUWRaceState::Racing)
	{
		return false;
	}
	State = EUWRaceState::Finished;
	return true;
}

void FUWRaceStateMachine::Reset()
{
	State = EUWRaceState::Setup;
	CountdownRemaining = 0.0f;
	RaceTime = 0.0f;
	DNFDeadline = -1.0f;
}
