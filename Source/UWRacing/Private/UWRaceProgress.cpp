// Copyright NALWorlds Team. All Rights Reserved.

#include "UWRaceProgress.h"

// ---------------------------------------------------------------------------------------------
// FUWRaceGateSet
// ---------------------------------------------------------------------------------------------

FUWRaceGateSet FUWRaceGateSet::MakeEvenlySpaced(float Length, int32 NumCheckpoints, bool bClosed, float HalfWidth)
{
	FUWRaceGateSet Set;
	Set.TrackLength = FMath::Max(Length, 0.0f);
	Set.bClosedLoop = bClosed;
	Set.DefaultHalfWidth = HalfWidth;

	const int32 Count = FMath::Max(NumCheckpoints, 2);
	const float Spacing = Set.TrackLength / Count;
	const int32 GateCount = bClosed ? Count : Count + 1;
	for (int32 i = 0; i < GateCount; ++i)
	{
		Set.Distances.Add(i * Spacing);
	}
	if (!bClosed)
	{
		// Exactly L: accumulated float spacing would otherwise leave the finish a hair short
		// of a racer that stops right at the end of the spline.
		Set.Distances.Last() = Set.TrackLength;
	}
	return Set;
}

bool FUWRaceGateSet::IsValid() const
{
	if (Num() < 2 || TrackLength <= KINDA_SMALL_NUMBER || !FMath::IsNearlyZero(Distances[0]))
	{
		return false;
	}
	for (int32 i = 1; i < Num(); ++i)
	{
		if (Distances[i] <= Distances[i - 1])
		{
			return false;
		}
	}
	return bClosedLoop ? Distances.Last() < TrackLength : Distances.Last() <= TrackLength + KINDA_SMALL_NUMBER;
}

float FUWRaceGateSet::GetHalfWidth(int32 Gate) const
{
	return HalfWidths.IsValidIndex(Gate) && HalfWidths[Gate] > 0.0f ? HalfWidths[Gate] : DefaultHalfWidth;
}

float FUWRaceGateSet::SegmentLengthAfter(int32 Gate) const
{
	if (!Distances.IsValidIndex(Gate))
	{
		return 0.0f;
	}
	if (Gate + 1 < Num())
	{
		return Distances[Gate + 1] - Distances[Gate];
	}
	return bClosedLoop ? TrackLength - Distances[Gate] : 0.0f;
}

float FUWRaceGateSet::WrapForward(float Raw) const
{
	if (!bClosedLoop || TrackLength <= KINDA_SMALL_NUMBER)
	{
		return Raw;
	}
	float Wrapped = FMath::Fmod(Raw, TrackLength);
	if (Wrapped < 0.0f)
	{
		Wrapped += TrackLength;
	}
	return Wrapped;
}

// ---------------------------------------------------------------------------------------------
// FUWLapTracker
// ---------------------------------------------------------------------------------------------

void FUWLapTracker::Reset()
{
	LapsCompleted = 0;
	LastGate = 0;
	GatesPassed = 0;
	CurrentDistance = 0.0f;
	bHasDistance = false;
}

void FUWLapTracker::SetDistanceNoCount(float Distance)
{
	CurrentDistance = Distance;
	bHasDistance = true;
}

int32 FUWLapTracker::GetNextGate(const FUWRaceGateSet& Gates) const
{
	if (Gates.Num() == 0)
	{
		return INDEX_NONE;
	}
	if (!Gates.bClosedLoop && LastGate >= Gates.Num() - 1)
	{
		return INDEX_NONE;
	}
	return (LastGate + 1) % Gates.Num();
}

