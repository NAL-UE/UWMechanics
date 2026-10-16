// Copyright NALWorlds Team. All Rights Reserved.

#include "UWFighterMath.h"

#include "Curves/CurveFloat.h"

namespace UWFighterMathPrivate
{
	/** The formulas floor products like 9 * (1/3) that are mathematically whole but land a hair
	 *  under in float. Without this nudge a 9-damage hit would lose a hitlag frame. */
	constexpr float FloorEpsilon = 1e-4f;

	int32 FloorFrames(float Value)
	{
		return FMath::Max(0, FMath::FloorToInt(Value + FloorEpsilon));
	}

	float NormalizeAngle(float Deg)
	{
		float A = FMath::Fmod(Deg, 360.f);
		if (A < 0.f)
		{
			A += 360.f;
		}
		return A;
	}

	bool IsSpecialAngle(float Angle, float Special)
	{
		return FMath::IsNearlyEqual(Angle, Special, 0.01f);
	}
}

// ---------------------------------------------------------------------------------------------
// Stale queue
// ---------------------------------------------------------------------------------------------

void FUWStaleMoveQueue::Push(FName MoveId, int32 QueueLength)
{
	if (MoveId.IsNone())
	{
		return;
	}
	if (QueueLength <= 0)
	{
		Recent.Reset();
		return;
	}
	Recent.Insert(MoveId, 0);
	if (Recent.Num() > QueueLength)
	{
		Recent.SetNum(QueueLength);
	}
}

float FUWStaleMoveQueue::GetMultiplier(FName MoveId, const FUWFighterRules& Rules) const
{
	if (MoveId.IsNone())
	{
		return 1.f;
	}

	float Reduction = 0.f;
	bool bFound = false;
	const int32 Slots = FMath::Min(Recent.Num(), Rules.StaleReductions.Num());
	for (int32 Index = 0; Index < Slots; ++Index)
	{
		if (Recent[Index] == MoveId)
		{
			Reduction += Rules.StaleReductions[Index];
			bFound = true;
		}
	}
	return bFound ? FMath::Max(0.f, 1.f - Reduction) : Rules.FreshBonus;
}

// ---------------------------------------------------------------------------------------------
// Knockback
// ---------------------------------------------------------------------------------------------

float FUWFighterMath::RawKnockback(float PercentAfter, float Damage, float Weight, float KBG, float BKB, const FUWFighterRules& Rules)
{
	const float P = FMath::Max(0.f, PercentAfter);
	const float D = FMath::Max(0.f, Damage);
	// A weight of -WeightOffset would divide by zero; no real fighter is that light.
	const float WeightDenominator = FMath::Max(1.f, Weight + Rules.KBWeightOffset);

	const float PercentTerm = P / Rules.KBPercentDivisor + P * D / Rules.KBDamageDivisor;
	const float Scaled = PercentTerm * (Rules.KBWeightNumerator / WeightDenominator) * Rules.KBScaling;
	return ((Scaled + Rules.KBAdditive) * (KBG / 100.f)) + BKB;
}

float FUWFighterMath::SetKnockbackValue(float SetKB, float Weight, float KBG, float BKB, const FUWFighterRules& Rules)
{
	// The documented set-knockback formula is the normal one with the victim's percent pinned
	// at 10 and the move's set value standing in for damage: 10/10 + 10*SKB/20 = 1 + SKB/2.
	// Writing it that way keeps every ruleset constant applying to both variants.
	return RawKnockback(10.f, SetKB, Weight, KBG, BKB, Rules);
}

float FUWFighterMath::RageMultiplier(float AttackerPercent, const FUWFighterRules& Rules)
{
	if (!Rules.bRageEnabled)
	{
		return 1.f;
	}
	if (Rules.RageCurve)
	{
		return FMath::Max(0.f, Rules.RageCurve->GetFloatValue(AttackerPercent));
	}
	const float Span = FMath::Max(KINDA_SMALL_NUMBER, Rules.RageMaxPercent - Rules.RageMinPercent);
	const float Alpha = FMath::Clamp((AttackerPercent - Rules.RageMinPercent) / Span, 0.f, 1.f);
	return FMath::Lerp(1.f, Rules.RageMaxMultiplier, Alpha);
}

