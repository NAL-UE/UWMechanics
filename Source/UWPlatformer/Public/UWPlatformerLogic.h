// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

struct FHitResult;
struct FUWPlatformerSettings;

/**
 * The deterministic core of the platformer layer: timers, state machines and geometry that take
 * times and hit results as plain values. Nothing here touches a world, so every rule can be tested
 * exactly, and the component above is left with only "ask the world, feed the answer in".
 *
 * Times are seconds on any monotonic clock the caller owns (the component uses its own accumulated
 * tick time, so a hitch or time dilation never changes which frame a window closes on).
 */

/** Remembers a jump press for a short window so a press slightly before landing still jumps. */
struct UWPLATFORMER_API FUWJumpBuffer
{
	void Press(double Now) { PressTime = Now; bPending = true; }
	void Clear() { bPending = false; }

	/** Pending and pressed no more than Window seconds ago. Window 0 still accepts a same-instant press. */
	bool IsBuffered(double Now, float Window) const;

	/** IsBuffered, and if so clears the press so it is used exactly once. */
	bool Consume(double Now, float Window);

	bool HasPending() const { return bPending; }
	double GetPressTime() const { return PressTime; }

private:
	double PressTime = 0.0;
	bool bPending = false;
};

/** Grace period after walking off an edge in which a jump still counts as a ground jump. */
struct UWPLATFORMER_API FUWCoyoteTimer
{
	/** Call on the transition ground -> air. Leaving by our own jump must not arm it, or a jump would buy a second jump. */
	void OnLeftGround(double Now, bool bLeftByJump);
	void OnLanded() { bArmed = false; }
	void Consume() { bArmed = false; }

	bool CanJump(double Now, float Window) const;
	bool IsArmed() const { return bArmed; }

private:
	double LeftGroundTime = 0.0;
	bool bArmed = false;
};

/**
 * Single / double / triple jump. The next ground jump advances the chain only when it is taken
 * within Window seconds of landing from the previous chain jump, at MinSpeed or faster, and the
 * chain has stages left; anything else restarts at stage 0.
 */
struct UWPLATFORMER_API FUWJumpChain
{
	/** Stage the next ground jump should use (0-based, < NumStages). Does not change state. */
	int32 GetNextStage(double Now, float GroundSpeed, float Window, float MinSpeed, int32 NumStages) const;

	void OnJump(int32 Stage) { LastStage = Stage; bLandedSinceJump = false; }
	void OnLanded(double Now) { LandTime = Now; bLandedSinceJump = true; }

	/** A non-chain move (wall kick, ledge climb, ground pound) breaks the chain. */
	void Reset() { LastStage = INDEX_NONE; bLandedSinceJump = false; }

	int32 GetLastStage() const { return LastStage; }

private:
	int32 LastStage = INDEX_NONE;
	double LandTime = 0.0;
	bool bLandedSinceJump = false;
};

/** Variable jump height: releasing the button while rising cuts upward speed once, after a minimum hold. */
struct UWPLATFORMER_API FUWVariableJump
{
	void OnJump(double Now, bool bButtonHeld);
	void OnRelease() { bHeld = false; }
	void OnPress() { bHeld = true; }
	void Cancel() { bActive = false; }

	/**
	 * True exactly once per jump: when the button is up, MinHold has passed since the jump, and the
	 * character is still rising. Falling before the cut was due ends the jump without one.
	 */
	bool ConsumeCut(double Now, float MinHold, float VerticalSpeed);

	bool IsActive() const { return bActive; }
	bool IsHeld() const { return bHeld; }

private:
	double JumpTime = 0.0;
	bool bActive = false;
	bool bHeld = false;
};

/**
 * Wall kick timing. Contact is fed every air tick; a kick is allowed while in contact or within
 * Window seconds after contact ended, and not off the same wall again within Lockout seconds.
 */
struct UWPLATFORMER_API FUWWallKickWindow
{
	/**
	 * @param bContact    whether the wall probe hit a wall this tick
	 * @param Normal      wall normal (horizontal unit vector) when in contact
	 * @param Velocity    character velocity this tick; the one at contact start is what the kick reflects,
	 *                    because by the next tick the movement component has already slid it along the wall
	 */
	void UpdateContact(bool bContact, const FVector& Normal, const FVector& Velocity, double Now);

	bool CanKick(double Now, float Window, float Lockout, float MinIncomingSpeed) const;
	void OnKick(double Now);
	void Reset();

	bool IsInContact() const { return bInContact; }
	bool HasContact() const { return bHasContact; }
	const FVector& GetNormal() const { return Normal; }
	const FVector& GetContactVelocity() const { return ContactVelocity; }

	/** Horizontal speed into the wall at the moment contact began. */
	float GetIncomingSpeed() const;

