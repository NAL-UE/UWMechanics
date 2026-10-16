// Copyright NALWorlds Team. All Rights Reserved.
//
// Adapted from LockOnTarget (MIT, J1blCblu / Ivan Baktenkov) — see ThirdPartyLicenses/LockOnTarget-J1blCblu-MIT.txt
// and TargetSystem (MIT, Mickael Daniel) — see ThirdPartyLicenses/TargetSystem-mklabs-MIT.txt

#include "UWTargetingTypes.h"

#include "Algo/Sort.h"

FUWTargetView FUWTargetView::Make(const FVector& InOrigin, const FRotator& InRotation, const FVector& InPivot)
{
	FUWTargetView View;
	View.Origin = InOrigin;
	View.Pivot = InPivot;
	const FRotationMatrix Matrix(InRotation);
	View.Forward = Matrix.GetScaledAxis(EAxis::X);
	View.Right = Matrix.GetScaledAxis(EAxis::Y);
	View.Up = Matrix.GetScaledAxis(EAxis::Z);
	return View;
}

// ─────────────────────────────── Scoring ───────────────────────────────

float FUWTargetScoring::GetMaxDistance(const FUWTargetCandidate& Candidate, const FUWTargetScoringParams& Params)
{
	return Candidate.MaxDistanceOverride > 0.f ? Candidate.MaxDistanceOverride : Params.MaxDistance;
}

float FUWTargetScoring::Score(const FUWTargetCandidate& Candidate, const FUWTargetView& View, const FUWTargetScoringParams& Params,
                              EUWTargetRejectReason* OutReason, bool bCheckLineOfSight, float ConeHalfAngleOverride)
{
	auto Reject = [OutReason](EUWTargetRejectReason Reason)
	{
		if (OutReason)
		{
			*OutReason = Reason;
		}
		return -1.f;
	};

	// Cheap state rejections first — the same order as LockOnTarget's primary pass, so the
	// expensive trace (done by the caller) only ever happens for geometric survivors.
	if (!Candidate.bEnabled)
	{
		return Reject(EUWTargetRejectReason::Disabled);
	}
	if (!Candidate.bPassesFilter)
	{
		return Reject(EUWTargetRejectReason::FilteredOut);
	}
	if (!Candidate.bHasCapacity)
	{
		return Reject(EUWTargetRejectReason::AtCapacity);
	}

	const float MaxDistance = GetMaxDistance(Candidate, Params);
	const float Distance = static_cast<float>(FVector::Dist(View.Pivot, Candidate.Location));
	if (Distance > MaxDistance)
	{
		return Reject(EUWTargetRejectReason::OutOfRange);
	}
	if (Distance < Params.MinDistance)
	{
		return Reject(EUWTargetRejectReason::TooClose);
	}

	const FVector ToTarget = Candidate.Location - View.Origin;
	const FVector Direction = ToTarget.GetSafeNormal();
	if (Direction.IsNearlyZero())
	{
		// Standing exactly on the view origin: no meaningful angle, treat as behind.
		return Reject(EUWTargetRejectReason::BehindView);
	}

	const float ConeHalfAngle = ConeHalfAngleOverride > 0.f ? ConeHalfAngleOverride : Params.ViewConeHalfAngle;
	const float Angle = static_cast<float>(FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Direction, View.Forward), -1.0, 1.0))));
	if (Angle > ConeHalfAngle)
	{
		return Reject(EUWTargetRejectReason::OutsideCone);
	}

	if (bCheckLineOfSight && Params.bRequireLineOfSight && !Candidate.bHasLineOfSight)
	{
		return Reject(EUWTargetRejectReason::NoLineOfSight);
	}

	const float WeightSum = Params.DistanceWeight + Params.ViewAngleWeight + Params.PriorityWeight;
	if (OutReason)
	{
		*OutReason = EUWTargetRejectReason::None;
	}
	if (WeightSum <= UE_KINDA_SMALL_NUMBER)
	{
		// No preference expressed: every eligible candidate is equally good; ties decide.
		return 0.f;
	}

	const float Range = FMath::Max(MaxDistance - Params.MinDistance, 1.f);
	const float DistanceFactor = 1.f - FMath::Clamp((Distance - Params.MinDistance) / Range, 0.f, 1.f);
	const float AngleFactor = 1.f - FMath::Clamp(Angle / FMath::Max(ConeHalfAngle, 1.f), 0.f, 1.f);
	const float PriorityFactor = FMath::Clamp(Candidate.Priority, 0.f, 1.f);

	return (Params.DistanceWeight * DistanceFactor
		+ Params.ViewAngleWeight * AngleFactor
		+ Params.PriorityWeight * PriorityFactor) / WeightSum;
}

