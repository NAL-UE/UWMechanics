// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "UWPlatformerTypes.generated.h"

/** What the platformer layer believes the character is doing. One UW.Platformer.State.* tag each. */
UENUM(BlueprintType)
enum class EUWPlatformerState : uint8
{
	/** Component disabled, or the owner is in a movement mode it does not drive (swimming, root motion, a custom mode). */
	Inactive,
	Grounded,
	Airborne,
	WallSlide,
	LedgeHang,
	LedgeClimb,
	GroundPound
};

/**
 * Every tunable of the platformer layer. Lives in a UUWPlatformerProfile asset, is copied into the
 * component at runtime, and can be overridden per field by name (Lua set_param, replicated).
 *
 * Units: centimetres, seconds, cm/s. Gravity multipliers apply on top of the GravityScale the
 * movement component had when the platformer was enabled, so a project that already tuned
 * GravityScale keeps its baseline.
 */
USTRUCT(BlueprintType)
struct UWPLATFORMER_API FUWPlatformerSettings
{
	GENERATED_BODY()

	// ---------------- General ----------------

	/** Multiplies the movement component's own GravityScale for the whole layer. Platformers want heavier-than-real gravity. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "General", meta = (ClampMin = "0.01"))
	float GravityScaleMultiplier = 1.f;

	/** When true, AirControl below replaces the movement component's AirControl while enabled. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "General")
	bool bOverrideAirControl = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "General", meta = (ClampMin = "0", EditCondition = "bOverrideAirControl"))
	float AirControl = 0.35f;

	/** Calls ACharacter::OnJumped on ground jumps so the character's own jump hooks (ALS jump animation) still fire. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "General")
	bool bNotifyCharacterOnJumped = true;

	// ---------------- Ground jump ----------------

	/** Upward speed of a plain ground jump (used when the jump chain is off). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Jump", meta = (ClampMin = "0"))
	float JumpVelocity = 700.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Jump|Coyote")
	bool bCoyoteTime = true;

	/** Grace period after walking off an edge during which a jump still counts as a ground jump. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Jump|Coyote", meta = (ClampMin = "0", EditCondition = "bCoyoteTime"))
	float CoyoteTime = 0.1f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Jump|Buffer")
	bool bJumpBuffer = true;

	/** A jump pressed this long before it becomes possible (landing, touching a wall) still happens. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Jump|Buffer", meta = (ClampMin = "0", EditCondition = "bJumpBuffer"))
	float JumpBufferTime = 0.12f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Jump|Variable Height")
	bool bVariableJumpHeight = true;

	/** Upward speed is multiplied by this when the button is released while rising. 1 = no cut. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Jump|Variable Height", meta = (ClampMin = "0", ClampMax = "1", EditCondition = "bVariableJumpHeight"))
	float JumpCutFactor = 0.5f;

	/** A tap shorter than this is held for this long, so the minimum jump is not a twitch. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Jump|Variable Height", meta = (ClampMin = "0", EditCondition = "bVariableJumpHeight"))
	float MinJumpHoldTime = 0.05f;

	// ---------------- Air physics ----------------

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Air|Apex")
	bool bApexHang = true;

	/** Below this |vertical speed| near the top of a jump the apex gravity multiplier applies. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Air|Apex", meta = (ClampMin = "0", EditCondition = "bApexHang"))
	float ApexVelocityThreshold = 120.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Air|Apex", meta = (ClampMin = "0", EditCondition = "bApexHang"))
	float ApexGravityMultiplier = 0.5f;

	/** Apex hang only while the jump button is held (Celeste-style), so releasing gives a crisp short hop. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Air|Apex", meta = (EditCondition = "bApexHang"))
	bool bApexHangRequiresHeld = true;

	/** Gravity multiplier while moving downward. Above 1 gives the snappy "heavier on the way down" arc. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Air|Fall", meta = (ClampMin = "0"))
	float FallGravityMultiplier = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Air|Fall")
	bool bFallSpeedCap = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Air|Fall", meta = (ClampMin = "0", EditCondition = "bFallSpeedCap"))
	float MaxFallSpeed = 2000.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Air|Fast Fall")
	bool bFastFall = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Air|Fast Fall", meta = (ClampMin = "0", EditCondition = "bFastFall"))
	float FastFallGravityMultiplier = 2.f;

	/** Replaces MaxFallSpeed while fast-falling. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Air|Fast Fall", meta = (ClampMin = "0", EditCondition = "bFastFall"))
	float FastFallMaxSpeed = 2800.f;

	// ---------------- Jump chain / air jumps ----------------

	/** Single / double / triple jump: jumping again soon after landing, at speed, goes higher each stage. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Jump|Chain")
	bool bJumpChain = false;

	/** Time after landing during which the next jump advances the chain. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Jump|Chain", meta = (ClampMin = "0", EditCondition = "bJumpChain"))
	float JumpChainWindow = 0.2f;

	/** Horizontal ground speed required to advance the chain. A standing re-jump restarts at stage 0. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Jump|Chain", meta = (ClampMin = "0", EditCondition = "bJumpChain"))
	float JumpChainMinGroundSpeed = 300.f;

	/** Upward speed per chain stage; the number of entries is the chain length. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Jump|Chain", meta = (EditCondition = "bJumpChain"))
	TArray<float> JumpChainVelocities = { 700.f, 850.f, 1050.f };

	/** Extra jumps allowed in the air before landing (1 = double jump). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Jump|Air Jumps", meta = (ClampMin = "0"))
	int32 MaxAirJumps = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Jump|Air Jumps", meta = (ClampMin = "0"))
	float AirJumpVelocity = 650.f;

	// ---------------- Wall kick / slide ----------------

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wall|Kick")
	bool bWallKick = true;

	/** After touching a wall in the air, a jump within this time kicks off it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wall|Kick", meta = (ClampMin = "0", EditCondition = "bWallKick"))
	float WallKickWindow = 0.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wall|Kick", meta = (ClampMin = "0", EditCondition = "bWallKick"))
	float WallKickUpVelocity = 800.f;

	/** Minimum speed directly away from the wall after a kick, whatever the incoming angle. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wall|Kick", meta = (ClampMin = "0", EditCondition = "bWallKick"))
	float WallKickMinAwaySpeed = 400.f;

	/** Minimum total horizontal speed after a kick. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wall|Kick", meta = (ClampMin = "0", EditCondition = "bWallKick"))
	float WallKickMinHorizontalSpeed = 500.f;

	/** Horizontal speed into the wall required when contact began (0 = brushing a wall is enough). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wall|Kick", meta = (ClampMin = "0", EditCondition = "bWallKick"))
	float WallKickMinIncomingSpeed = 0.f;

	/** The same wall cannot be kicked again for this long, so one press never kicks twice. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wall|Kick", meta = (ClampMin = "0", EditCondition = "bWallKick"))
	float WallKickLockout = 0.2f;

	/** A wall kick refills the air jumps (common in precision platformers). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wall|Kick", meta = (EditCondition = "bWallKick"))
	bool bWallKickRestoresAirJumps = true;

	/** Turns the actor to face away from the wall on a kick. Leave off for ALS, which owns rotation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wall|Kick", meta = (EditCondition = "bWallKick"))
	bool bWallKickFaceAway = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wall|Slide")
	bool bWallSlide = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wall|Slide", meta = (ClampMin = "0", EditCondition = "bWallSlide"))
	float WallSlideMaxFallSpeed = 300.f;

	/** Slide only while steering into the wall; otherwise touching it is enough. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wall|Slide", meta = (EditCondition = "bWallSlide"))
	bool bWallSlideRequiresInput = true;

	/** How far beyond the capsule the wall probe reaches (also grows with speed). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wall", meta = (ClampMin = "0"))
	float WallProbeDistance = 12.f;

	/** A surface counts as a wall when |normal.Z| is at most this (0.3 ~ within 17 degrees of vertical). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wall", meta = (ClampMin = "0", ClampMax = "1"))
	float WallMaxNormalZ = 0.3f;

	// ---------------- Ledge grab ----------------

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ledge")
	bool bLedgeGrab = false;

	/** Forward reach beyond the capsule radius for finding the wall under a ledge. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ledge", meta = (ClampMin = "0", EditCondition = "bLedgeGrab"))
	float LedgeReach = 30.f;

	/** Ledge top height band relative to the capsule centre. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ledge", meta = (EditCondition = "bLedgeGrab"))
	float LedgeMinHeightAboveCenter = 30.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ledge", meta = (EditCondition = "bLedgeGrab"))
	float LedgeMaxHeightAboveCenter = 120.f;

	/** A ledge top steeper than this is not grabbable. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ledge", meta = (ClampMin = "0", ClampMax = "89", EditCondition = "bLedgeGrab"))
	float LedgeMaxSlopeAngle = 30.f;

	/** While hanging, the capsule centre sits this far below the ledge top. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ledge", meta = (ClampMin = "0", EditCondition = "bLedgeGrab"))
	float LedgeHangOffsetBelowTop = 70.f;

	/** Gap between capsule and wall while hanging. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ledge", meta = (ClampMin = "0", EditCondition = "bLedgeGrab"))
	float LedgeWallGap = 2.f;

	/** How far past the ledge edge the capsule edge stands after climbing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ledge", meta = (ClampMin = "0", EditCondition = "bLedgeGrab"))
	float LedgeClimbInset = 10.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ledge", meta = (ClampMin = "0.01", EditCondition = "bLedgeGrab"))
	float LedgeClimbDuration = 0.35f;

	/** After dropping, no regrab for this long (otherwise drop immediately re-grabs). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ledge", meta = (ClampMin = "0", EditCondition = "bLedgeGrab"))
	float LedgeRegrabCooldown = 0.4f;

	/** Grab only while rising slower than this (negative = only while falling). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ledge", meta = (EditCondition = "bLedgeGrab"))
	float LedgeMaxUpSpeedToGrab = 150.f;

	/** Jump while hanging climbs up; otherwise it jumps straight up off the ledge. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ledge", meta = (EditCondition = "bLedgeGrab"))
	bool bLedgeJumpClimbs = true;

	/** Turn the actor to face the wall on grab. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ledge", meta = (EditCondition = "bLedgeGrab"))
	bool bLedgeFaceWall = true;

	// ---------------- Ground pound / long jump ----------------

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ground Pound")
	bool bGroundPound = false;

	/** Mid-air freeze before the drop. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ground Pound", meta = (ClampMin = "0", EditCondition = "bGroundPound"))
	float GroundPoundHangTime = 0.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ground Pound", meta = (ClampMin = "0", EditCondition = "bGroundPound"))
	float GroundPoundSpeed = 2500.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Long Jump")
	bool bLongJump = false;

	/** Ground speed required for crouch + jump to become a long jump. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Long Jump", meta = (ClampMin = "0", EditCondition = "bLongJump"))
	float LongJumpMinGroundSpeed = 350.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Long Jump", meta = (ClampMin = "0", EditCondition = "bLongJump"))
	float LongJumpHorizontalSpeed = 1300.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Long Jump", meta = (ClampMin = "0", EditCondition = "bLongJump"))
	float LongJumpVelocity = 600.f;

	// ---------------- Corner correction ----------------

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Corner Correction")
	bool bCornerCorrection = true;

	/** Largest sideways nudge that may be applied to slip a rising head past a ceiling edge. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Corner Correction", meta = (ClampMin = "0", EditCondition = "bCornerCorrection"))
	float CornerCorrectionMaxNudge = 15.f;

	// ---------------- Moving platforms ----------------

	/**
	 * Jumps carry the velocity of the platform they leave. The movement component already imparts
	 * base velocity when it starts falling (bImpartBaseVelocityX/Y/Z); the layer corrects the result
	 * to exactly PlatformVelocityScale of the platform velocity, so it neither doubles nor depends on
	 * those flags.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Moving Platforms")
	bool bInheritPlatformVelocity = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Moving Platforms", meta = (EditCondition = "bInheritPlatformVelocity"))
	FVector PlatformVelocityScale = FVector(1.0, 1.0, 1.0);

	/** Only a rising platform adds vertical speed; a sinking one does not shorten the jump. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Moving Platforms", meta = (EditCondition = "bInheritPlatformVelocity"))
	bool bInheritPlatformUpwardOnly = true;

	/** Clamps every value into its legal range (windows non-negative, chain non-empty...). Called after any edit. */
	void Sanitize();

