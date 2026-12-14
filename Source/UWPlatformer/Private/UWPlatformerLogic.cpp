// Copyright NALWorlds Team. All Rights Reserved.

#include "UWPlatformerLogic.h"

#include "Engine/HitResult.h"
#include "UWPlatformerTypes.h"

namespace UWPlatformerLogicPrivate
{
	FVector LogicHorizontal(const FVector& V)
	{
		return FVector(V.X, V.Y, 0.0);
	}

	/** Floating-point slack for "within the window": a press exactly Window ago must count. */
	constexpr double TimeEpsilon = 1.0e-6;
}

using namespace UWPlatformerLogicPrivate;

// ---------------------------------------------------------------------------------------------
// Settings
// ---------------------------------------------------------------------------------------------

void FUWPlatformerSettings::Sanitize()
{
	GravityScaleMultiplier = FMath::Max(0.01f, GravityScaleMultiplier);
	AirControl = FMath::Max(0.f, AirControl);
	JumpVelocity = FMath::Max(0.f, JumpVelocity);
	CoyoteTime = FMath::Max(0.f, CoyoteTime);
	JumpBufferTime = FMath::Max(0.f, JumpBufferTime);
	JumpCutFactor = FMath::Clamp(JumpCutFactor, 0.f, 1.f);
	MinJumpHoldTime = FMath::Max(0.f, MinJumpHoldTime);
	ApexVelocityThreshold = FMath::Max(0.f, ApexVelocityThreshold);
	ApexGravityMultiplier = FMath::Max(0.f, ApexGravityMultiplier);
	FallGravityMultiplier = FMath::Max(0.f, FallGravityMultiplier);
	MaxFallSpeed = FMath::Max(0.f, MaxFallSpeed);
	FastFallGravityMultiplier = FMath::Max(0.f, FastFallGravityMultiplier);
	FastFallMaxSpeed = FMath::Max(0.f, FastFallMaxSpeed);
	JumpChainWindow = FMath::Max(0.f, JumpChainWindow);
	JumpChainMinGroundSpeed = FMath::Max(0.f, JumpChainMinGroundSpeed);
	if (JumpChainVelocities.Num() == 0)
	{
		JumpChainVelocities.Add(JumpVelocity);
	}
	for (float& V : JumpChainVelocities)
	{
		V = FMath::Max(0.f, V);
	}
	MaxAirJumps = FMath::Max(0, MaxAirJumps);
	AirJumpVelocity = FMath::Max(0.f, AirJumpVelocity);
	WallKickWindow = FMath::Max(0.f, WallKickWindow);
	WallKickUpVelocity = FMath::Max(0.f, WallKickUpVelocity);
	WallKickMinAwaySpeed = FMath::Max(0.f, WallKickMinAwaySpeed);
	WallKickMinHorizontalSpeed = FMath::Max(0.f, WallKickMinHorizontalSpeed);
	WallKickMinIncomingSpeed = FMath::Max(0.f, WallKickMinIncomingSpeed);
	WallKickLockout = FMath::Max(0.f, WallKickLockout);
	WallSlideMaxFallSpeed = FMath::Max(0.f, WallSlideMaxFallSpeed);
	WallProbeDistance = FMath::Max(0.f, WallProbeDistance);
	WallMaxNormalZ = FMath::Clamp(WallMaxNormalZ, 0.f, 1.f);
	LedgeReach = FMath::Max(0.f, LedgeReach);
	if (LedgeMaxHeightAboveCenter < LedgeMinHeightAboveCenter)
	{
		Swap(LedgeMaxHeightAboveCenter, LedgeMinHeightAboveCenter);
	}
	LedgeMaxSlopeAngle = FMath::Clamp(LedgeMaxSlopeAngle, 0.f, 89.f);
	LedgeHangOffsetBelowTop = FMath::Max(0.f, LedgeHangOffsetBelowTop);
	LedgeWallGap = FMath::Max(0.f, LedgeWallGap);
	LedgeClimbInset = FMath::Max(0.f, LedgeClimbInset);
	LedgeClimbDuration = FMath::Max(0.01f, LedgeClimbDuration);
	LedgeRegrabCooldown = FMath::Max(0.f, LedgeRegrabCooldown);
	GroundPoundHangTime = FMath::Max(0.f, GroundPoundHangTime);
	GroundPoundSpeed = FMath::Max(0.f, GroundPoundSpeed);
	LongJumpMinGroundSpeed = FMath::Max(0.f, LongJumpMinGroundSpeed);
	LongJumpHorizontalSpeed = FMath::Max(0.f, LongJumpHorizontalSpeed);
	LongJumpVelocity = FMath::Max(0.f, LongJumpVelocity);
	CornerCorrectionMaxNudge = FMath::Max(0.f, CornerCorrectionMaxNudge);
}