int32 FUWLapTracker::Update(const FUWRaceGateSet& Gates, float NewDistance, float LateralOffset, TArray<FUWLapEvent>* OutEvents)
{
	if (!bHasDistance || !Gates.IsValid())
	{
		SetDistanceNoCount(NewDistance);
		return 0;
	}

	const float L = Gates.TrackLength;
	float Delta = NewDistance - CurrentDistance;
	if (Gates.bClosedLoop)
	{
		// Shortest signed way round: a step from L-5 to 3 is +8, not -(L-8).
		Delta = Gates.WrapForward(Delta + 0.5f * L) - 0.5f * L;
	}

	const float Start = CurrentDistance;
	CurrentDistance = NewDistance;

	if (Delta <= 0.0f || Delta > MaxStepDistance)
	{
		return 0;
	}

	int32 Accepted = 0;
	// More than one gate in a step only happens with a very coarse sample rate, but when it
	// does every gate still has to be taken in order - hence a loop over the NEXT gate only.
	for (int32 Guard = 0; Guard < Gates.Num(); ++Guard)
	{
		const int32 Next = GetNextGate(Gates);
		if (Next == INDEX_NONE)
		{
			break;
		}

		const float Rel = Gates.bClosedLoop
			? Gates.WrapForward(Gates.Distances[Next] - Start)
			: Gates.Distances[Next] - Start;

		// Rel == 0 means the previous sample sat exactly on the gate, and that sample's own
		// update already had Rel == its Delta and took the gate - so it is not a new crossing.
		const bool bCrossed = Rel > 0.0f && Rel <= Delta;
		if (!bCrossed)
		{
			break;
		}
		if (FMath::Abs(LateralOffset) > Gates.GetHalfWidth(Next))
		{
			// Went round the gate, not through it.
			break;
		}

		LastGate = Next;
		++GatesPassed;
		++Accepted;

		const bool bLap = Next == Gates.FinishGate();
		if (bLap)
		{
			++LapsCompleted;
		}
		if (OutEvents)
		{
			FUWLapEvent& Event = OutEvents->AddDefaulted_GetRef();
			Event.Type = bLap ? EUWLapEventType::LapCompleted : EUWLapEventType::CheckpointPassed;
			Event.Gate = Next;
			Event.LapsCompleted = LapsCompleted;
			Event.StepFraction = FMath::Clamp(Rel / Delta, 0.0f, 1.0f);
		}
	}
	return Accepted;
}

float FUWLapTracker::GetDistanceSinceLastGate(const FUWRaceGateSet& Gates) const
{
	if (!Gates.Distances.IsValidIndex(LastGate))
	{
		return 0.0f;
	}
	const float Segment = Gates.SegmentLengthAfter(LastGate);
	const float Raw = CurrentDistance - Gates.Distances[LastGate];

	if (!Gates.bClosedLoop)
	{
		return FMath::Min(Raw, Segment);
	}

	const float L = Gates.TrackLength;
	const float Forward = Gates.WrapForward(Raw);
	// Split the part of the loop that is NOT the current segment halfway: the near half is
	// "beyond the next gate" (clamped), the far half is "behind the last gate" (negative).
	const float Slack = 0.5f * (L - Segment);
	if (Forward <= Segment + Slack)
	{
		return FMath::Min(Forward, Segment);
	}
	return Forward - L;
}

float FUWLapTracker::GetRaceDistance(const FUWRaceGateSet& Gates) const
{
	if (!Gates.Distances.IsValidIndex(LastGate))
	{
		return 0.0f;
	}
	const float LapBase = Gates.bClosedLoop ? LapsCompleted * Gates.TrackLength : 0.0f;
	return LapBase + Gates.Distances[LastGate] + GetDistanceSinceLastGate(Gates);
}

// ---------------------------------------------------------------------------------------------
// FUWWrongWayDetector
// ---------------------------------------------------------------------------------------------

bool FUWWrongWayDetector::Update(float Alignment, float Speed, float DeltaSeconds)
{
	const bool bWas = bWrongWay;
	if (Speed >= MinSpeed)
	{
		if (Alignment < -Threshold)
		{
			Timer += DeltaSeconds;
			if (Timer >= HoldTime)
			{
				bWrongWay = true;
			}
		}
		else if (Alignment > Threshold)
		{
			Timer = 0.0f;
			bWrongWay = false;
		}
	}
	return bWas != bWrongWay;
}

// ---------------------------------------------------------------------------------------------
// Ranking
// ---------------------------------------------------------------------------------------------

namespace UWRaceRanking
{
	bool IsAhead(const FUWRankInput& A, const FUWRankInput& B)
	{
		// Tier: finished (0) < racing (1) < DNF (2).
		const int32 TierA = A.bFinished ? 0 : (A.bDNF ? 2 : 1);
		const int32 TierB = B.bFinished ? 0 : (B.bDNF ? 2 : 1);
		if (TierA != TierB)
		{
			return TierA < TierB;
		}
		if (TierA == 0 && A.FinishTime != B.FinishTime)
		{
			return A.FinishTime < B.FinishTime;
		}
		if (TierA != 0)
		{
			if (A.GatesPassed != B.GatesPassed)
			{
				return A.GatesPassed > B.GatesPassed;
			}
			if (A.DistanceSinceGate != B.DistanceSinceGate)
			{
				return A.DistanceSinceGate > B.DistanceSinceGate;
			}
		}
		return A.Id < B.Id;
	}

	TArray<int32> ComputeOrder(const TArray<FUWRankInput>& Inputs)
	{
		TArray<int32> Order;
		Order.Reserve(Inputs.Num());
		for (int32 i = 0; i < Inputs.Num(); ++i)
		{
			Order.Add(i);
		}
		// IsAhead is a strict total order (Id breaks every tie), so the unstable sort cannot
		// reorder equal elements between frames.
		Order.Sort([&Inputs](int32 L, int32 R) { return IsAhead(Inputs[L], Inputs[R]); });
		return Order;
	}
}