float FUWFighterMath::ComputeKnockback(const FUWKnockbackInput& In, const FUWFighterRules& Rules)
{
	const float Weight = In.bWeightIndependent ? 100.f : In.Weight;

	float KB = In.bUseSetKnockback
		? SetKnockbackValue(In.SetKnockback, Weight, In.KnockbackGrowth, In.BaseKnockback, Rules)
		: RawKnockback(In.PercentAfter, In.Damage, Weight, In.KnockbackGrowth, In.BaseKnockback, Rules);

	if (In.bCrouching)
	{
		KB *= Rules.CrouchCancelKBMultiplier;
	}
	KB *= RageMultiplier(In.AttackerPercent, Rules);
	if (In.b1v1 && Rules.bApply1v1Multipliers)
	{
		KB *= Rules.OneVOneKnockbackMultiplier;
	}
	KB *= Rules.KnockbackScale;
	if (Rules.KnockbackCap > 0.f)
	{
		KB = FMath::Min(KB, Rules.KnockbackCap);
	}
	return FMath::Max(0.f, KB);
}

// ---------------------------------------------------------------------------------------------
// Stun
// ---------------------------------------------------------------------------------------------

int32 FUWFighterMath::HitstunFrames(float Knockback, const FUWFighterRules& Rules)
{
	return UWFighterMathPrivate::FloorFrames(Knockback * Rules.HitstunMultiplier);
}

int32 FUWFighterMath::HitlagFrames(float Damage, float HitboxHitlagMultiplier, const FGameplayTag& Element, bool bCrouching, const FUWFighterRules& Rules)
{
	float ElementMultiplier = 1.f;
	if (Element.IsValid())
	{
		if (const float* Found = Rules.ElementHitlagMultipliers.Find(Element))
		{
			ElementMultiplier = *Found;
		}
	}

	float Value = (FMath::Max(0.f, Damage) * Rules.HitlagDamageScale + Rules.HitlagBase)
		* ElementMultiplier * FMath::Max(0.f, HitboxHitlagMultiplier);
	if (bCrouching)
	{
		Value *= Rules.CrouchCancelHitlagMultiplier;
	}

	int32 Frames = UWFighterMathPrivate::FloorFrames(Value);
	if (Rules.HitlagCap > 0)
	{
		Frames = FMath::Min(Frames, Rules.HitlagCap);
	}
	return Frames;
}

// ---------------------------------------------------------------------------------------------
// Launch
// ---------------------------------------------------------------------------------------------

FVector2D FUWFighterMath::LaunchVelocity2D(float AngleDeg, float Knockback, const FUWFighterRules& Rules)
{
	const float Speed = LaunchSpeed(Knockback, Rules);
	const float Rad = FMath::DegreesToRadians(AngleDeg);
	return FVector2D(FMath::Cos(Rad) * Speed, FMath::Sin(Rad) * Speed);
}

FVector2D FUWFighterMath::DecayLaunchVelocity(const FVector2D& Velocity, const FUWFighterRules& Rules)
{
	const double Speed = Velocity.Size();
	if (Speed <= Rules.LaunchDecayPerFrame)
	{
		return FVector2D::ZeroVector;
	}
	return Velocity * ((Speed - Rules.LaunchDecayPerFrame) / Speed);
}

float FUWFighterMath::StepFallSpeed(float VerticalSpeed, float Gravity, float MaxFallSpeed)
{
	return FMath::Max(VerticalSpeed - Gravity, -FMath::Abs(MaxFallSpeed));
}