float FUWPlatformerSettings::GetGroundJumpVelocity(int32 Stage) const
{
	if (!bJumpChain || JumpChainVelocities.Num() == 0)
	{
		return JumpVelocity;
	}
	return JumpChainVelocities[FMath::Clamp(Stage, 0, JumpChainVelocities.Num() - 1)];
}

// ---------------------------------------------------------------------------------------------
// Timers
// ---------------------------------------------------------------------------------------------

bool FUWJumpBuffer::IsBuffered(double Now, float Window) const
{
	return bPending && Now >= PressTime - TimeEpsilon && (Now - PressTime) <= Window + TimeEpsilon;
}

bool FUWJumpBuffer::Consume(double Now, float Window)
{
	if (!IsBuffered(Now, Window))
	{
		// A stale press is dropped too: it must never fire long after the player forgot it.
		if (bPending && (Now - PressTime) > Window + TimeEpsilon)
		{
			bPending = false;
		}
		return false;
	}
	bPending = false;
	return true;
}

void FUWCoyoteTimer::OnLeftGround(double Now, bool bLeftByJump)
{
	LeftGroundTime = Now;
	bArmed = !bLeftByJump;
}

bool FUWCoyoteTimer::CanJump(double Now, float Window) const
{
	return bArmed && (Now - LeftGroundTime) <= Window + TimeEpsilon;
}

int32 FUWJumpChain::GetNextStage(double Now, float GroundSpeed, float Window, float MinSpeed, int32 NumStages) const
{
	if (NumStages <= 1 || LastStage == INDEX_NONE || !bLandedSinceJump)
	{
		return 0;
	}
	if ((Now - LandTime) > Window + TimeEpsilon || GroundSpeed < MinSpeed)
	{
		return 0;
	}
	// The last stage does not loop into itself: after a triple jump the next one is a single again.
	return (LastStage + 1 < NumStages) ? LastStage + 1 : 0;
}

void FUWVariableJump::OnJump(double Now, bool bButtonHeld)
{
	JumpTime = Now;
	bActive = true;
	bHeld = bButtonHeld;
}

bool FUWVariableJump::ConsumeCut(double Now, float MinHold, float VerticalSpeed)
{
	if (!bActive)
	{
		return false;
	}
	if (VerticalSpeed <= 0.f)
	{
		bActive = false;
		return false;
	}
	if (bHeld || (Now - JumpTime) < MinHold - TimeEpsilon)
	{
		return false;
	}
	bActive = false;
	return true;
}

// ---------------------------------------------------------------------------------------------
// Wall kick
// ---------------------------------------------------------------------------------------------

void FUWWallKickWindow::UpdateContact(bool bContact, const FVector& InNormal, const FVector& Velocity, double Now)
{
	if (bContact)
	{
		const FVector NewNormal = LogicHorizontal(InNormal).GetSafeNormal();
		// A new contact (or a different wall) records the incoming velocity; staying on the same wall
		// keeps the original, since the movement component zeroes the into-wall part after the first hit.
		const bool bNewWall = !bInContact || FVector::DotProduct(NewNormal, Normal) < 0.9;
		if (bNewWall)
		{
			ContactVelocity = Velocity;
		}
		Normal = NewNormal;
		LastContactTime = Now;
		bInContact = true;
		bHasContact = true;
	}
	else
	{
		bInContact = false;
	}
}

