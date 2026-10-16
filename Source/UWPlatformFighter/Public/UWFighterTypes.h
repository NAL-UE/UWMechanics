// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "UWFighterTypes.generated.h"

class AActor;

/** What a fighter is doing, from the combat rules' point of view. Movement and animation
 *  states (running, jumping, attacking) belong to the owner; these are the states the rules
 *  impose on it. */
UENUM(BlueprintType)
enum class EUWFighterState : uint8
{
	Idle,         ///< Actionable.
	Hitlag,       ///< Frozen on impact; the launch is pending.
	Hitstun,      ///< Launched, cannot act until hitstun ends.
	Tumble,       ///< Hitstun from knockback at or above the tumble threshold.
	Shield,       ///< Holding shield.
	ShieldBreak,  ///< Shield broke; helpless until the break timer runs out.
	Invincible,   ///< Respawn (or granted) invincibility; actionable, ignores hits.
	KO            ///< Left the blast zone. Waits for respawn, or eliminated with no stocks.
};

/** How two colliding hitboxes resolve. */
UENUM(BlueprintType)
enum class EUWClankResult : uint8
{
	NoInteraction, ///< At least one hitbox does not clank (transcendent); both connect normally.
	BothRebound,   ///< Damage within the clank threshold: both attacks cancel.
	FirstWins,     ///< The first hitbox overpowers the second and keeps going.
	SecondWins
};

/** Match scoring modes. */
UENUM(BlueprintType)
enum class EUWFighterMatchMode : uint8
{
	Stock,      ///< Last fighter with stocks wins (time limit optional as a tiebreak).
	Time,       ///< Infinite stocks; most (KOs - falls) when the clock runs out wins.
};

/**
 * One attack's hitbox data. Field names follow the vocabulary the community documentation
 * uses (BKB, KBG, set knockback) so designers can port move data straight from a frame-data
 * sheet.
 */
USTRUCT(BlueprintType)
struct UWPLATFORMFIGHTER_API FUWFighterHitbox
{
	GENERATED_BODY()

	/** Distinguishes hitboxes of one move (e.g. sweetspot 0, sourspot 1). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter")
	int32 HitboxId = 0;

	/** The move this hitbox belongs to. Drives stale-move negation; NAME_None is never staled. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter")
	FName MoveId;

	/** Base damage in percent, before staling and multipliers. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter", meta = (ClampMin = "0"))
	float Damage = 10.f;

	/** Launch angle in degrees, measured from "away from the attacker" towards up. 361 is the
	 *  Sakurai angle and 365 the autolink angle (see FUWFighterMath). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter")
	float AngleDeg = 45.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter", meta = (ClampMin = "0"))
	float BaseKnockback = 30.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter", meta = (ClampMin = "0"))
	float KnockbackGrowth = 100.f;

	/** When set, knockback ignores the victim's percent and uses SetKnockback instead. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter")
	bool bUseSetKnockback = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter", meta = (ClampMin = "0", EditCondition = "bUseSetKnockback"))
	float SetKnockback = 0.f;

	/** Treat every victim as weight 100 (weight-independent knockback). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter")
	bool bWeightIndependent = false;

	/** Looked up in FUWFighterRules::ElementHitlagMultipliers. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter")
	FGameplayTag ElementTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter", meta = (ClampMin = "0"))
	float HitlagMultiplier = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter", meta = (ClampMin = "0"))
	float SDIMultiplier = 1.f;

	/** Extra shield damage on top of the damage-derived amount. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter")
	float ShieldDamage = 0.f;

	/** Clank tiebreak: a higher priority tier always wins a clank, regardless of damage. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter")
	int32 Priority = 0;

	/** Transcendent hitboxes never clank. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter")
	bool bTranscendent = false;

	/** Goes straight through shields (grabs, command grabs, some specials). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter")
	bool bUnblockable = false;
};

/** Everything ApplyHit decided, for UI, replays and tests. */
USTRUCT(BlueprintType)
struct UWPLATFORMFIGHTER_API FUWHitResult
{
	GENERATED_BODY()

	/** The hit connected with the body (percent went up). */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|PlatformFighter")
	bool bHit = false;

	/** The hit was absorbed by shield. */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|PlatformFighter")
	bool bShielded = false;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|PlatformFighter")
	bool bShieldBroken = false;

	/** Ignored entirely (invincible, KO, or not authoritative). */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|PlatformFighter")
	bool bIgnored = false;

	/** Damage actually added, after staling and multipliers. */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|PlatformFighter")
	float Damage = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|PlatformFighter")
	float StaleMultiplier = 1.f;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|PlatformFighter")
	float PercentAfter = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|PlatformFighter")
	float Knockback = 0.f;

	/** Angle after resolving special values, before DI. */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|PlatformFighter")
	float LaunchAngleDeg = 0.f;

	/** Angle after DI with the stick held at the moment of the hit. The real launch reads the
	 *  stick again when hitlag ends, as the games do, so this is the preview. */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|PlatformFighter")
	float FinalAngleDeg = 0.f;

	/** Initial launch speed in game units per frame. */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|PlatformFighter")
	float LaunchSpeed = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|PlatformFighter")
	int32 HitstunFrames = 0;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|PlatformFighter")
	int32 HitlagFrames = 0;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|PlatformFighter")
	int32 ShieldstunFrames = 0;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|PlatformFighter")
	bool bTumble = false;
};

/** Payload on UW.Fighter.Message.Hit. */
USTRUCT(BlueprintType)
struct UWPLATFORMFIGHTER_API FUWFighterHitMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|PlatformFighter")
	TObjectPtr<AActor> Victim = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|PlatformFighter")
	TObjectPtr<AActor> Attacker = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|PlatformFighter")
	FUWHitResult Result;
};

/** Payload on UW.Fighter.Message.KO. */
USTRUCT(BlueprintType)
struct UWPLATFORMFIGHTER_API FUWFighterKOMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|PlatformFighter")
	TObjectPtr<AActor> Victim = nullptr;

	/** Last fighter to hit the victim within the credit window, or null for a self-destruct. */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|PlatformFighter")
	TObjectPtr<AActor> Killer = nullptr;

	/** INDEX_NONE when stocks are infinite. */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|PlatformFighter")
	int32 StocksRemaining = 0;
};

/** Payload on UW.Fighter.Message.MatchStart / MatchEnd. */
USTRUCT(BlueprintType)
struct UWPLATFORMFIGHTER_API FUWFighterMatchMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|PlatformFighter")
	EUWFighterMatchMode Mode = EUWFighterMatchMode::Stock;

	/** Null at match start, and at match end when the result is a draw. */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|PlatformFighter")
	TObjectPtr<AActor> Winner = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|PlatformFighter")
	int32 ParticipantCount = 0;
};
