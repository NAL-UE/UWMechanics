// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UWFighterRuleset.h"
#include "UWFighterTypes.h"

/**
 * Inputs to the full knockback computation. Kept as a struct so new modifiers do not keep
 * widening a function signature that every caller has to touch.
 */
struct UWPLATFORMFIGHTER_API FUWKnockbackInput
{
	/** Victim percent AFTER the hit's damage is added — the documented formula uses that. */
	float PercentAfter = 0.f;
	/** Damage dealt by this hit (after staling). */
	float Damage = 0.f;
	float Weight = 100.f;
	float KnockbackGrowth = 100.f;
	float BaseKnockback = 0.f;
	bool bUseSetKnockback = false;
	float SetKnockback = 0.f;
	bool bWeightIndependent = false;
	bool bCrouching = false;
	/** For rage. */
	float AttackerPercent = 0.f;
	/** Exactly two fighters in the match. */
	bool b1v1 = false;
};

/** Shield state the pure shield functions operate on. */
struct UWPLATFORMFIGHTER_API FUWShieldState
{
	float Health = 50.f;
	bool bBroken = false;
	int32 BreakFramesRemaining = 0;
	int32 ShieldstunFrames = 0;
};

/**
 * Last-N moves used, most recent first. Owned by the attacker: staleness is about how often
 * YOU used the move, not who you used it on.
 */
struct UWPLATFORMFIGHTER_API FUWStaleMoveQueue
{
	TArray<FName> Recent;

	/** Records a use. Moves named None are not tracked. */
	void Push(FName MoveId, int32 QueueLength);

	/** Multiplier the NEXT use of MoveId would get. */
	float GetMultiplier(FName MoveId, const FUWFighterRules& Rules) const;

	void Reset() { Recent.Reset(); }
};

/**
 * The platform-fighter rules as pure functions. Frame-based at 60 Hz; no world, no UObjects
 * except the optional rage curve read through the rules struct.
 *
 * Angle convention: degrees in the 2D launch plane, 0 = straight away from the attacker,
 * 90 = straight up, 180 = back towards the attacker.
 */
struct UWPLATFORMFIGHTER_API FUWFighterMath
{
	static constexpr float FramesPerSecond = 60.f;
	/** Special angle values. */
	static constexpr float SakuraiAngle = 361.f;
	static constexpr float AutolinkAngle = 365.f;

	// ---------------- Time ----------------

	static float FramesToSeconds(float Frames) { return Frames / FramesPerSecond; }
	/** Rounded to the nearest whole frame. */
	static int32 SecondsToFrames(float Seconds) { return FMath::RoundToInt(Seconds * FramesPerSecond); }

	// ---------------- Knockback ----------------

	/** The documented formula, nothing else:
	 *  ((((p/10 + p*d/20) * 200/(w+100) * 1.4) + 18) * KBG/100) + BKB  (constants from Rules). */
	static float RawKnockback(float PercentAfter, float Damage, float Weight, float KBG, float BKB, const FUWFighterRules& Rules);

	/** Set (fixed) knockback: the percent term is replaced by a fixed value, so only weight
	 *  still matters: ((((1 + 10*SKB/20) * 200/(w+100) * 1.4) + 18) * KBG/100) + BKB. */
	static float SetKnockbackValue(float SetKB, float Weight, float KBG, float BKB, const FUWFighterRules& Rules);

	/** Rage multiplier for an attacker at the given percent. 1 when rage is off. */
	static float RageMultiplier(float AttackerPercent, const FUWFighterRules& Rules);

	/** Full knockback: formula + crouch cancel + rage + 1v1 + global scale + cap. */
	static float ComputeKnockback(const FUWKnockbackInput& In, const FUWFighterRules& Rules);

	// ---------------- Stun ----------------

	static int32 HitstunFrames(float Knockback, const FUWFighterRules& Rules);

	/** floor((d * scale + base) * element * hitbox multiplier [* crouch]), capped. */
	static int32 HitlagFrames(float Damage, float HitboxHitlagMultiplier, const FGameplayTag& Element, bool bCrouching, const FUWFighterRules& Rules);

	static bool IsTumble(float Knockback, const FUWFighterRules& Rules) { return Knockback >= Rules.TumbleThreshold; }

	// ---------------- Launch ----------------

	/** Initial speed in game units per frame. */
	static float LaunchSpeed(float Knockback, const FUWFighterRules& Rules) { return Knockback * Rules.LaunchSpeedFactor; }

	/** Launch velocity in the 2D plane (X = away from attacker, Y = up), units per frame. */
	static FVector2D LaunchVelocity2D(float AngleDeg, float Knockback, const FUWFighterRules& Rules);

	/** One frame of launch decay: the magnitude shrinks by LaunchDecayPerFrame, direction kept,
	 *  never reversing through zero. */
	static FVector2D DecayLaunchVelocity(const FVector2D& Velocity, const FUWFighterRules& Rules);

	/** One frame of gravity on the separate fall-speed channel; never faster than MaxFallSpeed. */
	static float StepFallSpeed(float VerticalSpeed, float Gravity, float MaxFallSpeed);

	/** Frames until the launch speed decays to zero. */
	static int32 FramesUntilLaunchStops(float Knockback, const FUWFighterRules& Rules);

	// ---------------- Angles ----------------

	/** Resolves special values (361 Sakurai, 365 autolink) into a real angle. Ordinary angles
	 *  are normalised into [0, 360). AttackerVelocity2D is in launch-plane coordinates. */
	static float ResolveLaunchAngle(float HitboxAngle, float Knockback, bool bVictimGrounded, const FVector2D& AttackerVelocity2D, const FUWFighterRules& Rules);

	/** DI rotation in degrees for a stick in launch-plane coordinates: MaxDI * the stick's
	 *  component perpendicular to the launch direction. Positive is counter-clockwise. */
	static float DIAngleOffset(float LaunchAngleDeg, const FVector2D& Stick, const FUWFighterRules& Rules);

	/** LaunchAngleDeg + DIAngleOffset, normalised into [0, 360). */
	static float ApplyDI(float LaunchAngleDeg, const FVector2D& Stick, const FUWFighterRules& Rules);

	/** Smash DI step for one hitlag frame, in game units. Zero unless the stick newly crossed the
	 *  SDI threshold or rotated past the retrigger angle since the previous frame. */
	static FVector2D SDIStep(const FVector2D& PreviousStick, const FVector2D& CurrentStick, float HitboxSDIMultiplier, const FUWFighterRules& Rules);

	// ---------------- Shield ----------------

	static float ShieldDamage(float Damage, float HitboxShieldDamage, const FUWFighterRules& Rules);
	static int32 ShieldstunFrames(float Damage, const FUWFighterRules& Rules);

	/** Applies a hit to a shield. Returns true if this hit broke it. */
	static bool ApplyShieldHit(FUWShieldState& Shield, float Damage, float HitboxShieldDamage, const FUWFighterRules& Rules);

	/** One frame of shield upkeep: depletion while held, regen while not, break timer, stun.
	 *  Returns true if holding the shield broke it this frame. */
	static bool StepShield(FUWShieldState& Shield, bool bHolding, const FUWFighterRules& Rules);

	// ---------------- Clank ----------------

	static EUWClankResult ResolveClank(const FUWFighterHitbox& First, const FUWFighterHitbox& Second, const FUWFighterRules& Rules);
};