float FUWWallKickWindow::GetIncomingSpeed() const
{
	return FMath::Max(0.f, static_cast<float>(-FVector::DotProduct(LogicHorizontal(ContactVelocity), Normal)));
}

bool FUWWallKickWindow::CanKick(double Now, float Window, float Lockout, float MinIncomingSpeed) const
{
	if (!bHasContact)
	{
		return false;
	}
	if (!bInContact && (Now - LastContactTime) > Window + TimeEpsilon)
	{
		return false;
	}
	if ((Now - LastKickTime) < Lockout - TimeEpsilon && FVector::DotProduct(LastKickNormal, Normal) > 0.9)
	{
		return false;
	}
	return GetIncomingSpeed() + 1.0e-3f >= MinIncomingSpeed;
}

void FUWWallKickWindow::OnKick(double Now)
{
	LastKickTime = Now;
	LastKickNormal = Normal;
	// The kick consumes this contact; touching the wall again (or another wall) re-arms it.
	bHasContact = false;
	bInContact = false;
}

void FUWWallKickWindow::Reset()
{
	bHasContact = false;
	bInContact = false;
	LastKickTime = -1.0e9;
	LastKickNormal = FVector::ZeroVector;
}

FVector FUWWallKickWindow::ComputeKickVelocity(const FVector& InVelocity, const FVector& WallNormal, float UpVelocity,
	float MinAwaySpeed, float MinHorizontalSpeed)
{
	const FVector N = LogicHorizontal(WallNormal).GetSafeNormal();
	FVector H = LogicHorizontal(InVelocity);
	if (N.IsNearlyZero())
	{
		return FVector(H.X, H.Y, UpVelocity);
	}

	// Mirror: the into-wall component comes back out, the along-wall component is kept.
	H = H - 2.0 * FVector::DotProduct(H, N) * N;

	const double Away = FVector::DotProduct(H, N);
	if (Away < MinAwaySpeed)
	{
		H += (MinAwaySpeed - Away) * N;
	}

	const double Speed = H.Size();
	if (Speed < MinHorizontalSpeed && Speed > UE_KINDA_SMALL_NUMBER)
	{
		H *= MinHorizontalSpeed / Speed;
	}
	else if (Speed <= UE_KINDA_SMALL_NUMBER)
	{
		H = N * MinHorizontalSpeed;
	}
	return FVector(H.X, H.Y, UpVelocity);
}

// ---------------------------------------------------------------------------------------------
// Ledge geometry
// ---------------------------------------------------------------------------------------------

namespace UWPlatformerLogicPrivate
{
	/** Wall trace height below the lowest ledge: the wall must exist just under the top we accept. */
	constexpr float WallTraceBelowMin = 10.f;
	/** Margin above the highest ledge for the top trace start. */
	constexpr float TopTraceAboveMax = 10.f;
	/** Standing clearance above the ledge top for the climb location. */
	constexpr float ClimbLift = 2.f;

	FVector FlatForward(const FVector& Forward)
	{
		const FVector F = LogicHorizontal(Forward).GetSafeNormal();
		return F.IsNearlyZero() ? FVector::ForwardVector : F;
	}
}

void FUWLedgeGeometry::GetWallTrace(const FUWLedgeProbeParams& Params, FVector& OutStart, FVector& OutEnd)
{
	const FVector F = FlatForward(Params.Forward);
	OutStart = Params.CapsuleCenter + FVector(0.0, 0.0, Params.MinHeightAboveCenter - WallTraceBelowMin);
	OutEnd = OutStart + F * (Params.CapsuleRadius + Params.Reach);
}