TArray<int32> FUWTargetScoring::Rank(TConstArrayView<FUWTargetCandidate> Candidates, const FUWTargetView& View, const FUWTargetScoringParams& Params,
                                     bool bCheckLineOfSight, int32 ExcludeId, float ConeHalfAngleOverride)
{
	struct FRanked
	{
		int32 Index;
		float Score;
		float DistanceSq;
		int32 Id;
	};

	TArray<FRanked> Ranked;
	Ranked.Reserve(Candidates.Num());
	for (int32 Index = 0; Index < Candidates.Num(); ++Index)
	{
		const FUWTargetCandidate& Candidate = Candidates[Index];
		if (ExcludeId != INDEX_NONE && Candidate.Id == ExcludeId)
		{
			continue;
		}
		const float CandidateScore = Score(Candidate, View, Params, nullptr, bCheckLineOfSight, ConeHalfAngleOverride);
		if (CandidateScore >= 0.f)
		{
			Ranked.Add({ Index, CandidateScore, static_cast<float>(FVector::DistSquared(View.Pivot, Candidate.Location)), Candidate.Id });
		}
	}

	// A total order, so the result never depends on the sort algorithm's stability.
	Algo::Sort(Ranked, [](const FRanked& A, const FRanked& B)
	{
		if (A.Score != B.Score)
		{
			return A.Score > B.Score;
		}
		if (A.DistanceSq != B.DistanceSq)
		{
			return A.DistanceSq < B.DistanceSq;
		}
		if (A.Id != B.Id)
		{
			return A.Id < B.Id;
		}
		return A.Index < B.Index;
	});

	TArray<int32> Result;
	Result.Reserve(Ranked.Num());
	for (const FRanked& Entry : Ranked)
	{
		Result.Add(Entry.Index);
	}
	return Result;
}

int32 FUWTargetScoring::SelectBest(TConstArrayView<FUWTargetCandidate> Candidates, const FUWTargetView& View, const FUWTargetScoringParams& Params,
                                   int32 ExcludeId)
{
	const TArray<int32> Ranked = Rank(Candidates, View, Params, /*bCheckLineOfSight*/ true, ExcludeId);
	return Ranked.Num() > 0 ? Ranked[0] : INDEX_NONE;
}

bool FUWTargetScoring::ProjectToViewPlane(const FUWTargetView& View, const FVector& WorldLocation, FVector2D& OutPlane)
{
	const FVector Delta = WorldLocation - View.Origin;
	const double Depth = FVector::DotProduct(Delta, View.Forward);
	if (Depth <= UE_KINDA_SMALL_NUMBER)
	{
		return false;
	}
	OutPlane.X = FVector::DotProduct(Delta, View.Right) / Depth;
	OutPlane.Y = FVector::DotProduct(Delta, View.Up) / Depth;
	return true;
}

int32 FUWTargetScoring::SelectSwitch(TConstArrayView<FUWTargetCandidate> Candidates, const FUWTargetView& View, const FUWTargetScoringParams& Params,
                                     const FVector& CurrentLocation, int32 CurrentId, const FVector2D& Direction)
{
	const FVector2D WantedDirection = Direction.GetSafeNormal();
	if (WantedDirection.IsNearlyZero())
	{
		return INDEX_NONE;
	}

	FVector2D CurrentPlane;
	if (!ProjectToViewPlane(View, CurrentLocation, CurrentPlane))
	{
		// The camera has lost the current target behind it; measure from screen centre instead.
		CurrentPlane = FVector2D::ZeroVector;
	}

	const float MaxDeviation = FMath::Max(Params.SwitchMaxDirectionDeviation, 1.f);
	int32 BestIndex = INDEX_NONE;
	float BestCost = TNumericLimits<float>::Max();
	int32 BestId = TNumericLimits<int32>::Max();

	for (int32 Index = 0; Index < Candidates.Num(); ++Index)
	{
		const FUWTargetCandidate& Candidate = Candidates[Index];
		if (CurrentId != INDEX_NONE && Candidate.Id == CurrentId)
		{
			continue;
		}
		if (Score(Candidate, View, Params, nullptr, /*bCheckLineOfSight*/ true, Params.SwitchConeHalfAngle) < 0.f)
		{
			continue;
		}

		FVector2D CandidatePlane;
		if (!ProjectToViewPlane(View, Candidate.Location, CandidatePlane))
		{
			continue;
		}

		const FVector2D Delta = CandidatePlane - CurrentPlane;
		const float ScreenDistance = static_cast<float>(Delta.Size());
		if (ScreenDistance <= UE_KINDA_SMALL_NUMBER)
		{
			// Overlapping on screen: no direction to speak of, so it cannot be "to the left".
			continue;
		}

		const double Cos = FMath::Clamp(FVector2D::DotProduct(Delta / ScreenDistance, WantedDirection), -1.0, 1.0);
		const float Deviation = static_cast<float>(FMath::RadiansToDegrees(FMath::Acos(Cos)));
		if (Deviation > MaxDeviation)
		{
			continue;
		}

		const float Cost = ScreenDistance * (1.f + Params.SwitchDeviationPenalty * (Deviation / MaxDeviation));
		if (Cost < BestCost || (Cost == BestCost && Candidate.Id < BestId))
		{
			BestCost = Cost;
			BestIndex = Index;
			BestId = Candidate.Id;
		}
	}

	return BestIndex;
}