	/**
	 * Velocity after a kick: the horizontal part of InVelocity reflected about the wall, then raised
	 * so it moves away from the wall at MinAwaySpeed or more and at MinHorizontalSpeed in total; the
	 * vertical part is replaced by UpVelocity.
	 */
	static FVector ComputeKickVelocity(const FVector& InVelocity, const FVector& WallNormal, float UpVelocity,
		float MinAwaySpeed, float MinHorizontalSpeed);

private:
	FVector Normal = FVector::ZeroVector;
	FVector ContactVelocity = FVector::ZeroVector;
	FVector LastKickNormal = FVector::ZeroVector;
	double LastContactTime = 0.0;
	double LastKickTime = -1.0e9;
	bool bInContact = false;
	bool bHasContact = false;
};

/** Inputs for ledge detection: the capsule plus the tunables that shape the probe. */
struct UWPLATFORMER_API FUWLedgeProbeParams
{
	FVector CapsuleCenter = FVector::ZeroVector;
	/** Direction to look for a ledge; only its horizontal part is used. */
	FVector Forward = FVector::ForwardVector;
	float CapsuleRadius = 34.f;
	float CapsuleHalfHeight = 88.f;
	float Reach = 30.f;
	float MinHeightAboveCenter = 30.f;
	float MaxHeightAboveCenter = 120.f;
	float MaxSlopeAngleDeg = 30.f;
	float MaxWallNormalZ = 0.3f;
	/** The wall must face the probe within this angle. */
	float MaxFacingAngleDeg = 50.f;
	float HangOffsetBelowTop = 70.f;
	float WallGap = 2.f;
	float ClimbInset = 10.f;
};

struct UWPLATFORMER_API FUWLedgeResult
{
	/** Ledge edge: on the wall plane at the height of the ledge top. */
	FVector LedgePoint = FVector::ZeroVector;
	/** Horizontal unit normal of the wall, pointing out toward the character. */
	FVector WallNormal = FVector::ZeroVector;
	/** Capsule centre while hanging. */
	FVector HangLocation = FVector::ZeroVector;
	/** Capsule centre standing on the ledge after a climb; the caller must check it is free. */
	FVector ClimbLocation = FVector::ZeroVector;
	float TopHeight = 0.f;
};

/**
 * Ledge geometry in two traces: a horizontal trace finds the wall below the ledge, a downward trace
 * just behind the wall surface finds the top. Evaluate judges both hits; the caller performs the
 * traces (whatever channel and shape it likes) and the final clearance overlap at ClimbLocation.
 */
struct UWPLATFORMER_API FUWLedgeGeometry
{
	/** Horizontal trace from the capsule centre, at a height just under the lowest accepted ledge. */
	static void GetWallTrace(const FUWLedgeProbeParams& Params, FVector& OutStart, FVector& OutEnd);

	/** Downward trace from above the highest accepted ledge to below the lowest, just behind the wall face. */
	static void GetTopTrace(const FUWLedgeProbeParams& Params, const FHitResult& WallHit, FVector& OutStart, FVector& OutEnd);

	/** How far behind the wall face the top trace runs (inside the ledge). */
	static float GetTopTraceInset(const FUWLedgeProbeParams& Params);

	/**
	 * @return true when WallHit is a grabbable wall facing the probe and TopHit a walkable top within
	 *         the height band. OutFailReason (optional) names the first rule that failed.
	 */
	static bool Evaluate(const FUWLedgeProbeParams& Params, const FHitResult& WallHit, const FHitResult& TopHit,
		FUWLedgeResult& OutResult, FString* OutFailReason = nullptr);

	/** Climb path: rise first (so the body clears the lip), then move onto the ledge. Alpha in [0,1]. */
	static FVector EvaluateClimbPath(const FVector& Start, const FVector& End, float Alpha, float RisePortion = 0.6f);
};

/** Celeste-style corner correction for a capsule whose top hemisphere clips a ceiling edge. */
struct UWPLATFORMER_API FUWCornerCorrection
{
	/**
	 * A capsule rising into ImpactPoint touches it with its upper hemisphere; it clears the edge once
	 * the edge is at least Radius from the capsule axis horizontally. The nudge is that remaining
	 * distance (+Skin), directed away from the edge.
	 *
	 * @return false when the hit is not above the capsule centre, is (nearly) dead centre - a flat
	 *         ceiling, which no nudge can clear - or needs more than MaxNudge.
	 */
	static bool ComputeNudge(const FVector& CapsuleCenter, float Radius, const FVector& ImpactPoint,
		float MaxNudge, float Skin, FVector& OutNudge);
};

/** Platform velocity inheritance and gravity shaping. */
struct UWPLATFORMER_API FUWPlatformerAirMath
{
	/**
	 * Correction to add after the movement component has already imparted AlreadyImparted on
	 * switching to falling, so the total equals the desired share of PlatformVelocity.
	 */
	static FVector ComputePlatformCorrection(const FVector& PlatformVelocity, const FVector& AlreadyImparted,
		const FVector& Scale, bool bUpwardOnlyZ);

	/** Gravity multiplier (on top of the base GravityScale) for this air tick. */
	static float ComputeGravityMultiplier(const FUWPlatformerSettings& Settings, float VerticalSpeed,
		bool bJumpHeld, bool bFastFall);

	/** Fall speed limit for this tick (positive number), or 0 for no limit. */
	static float ComputeFallSpeedCap(const FUWPlatformerSettings& Settings, bool bFastFall, bool bWallSliding);
};