float FUWLedgeGeometry::GetTopTraceInset(const FUWLedgeProbeParams& Params)
{
	return FMath::Max(5.f, Params.CapsuleRadius * 0.5f);
}

void FUWLedgeGeometry::GetTopTrace(const FUWLedgeProbeParams& Params, const FHitResult& WallHit, FVector& OutStart, FVector& OutEnd)
{
	FVector N = LogicHorizontal(WallHit.ImpactNormal).GetSafeNormal();
	if (N.IsNearlyZero())
	{
		N = -FlatForward(Params.Forward);
	}
	const FVector Inside = LogicHorizontal(WallHit.ImpactPoint) - N * GetTopTraceInset(Params);
	OutStart = FVector(Inside.X, Inside.Y, Params.CapsuleCenter.Z + Params.MaxHeightAboveCenter + TopTraceAboveMax);
	OutEnd = FVector(Inside.X, Inside.Y, Params.CapsuleCenter.Z + Params.MinHeightAboveCenter - WallTraceBelowMin);
}

bool FUWLedgeGeometry::Evaluate(const FUWLedgeProbeParams& Params, const FHitResult& WallHit, const FHitResult& TopHit,
	FUWLedgeResult& OutResult, FString* OutFailReason)
{
	auto Fail = [OutFailReason](const TCHAR* Reason)
	{
		if (OutFailReason)
		{
			*OutFailReason = Reason;
		}
		return false;
	};

	if (!WallHit.bBlockingHit || WallHit.bStartPenetrating)
	{
		return Fail(TEXT("no wall"));
	}
	if (FMath::Abs(WallHit.ImpactNormal.Z) > Params.MaxWallNormalZ)
	{
		return Fail(TEXT("wall too slanted"));
	}
	const FVector N = LogicHorizontal(WallHit.ImpactNormal).GetSafeNormal();
	const FVector F = FlatForward(Params.Forward);
	if (N.IsNearlyZero() || FVector::DotProduct(-N, F) < FMath::Cos(FMath::DegreesToRadians(Params.MaxFacingAngleDeg)))
	{
		return Fail(TEXT("wall not facing the probe"));
	}

	if (!TopHit.bBlockingHit || TopHit.bStartPenetrating)
	{
		// Start-penetrating means the top trace began inside geometry: the wall continues above the band.
		return Fail(TEXT("no ledge top"));
	}
	if (TopHit.ImpactNormal.Z < FMath::Cos(FMath::DegreesToRadians(Params.MaxSlopeAngleDeg)))
	{
		return Fail(TEXT("ledge top too steep"));
	}
	const double TopZ = TopHit.ImpactPoint.Z;
	const double Height = TopZ - Params.CapsuleCenter.Z;
	if (Height < Params.MinHeightAboveCenter - UE_KINDA_SMALL_NUMBER || Height > Params.MaxHeightAboveCenter + UE_KINDA_SMALL_NUMBER)
	{
		return Fail(TEXT("ledge outside height band"));
	}

	const FVector WallXY = LogicHorizontal(WallHit.ImpactPoint);
	OutResult.WallNormal = N;
	OutResult.TopHeight = static_cast<float>(TopZ);
	OutResult.LedgePoint = FVector(WallXY.X, WallXY.Y, TopZ);
	const FVector HangXY = WallXY + N * (Params.CapsuleRadius + Params.WallGap);
	OutResult.HangLocation = FVector(HangXY.X, HangXY.Y, TopZ - Params.HangOffsetBelowTop);
	const FVector ClimbXY = WallXY - N * (Params.CapsuleRadius + Params.ClimbInset);
	OutResult.ClimbLocation = FVector(ClimbXY.X, ClimbXY.Y, TopZ + Params.CapsuleHalfHeight + ClimbLift);
	if (OutFailReason)
	{
		OutFailReason->Reset();
	}
	return true;
}