	/** Upward speed of chain stage Stage (clamped into the array), or JumpVelocity when the chain is off. */
	float GetGroundJumpVelocity(int32 Stage) const;

	int32 GetChainLength() const { return bJumpChain ? FMath::Max(1, JumpChainVelocities.Num()) : 1; }
};

/** One by-name override on top of a profile, replicated so remote clients run the same numbers. */
USTRUCT(BlueprintType)
struct UWPLATFORMER_API FUWPlatformerParamOverride
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Platformer")
	FName Name;

	/** Value in UE text-import form ("1.5", "true", "(700,850,1050)", "(X=1,Y=1,Z=0)"). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Platformer")
	FString Value;
};

/** Payload of every UW.Platformer.Event.* message and of OnPlatformerEvent. */
USTRUCT(BlueprintType)
struct UWPLATFORMER_API FUWPlatformerEventMessage
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Platformer")
	FGameplayTag EventTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Platformer")
	TObjectPtr<AActor> Actor = nullptr;

	/** Jump chain stage (0-based) for Jump, air jump index (1-based) for AirJump, otherwise 0. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Platformer")
	int32 Stage = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Platformer")
	FVector Location = FVector::ZeroVector;

	/** Wall normal for wall events, nudge for corner correction, launch velocity for jumps. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Platformer")
	FVector Direction = FVector::ZeroVector;
};