int32 FUWFighterMath::FramesUntilLaunchStops(float Knockback, const FUWFighterRules& Rules)
{
	if (Rules.LaunchDecayPerFrame <= 0.f)
	{
		return MAX_int32;
	}
	return FMath::CeilToInt(LaunchSpeed(Knockback, Rules) / Rules.LaunchDecayPerFrame - UWFighterMathPrivate::FloorEpsilon);
}

// ---------------------------------------------------------------------------------------------
// Angles
// ---------------------------------------------------------------------------------------------

float FUWFighterMath::ResolveLaunchAngle(float HitboxAngle, float Knockback, bool bVictimGrounded, const FVector2D& AttackerVelocity2D, const FUWFighterRules& Rules)
{
	using namespace UWFighterMathPrivate;

	if (IsSpecialAngle(HitboxAngle, SakuraiAngle))
	{
		if (!bVictimGrounded)
		{
			return NormalizeAngle(Rules.SakuraiAirAngle);
		}
		if (Knockback < Rules.SakuraiGroundKBMin)
		{
			return NormalizeAngle(Rules.SakuraiGroundLowAngle);
		}
		if (Knockback >= Rules.SakuraiGroundKBMax)
		{
			return NormalizeAngle(Rules.SakuraiGroundHighAngle);
		}
		const float Alpha = (Knockback - Rules.SakuraiGroundKBMin) / (Rules.SakuraiGroundKBMax - Rules.SakuraiGroundKBMin);
		return NormalizeAngle(FMath::Lerp(Rules.SakuraiGroundLowAngle, Rules.SakuraiGroundHighAngle, Alpha));
	}

	if (IsSpecialAngle(HitboxAngle, AutolinkAngle))
	{
		// Drag the victim along the attacker's motion so multi-hit moves keep them inside.
		if (AttackerVelocity2D.SizeSquared() > KINDA_SMALL_NUMBER)
		{
			return NormalizeAngle(FMath::RadiansToDegrees(FMath::Atan2(AttackerVelocity2D.Y, AttackerVelocity2D.X)));
		}
		return NormalizeAngle(Rules.AutolinkFallbackAngle);
	}

	return NormalizeAngle(HitboxAngle);
}

float FUWFighterMath::DIAngleOffset(float LaunchAngleDeg, const FVector2D& Stick, const FUWFighterRules& Rules)
{
	if (!Rules.bDIEnabled)
	{
		return 0.f;
	}
	FVector2D S = Stick;
	const double Magnitude = S.Size();
	if (Magnitude < Rules.DIDeadzone || Magnitude <= UE_SMALL_NUMBER)
	{
		return 0.f;
	}
	if (Magnitude > 1.0)
	{
		S /= Magnitude;
	}

	const float Rad = FMath::DegreesToRadians(LaunchAngleDeg);
	const FVector2D Dir(FMath::Cos(Rad), FMath::Sin(Rad));
	// The z of Dir x Stick: the stick's signed perpendicular component, +1 a quarter turn
	// counter-clockwise of the launch. Holding along the launch line changes nothing.
	const float Perpendicular = static_cast<float>(Dir.X * S.Y - Dir.Y * S.X);
	return Rules.DIMaxAngleDeg * FMath::Clamp(Perpendicular, -1.f, 1.f);
}

float FUWFighterMath::ApplyDI(float LaunchAngleDeg, const FVector2D& Stick, const FUWFighterRules& Rules)
{
	return UWFighterMathPrivate::NormalizeAngle(LaunchAngleDeg + DIAngleOffset(LaunchAngleDeg, Stick, Rules));
}

FVector2D FUWFighterMath::SDIStep(const FVector2D& PreviousStick, const FVector2D& CurrentStick, float HitboxSDIMultiplier, const FUWFighterRules& Rules)
{
	if (!Rules.bSDIEnabled || CurrentStick.Size() < Rules.SDIThreshold)
	{
		return FVector2D::ZeroVector;
	}

	bool bTriggered = PreviousStick.Size() < Rules.SDIThreshold;
	if (!bTriggered)
	{
		const FVector2D A = PreviousStick.GetSafeNormal();
		const FVector2D B = CurrentStick.GetSafeNormal();
		const float CosAngle = FMath::Clamp(static_cast<float>(FVector2D::DotProduct(A, B)), -1.f, 1.f);
		bTriggered = FMath::RadiansToDegrees(FMath::Acos(CosAngle)) >= Rules.SDIRetriggerAngleDeg;
	}
	if (!bTriggered)
	{
		return FVector2D::ZeroVector;
	}
	return CurrentStick.GetSafeNormal() * (Rules.SDIDistance * FMath::Max(0.f, HitboxSDIMultiplier));
}