FVector FUWLedgeGeometry::EvaluateClimbPath(const FVector& Start, const FVector& End, float Alpha, float RisePortion)
{
	const float A = FMath::Clamp(Alpha, 0.f, 1.f);
	const float Rise = FMath::Clamp(RisePortion, 0.01f, 0.99f);
	if (A <= Rise)
	{
		const float T = FMath::InterpEaseOut(0.f, 1.f, A / Rise, 2.f);
		return FVector(Start.X, Start.Y, FMath::Lerp(Start.Z, End.Z, static_cast<double>(T)));
	}
	const float T = FMath::InterpEaseInOut(0.f, 1.f, (A - Rise) / (1.f - Rise), 2.f);
	return FVector(FMath::Lerp(Start.X, End.X, static_cast<double>(T)), FMath::Lerp(Start.Y, End.Y, static_cast<double>(T)), End.Z);
}

// ---------------------------------------------------------------------------------------------
// Corner correction
// ---------------------------------------------------------------------------------------------

bool FUWCornerCorrection::ComputeNudge(const FVector& CapsuleCenter, float Radius, const FVector& ImpactPoint,
	float MaxNudge, float Skin, FVector& OutNudge)
{
	OutNudge = FVector::ZeroVector;
	if (ImpactPoint.Z <= CapsuleCenter.Z)
	{
		return false;
	}
	const FVector Away = LogicHorizontal(CapsuleCenter - ImpactPoint);
	const double Dist = Away.Size();
	// Dead centre is a flat ceiling (or an edge exactly over the axis): no direction to slip.
	if (Dist < 0.5)
	{
		return false;
	}
	const double Required = Radius - Dist + Skin;
	if (Required <= 0.0 || Required > MaxNudge)
	{
		return false;
	}
	OutNudge = Away / Dist * Required;
	return true;
}

// ---------------------------------------------------------------------------------------------
// Air math
// ---------------------------------------------------------------------------------------------

FVector FUWPlatformerAirMath::ComputePlatformCorrection(const FVector& PlatformVelocity, const FVector& AlreadyImparted,
	const FVector& Scale, bool bUpwardOnlyZ)
{
	FVector Desired = PlatformVelocity * Scale;
	if (bUpwardOnlyZ)
	{
		Desired.Z = FMath::Max(0.0, Desired.Z);
	}
	return Desired - AlreadyImparted;
}

float FUWPlatformerAirMath::ComputeGravityMultiplier(const FUWPlatformerSettings& Settings, float VerticalSpeed,
	bool bJumpHeld, bool bFastFall)
{
	float Mult = Settings.GravityScaleMultiplier;
	if (Settings.bFastFall && bFastFall && VerticalSpeed <= Settings.ApexVelocityThreshold)
	{
		return Mult * Settings.FastFallGravityMultiplier;
	}
	const bool bAtApex = Settings.bApexHang && FMath::Abs(VerticalSpeed) <= Settings.ApexVelocityThreshold
		&& (!Settings.bApexHangRequiresHeld || bJumpHeld);
	if (bAtApex)
	{
		return Mult * Settings.ApexGravityMultiplier;
	}
	if (VerticalSpeed < 0.f)
	{
		Mult *= Settings.FallGravityMultiplier;
	}
	return Mult;
}

float FUWPlatformerAirMath::ComputeFallSpeedCap(const FUWPlatformerSettings& Settings, bool bFastFall, bool bWallSliding)
{
	if (bWallSliding && Settings.bWallSlide)
	{
		// 0 means "no cap" to the caller, so a zero slide speed (stick to the wall) becomes 1 cm/s.
		return FMath::Max(1.f, Settings.WallSlideMaxFallSpeed);
	}
	if (Settings.bFastFall && bFastFall)
	{
		return Settings.FastFallMaxSpeed;
	}
	return Settings.bFallSpeedCap ? Settings.MaxFallSpeed : 0.f;
}