// ─────────────────────────────── Break ───────────────────────────────

EUWTargetUnlockReason FUWLockBreakEvaluator::Evaluate(bool bTargetValid, bool bTargetEnabled, float Distance, float AllowedDistance,
                                                      bool bHasLineOfSight, float LostSightTimeout, float DeltaTime, float& InOutLostSightTime)
{
	if (!bTargetValid)
	{
		return EUWTargetUnlockReason::TargetDestroyed;
	}
	if (!bTargetEnabled)
	{
		return EUWTargetUnlockReason::TargetDisabled;
	}
	if (Distance > AllowedDistance)
	{
		return EUWTargetUnlockReason::OutOfRange;
	}

	if (bHasLineOfSight)
	{
		InOutLostSightTime = 0.f;
		return EUWTargetUnlockReason::None;
	}

	// TargetSystem semantics: a non-positive delay means "no grace period".
	if (LostSightTimeout <= 0.f)
	{
		return EUWTargetUnlockReason::LineOfSightLost;
	}

	InOutLostSightTime += FMath::Max(DeltaTime, 0.f);
	return InOutLostSightTime >= LostSightTimeout ? EUWTargetUnlockReason::LineOfSightLost : EUWTargetUnlockReason::None;
}

// ─────────────────────────────── Switch input ───────────────────────────────

bool FUWSwitchInputGate::Feed(const FUWSwitchInputSettings& Settings, const FVector2D& Input, float DeltaTime, FVector2D& OutDirection)
{
	const float Dt = FMath::Max(DeltaTime, 0.f);
	CooldownRemaining = FMath::Max(CooldownRemaining - Dt, 0.f);

	FVector2D Clean(FMath::Abs(Input.X) > Settings.DeadZone ? Input.X : 0.0,
	                FMath::Abs(Input.Y) > Settings.DeadZone ? Input.Y : 0.0);
	const bool bHasInput = !Clean.IsNearlyZero();

	if (bAwaitingRelease)
	{
		if (bHasInput)
		{
			return false;
		}
		bAwaitingRelease = false;
	}

	if (!bHasInput)
	{
		Buffer = FVector2D::ZeroVector;
		WindowTime = 0.f;
		return false;
	}

	if (CooldownRemaining > 0.f)
	{
		return false;
	}

	WindowTime += Dt;
	if (WindowTime > Settings.BufferWindow)
	{
		// LockOnTarget empties the buffer on a fixed period: input must be a deliberate flick,
		// not a long slow pan of the camera.
		Buffer = FVector2D::ZeroVector;
		WindowTime = Dt;
	}

	Buffer += Clean.ClampAxes(-1.0, 1.0) * Dt;
	if (Buffer.SizeSquared() > FMath::Square(Settings.Threshold))
	{
		OutDirection = Buffer.GetSafeNormal();
		Buffer = FVector2D::ZeroVector;
		WindowTime = 0.f;
		CooldownRemaining = Settings.Cooldown;
		bAwaitingRelease = Settings.bRequireReleaseBetweenSwitches;
		return true;
	}
	return false;
}

void FUWSwitchInputGate::Reset()
{
	Buffer = FVector2D::ZeroVector;
	WindowTime = 0.f;
	CooldownRemaining = 0.f;
	bAwaitingRelease = false;
}

// ─────────────────────────────── Rotation ───────────────────────────────

FRotator FUWLockOnRotationMath::ComputeDesired(const FVector& ViewLocation, const FVector& TargetLocation, float PitchOffset, float PitchMin, float PitchMax)
{
	FRotator Desired = (TargetLocation - ViewLocation).Rotation();
	Desired.Pitch = FMath::ClampAngle(FRotator::NormalizeAxis(Desired.Pitch + PitchOffset), PitchMin, PitchMax);
	Desired.Yaw = FRotator::NormalizeAxis(Desired.Yaw);
	Desired.Roll = 0.0;
	return Desired;
}

float FUWLockOnRotationMath::DistancePitchOffset(float Distance, float Coefficient, float Offset, float PitchMin, float PitchMax)
{
	return FMath::Clamp((Distance * Coefficient + Offset) * -1.f, PitchMin, PitchMax);
}

FRotator FUWLockOnRotationMath::Interp(const FRotator& Current, const FRotator& Desired, float DeltaTime, float Speed, float SleepToleranceDeg)
{
	const double Cos = FMath::Clamp(FVector::DotProduct(Current.Vector(), Desired.Vector()), -1.0, 1.0);
	const float DeltaDeg = static_cast<float>(FMath::RadiansToDegrees(FMath::Acos(Cos)));
	if (DeltaDeg <= SleepToleranceDeg)
	{
		return Current;
	}
	if (Speed <= 0.f)
	{
		return Desired;
	}
	FRotator Result = FMath::RInterpTo(Current, Desired, DeltaTime, Speed);
	Result.Roll = 0.0;
	return Result;
}
