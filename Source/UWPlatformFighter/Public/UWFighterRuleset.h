// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "UWFighterRuleset.generated.h"

class UCurveFloat;

/** Built-in starting points. The values are approximations of publicly documented behaviour
 *  in the respective series entries, not extracted data; tune per game. */
UENUM(BlueprintType)
enum class EUWFighterRulesetPreset : uint8
{
	MeleeLike,     ///< Fast, punishing: short hitlag cap, strong crouch cancel, strong SDI, no fresh bonus.
	UltimateLike,  ///< Long hitlag, 1v1 damage multiplier, rage, knockback cap, weak SDI.
	Casual         ///< Softer knockback, no staling, no SDI, generous respawn invincibility.
};

/**
 * Every tunable constant of the combat rules. Plain data: FUWFighterMath reads it and nothing
 * else, so the whole rule set can be unit-tested without a world.
 *
 * Units: "game units" are the abstract distance unit of the documented formulas (launch speed
 * is KB * 0.03 units per frame); UnitToCm maps them into the Unreal world. Frames are 60 Hz.
 */
USTRUCT(BlueprintType)
struct UWPLATFORMFIGHTER_API FUWFighterRules
{
	GENERATED_BODY()

	// ---------------- Knockback formula ----------------
	// KB = ((((p/PercentDivisor + p*d/DamageDivisor) * WeightNumerator/(w+WeightOffset) * Scaling) + Additive) * KBG/100) + BKB

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Knockback")
	float KBPercentDivisor = 10.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Knockback")
	float KBDamageDivisor = 20.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Knockback")
	float KBWeightNumerator = 200.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Knockback")
	float KBWeightOffset = 100.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Knockback")
	float KBScaling = 1.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Knockback")
	float KBAdditive = 18.f;