// ---------------------------------------------------------------------------------------------
// Shield
// ---------------------------------------------------------------------------------------------

float FUWFighterMath::ShieldDamage(float Damage, float HitboxShieldDamage, const FUWFighterRules& Rules)
{
	return FMath::Max(0.f, Damage * Rules.ShieldDamageMultiplier + HitboxShieldDamage);
}

int32 FUWFighterMath::ShieldstunFrames(float Damage, const FUWFighterRules& Rules)
{
	return UWFighterMathPrivate::FloorFrames(FMath::Max(0.f, Damage) * Rules.ShieldstunMultiplier + Rules.ShieldstunBase);
}

bool FUWFighterMath::ApplyShieldHit(FUWShieldState& Shield, float Damage, float HitboxShieldDamage, const FUWFighterRules& Rules)
{
	if (Shield.bBroken)
	{
		return false;
	}
	Shield.Health -= ShieldDamage(Damage, HitboxShieldDamage, Rules);
	if (Shield.Health <= 0.f)
	{
		Shield.Health = 0.f;
		Shield.bBroken = true;
		Shield.BreakFramesRemaining = Rules.ShieldBreakFrames;
		Shield.ShieldstunFrames = 0;
		return true;
	}
	Shield.ShieldstunFrames = FMath::Max(Shield.ShieldstunFrames, ShieldstunFrames(Damage, Rules));
	return false;
}

bool FUWFighterMath::StepShield(FUWShieldState& Shield, bool bHolding, const FUWFighterRules& Rules)
{
	if (Shield.bBroken)
	{
		if (--Shield.BreakFramesRemaining <= 0)
		{
			Shield.BreakFramesRemaining = 0;
			Shield.bBroken = false;
			Shield.Health = FMath::Min(Rules.ShieldBreakRecoverHealth, Rules.ShieldMaxHealth);
		}
		return false;
	}

	if (Shield.ShieldstunFrames > 0)
	{
		--Shield.ShieldstunFrames;
	}

	if (bHolding)
	{
		Shield.Health -= Rules.ShieldDepletionPerFrame;
		if (Shield.Health <= 0.f)
		{
			Shield.Health = 0.f;
			Shield.bBroken = true;
			Shield.BreakFramesRemaining = Rules.ShieldBreakFrames;
			Shield.ShieldstunFrames = 0;
			return true;
		}
	}
	else
	{
		Shield.Health = FMath::Min(Rules.ShieldMaxHealth, Shield.Health + Rules.ShieldRegenPerFrame);
	}
	return false;
}

// ---------------------------------------------------------------------------------------------
// Clank
// ---------------------------------------------------------------------------------------------

EUWClankResult FUWFighterMath::ResolveClank(const FUWFighterHitbox& First, const FUWFighterHitbox& Second, const FUWFighterRules& Rules)
{
	if (First.bTranscendent || Second.bTranscendent)
	{
		return EUWClankResult::NoInteraction;
	}
	if (First.Priority != Second.Priority)
	{
		return First.Priority > Second.Priority ? EUWClankResult::FirstWins : EUWClankResult::SecondWins;
	}
	const float Difference = First.Damage - Second.Damage;
	if (FMath::Abs(Difference) <= Rules.ClankDamageThreshold)
	{
		return EUWClankResult::BothRebound;
	}
	return Difference > 0.f ? EUWClankResult::FirstWins : EUWClankResult::SecondWins;
}