	/** Global multiplier on final knockback. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Knockback", meta = (ClampMin = "0"))
	float KnockbackScale = 1.f;

	/** Hard cap on knockback; 0 disables the cap. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Knockback", meta = (ClampMin = "0"))
	float KnockbackCap = 0.f;

	/** Applied to knockback while the victim is crouching (crouch cancel). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Knockback", meta = (ClampMin = "0"))
	float CrouchCancelKBMultiplier = 0.85f;

	/** Applied to hitlag while crouching (hitlag is shorter on a crouch-cancelled hit in some games). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Knockback", meta = (ClampMin = "0"))
	float CrouchCancelHitlagMultiplier = 1.f;

	/** Knockback at or above this tumbles. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Knockback", meta = (ClampMin = "0"))
	float TumbleThreshold = 80.f;

	// ---------------- 1v1 ----------------

	/** Whether the 1v1 multipliers apply when exactly two fighters are in the match. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|OneVsOne")
	bool bApply1v1Multipliers = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|OneVsOne", meta = (ClampMin = "0"))
	float OneVOneDamageMultiplier = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|OneVsOne", meta = (ClampMin = "0"))
	float OneVOneKnockbackMultiplier = 1.f;

	// ---------------- Rage ----------------
	// The attacker's own percent boosts the knockback they deal.

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Rage")
	bool bRageEnabled = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Rage")
	float RageMinPercent = 35.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Rage")
	float RageMaxPercent = 150.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Rage", meta = (ClampMin = "1"))
	float RageMaxMultiplier = 1.1f;

	/** Optional override: X = attacker percent, Y = knockback multiplier. Replaces the linear ramp. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Rage")
	TObjectPtr<UCurveFloat> RageCurve = nullptr;

	// ---------------- Hitstun / hitlag ----------------

	/** Hitstun frames = floor(KB * HitstunMultiplier). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Stun", meta = (ClampMin = "0"))
	float HitstunMultiplier = 0.4f;

	/** Hitlag frames = floor((d * HitlagDamageScale + HitlagBase) * element * hitbox multiplier), capped. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Stun", meta = (ClampMin = "0"))
	float HitlagDamageScale = 1.f / 3.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Stun", meta = (ClampMin = "0"))
	float HitlagBase = 3.f;

	/** 0 disables the cap. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Stun", meta = (ClampMin = "0"))
	int32 HitlagCap = 20;

	/** Elements not listed use 1. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Stun")
	TMap<FGameplayTag, float> ElementHitlagMultipliers;

	/** Hitlag multiplier when the hit lands on shield. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Stun", meta = (ClampMin = "0"))
	float ShieldHitlagMultiplier = 1.f;

	// ---------------- Launch ----------------

	/** Launch speed (units/frame) = KB * LaunchSpeedFactor. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Launch", meta = (ClampMin = "0"))
	float LaunchSpeedFactor = 0.03f;

	/** Launch speed lost every frame (units/frame), independent of gravity. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Launch", meta = (ClampMin = "0"))
	float LaunchDecayPerFrame = 0.051f;

	/** Unreal centimetres per game unit. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Launch", meta = (ClampMin = "0.001"))
	float UnitToCm = 10.f;

	// ---------------- Angles ----------------

	/** Sakurai angle (361) against an airborne victim. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Angles")
	float SakuraiAirAngle = 45.f;

	/** Sakurai angle against a grounded victim at low knockback. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Angles")
	float SakuraiGroundLowAngle = 0.f;

	/** Sakurai angle against a grounded victim at high knockback. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Angles")
	float SakuraiGroundHighAngle = 44.f;

	/** Below this knockback the grounded angle is the low angle. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Angles")
	float SakuraiGroundKBMin = 32.f;

	/** At or above this knockback the grounded angle is the high angle; between Min and Max it is
	 *  interpolated. Equal Min and Max gives a step. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Angles")
	float SakuraiGroundKBMax = 32.f;

	/** Autolink angle (365) when the attacker is not moving. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Angles")
	float AutolinkFallbackAngle = 45.f;

	// ---------------- DI / SDI ----------------

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|DI")
	bool bDIEnabled = true;

	/** Maximum trajectory rotation, reached with the stick fully perpendicular to the launch. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|DI", meta = (ClampMin = "0", ClampMax = "90"))
	float DIMaxAngleDeg = 18.f;

	/** Stick magnitude below which DI is ignored. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|DI", meta = (ClampMin = "0", ClampMax = "1"))
	float DIDeadzone = 0.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|DI")
	bool bSDIEnabled = true;

	/** Distance of one smash-DI step, in game units. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|DI", meta = (ClampMin = "0"))
	float SDIDistance = 6.f;

	/** Stick magnitude that counts as a smash input. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|DI", meta = (ClampMin = "0", ClampMax = "1"))
	float SDIThreshold = 0.7f;

	/** A held stick re-triggers SDI only when it rotates at least this far between frames. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|DI", meta = (ClampMin = "0", ClampMax = "180"))
	float SDIRetriggerAngleDeg = 45.f;

	// ---------------- Stale-move negation ----------------

	/** Reduction per queue slot, most recent first. The queue length is the array length. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Staleness")
	TArray<float> StaleReductions = { 0.09f, 0.08f, 0.07f, 0.06f, 0.05f, 0.04f, 0.03f, 0.02f, 0.01f };

	/** Multiplier for a move that is not in the queue at all. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Staleness", meta = (ClampMin = "0"))
	float FreshBonus = 1.f;

	/** Whether a hit on shield enters the queue. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Staleness")
	bool bShieldHitsStale = true;

	// ---------------- Shield ----------------

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Shield", meta = (ClampMin = "1"))
	float ShieldMaxHealth = 50.f;

	/** Regenerated per frame while not shielding. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Shield", meta = (ClampMin = "0"))
	float ShieldRegenPerFrame = 0.08f;

	/** Lost per frame while holding shield. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Shield", meta = (ClampMin = "0"))
	float ShieldDepletionPerFrame = 0.15f;

	/** Shield damage = damage * ShieldDamageMultiplier + hitbox ShieldDamage. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Shield", meta = (ClampMin = "0"))
	float ShieldDamageMultiplier = 1.f;

	/** Shieldstun frames = floor(damage * ShieldstunMultiplier + ShieldstunBase). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Shield", meta = (ClampMin = "0"))
	float ShieldstunMultiplier = 0.58f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Shield", meta = (ClampMin = "0"))
	float ShieldstunBase = 2.f;

	/** How long a broken shield leaves the fighter helpless. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Shield", meta = (ClampMin = "0"))
	int32 ShieldBreakFrames = 300;

	/** Shield health after the break wears off. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Shield", meta = (ClampMin = "0"))
	float ShieldBreakRecoverHealth = 30.f;

	// ---------------- Clank ----------------

	/** Damage difference within which two clanking hitboxes both rebound. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Clank", meta = (ClampMin = "0"))
	float ClankDamageThreshold = 9.f;

	// ---------------- Stocks / respawn ----------------

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Match", meta = (ClampMin = "0"))
	float RespawnDelaySeconds = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Match", meta = (ClampMin = "0"))
	float RespawnInvincibilitySeconds = 2.f;

	/** A KO is credited to the last attacker if they hit the victim within this window. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Match", meta = (ClampMin = "0"))
	float KOCreditSeconds = 6.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter|Match", meta = (ClampMin = "1"))
	float MaxPercent = 999.f;

	/** Builds one of the built-in presets. */
	static FUWFighterRules MakePreset(EUWFighterRulesetPreset Preset);
};

/**
 * Designer-facing ruleset asset. Create one per game feel and assign it to fighters or to the
 * match subsystem.
 */
UCLASS(BlueprintType)
class UWPLATFORMFIGHTER_API UUWFighterRuleset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter")
	FUWFighterRules Rules;

	/** Overwrites Rules with a built-in preset. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|PlatformFighter")
	void ApplyPreset(EUWFighterRulesetPreset Preset);

	/** Transient ruleset from a preset, for code that has no asset at hand. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|PlatformFighter")
	static UUWFighterRuleset* CreateFromPreset(UObject* Outer, EUWFighterRulesetPreset Preset);
};
