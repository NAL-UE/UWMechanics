// Copyright NALWorlds Team. All Rights Reserved.
//
// Adapted from LockOnTarget (MIT, J1blCblu / Ivan Baktenkov) — see ThirdPartyLicenses/LockOnTarget-J1blCblu-MIT.txt
// and TargetSystem (MIT, Mickael Daniel) — see ThirdPartyLicenses/TargetSystem-mklabs-MIT.txt
//
// The weighted solver (distance / view-angle / priority factors, primary rejection pass then
// ranked secondary pass), the screen-plane switch direction test and the input buffer come
// from LockOnTarget's WeightedTargetHandler and LockOnTargetComponent; the break-on-lost-sight
// delay, the axis threshold and the distance-based pitch formula come from TargetSystem's
// TargetSystemComponent. Here they are pulled out of the components into plain C++ so the
// whole selection policy can be tested without a world.

#pragma once

#include "CoreMinimal.h"
#include "UWTargetingTypes.generated.h"

class AActor;
class UUWLockOnComponent;

/** Why a lock ended. */
UENUM(BlueprintType)
enum class EUWTargetUnlockReason : uint8
{
	None             UMETA(Hidden),
	Manual           UMETA(ToolTip = "Unlock() / ToggleLock() / a scripted unlock."),
	OutOfRange       UMETA(ToolTip = "Target moved beyond MaxDistance * LostDistanceScale."),
	LineOfSightLost  UMETA(ToolTip = "Target stayed out of sight for longer than LostSightTimeout."),
	TargetDisabled   UMETA(ToolTip = "UUWTargetableComponent::SetTargetable(false)."),
	TargetDestroyed  UMETA(ToolTip = "Target actor / component ended play or was unregistered."),
	ServerRejected   UMETA(ToolTip = "The server refused the lock the client predicted."),
	LockDisabled     UMETA(ToolTip = "The lock-on component itself was disabled or ended play.")
};

/** Why a candidate was not eligible. Diagnostic only; scoring returns a negative score for any of these. */
UENUM(BlueprintType)
enum class EUWTargetRejectReason : uint8
{
	None,
	Disabled,
	OutOfRange,
	TooClose,
	BehindView,
	OutsideCone,
	NoLineOfSight,
	FilteredOut,
	AtCapacity,
	Self
};

UENUM(BlueprintType)
enum class EUWLockChangeType : uint8
{
	Locked,
	Unlocked,
	Switched
};

/** One lockable point on a target: a socket of the associated component plus an offset in actor space. */
USTRUCT(BlueprintType)
struct UWTARGETING_API FUWTargetPoint
{
	GENERATED_BODY()

	/** Socket / bone on the targetable's associated component. None = the component origin. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting")
	FName Socket = NAME_None;

	/** Offset applied in the owner's rotation frame (no scale), e.g. (0,0,60) for chest height. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting")
	FVector Offset = FVector::ZeroVector;
};

/** Payload broadcast on UW.Targeting.Message.LockChanged. */
USTRUCT(BlueprintType)
struct UWTARGETING_API FUWLockChangedMessage
{
	GENERATED_BODY()

	/** The actor that owns the lock-on component (pawn or controller). */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Targeting")
	TObjectPtr<AActor> Instigator = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Targeting")
	TObjectPtr<UUWLockOnComponent> LockOnComponent = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Targeting")
	TObjectPtr<AActor> PreviousTarget = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Targeting")
	TObjectPtr<AActor> NewTarget = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Targeting")
	int32 TargetPointIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Targeting")
	EUWLockChangeType ChangeType = EUWLockChangeType::Locked;

	/** Set when ChangeType == Unlocked. */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Targeting")
	EUWTargetUnlockReason UnlockReason = EUWTargetUnlockReason::None;
};

/**
 * Tuning for target selection. Each factor is normalised to [0,1] (1 = best) and the score is
 * their weighted mean, so the weights are relative and a score is always comparable to another.
 */
USTRUCT(BlueprintType)
struct UWTARGETING_API FUWTargetScoringParams
{
	GENERATED_BODY()

	/** Farthest lockable distance from the owner pivot. A targetable may override it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting", meta = (ClampMin = 100.0, Units = "cm"))
	float MaxDistance = 2000.f;

	/** Near clip: closer candidates are rejected (prevents locking onto something inside you). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting", meta = (ClampMin = 0.0, Units = "cm"))
	float MinDistance = 50.f;

	/** Half-angle of the acquisition cone around the view forward. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting", meta = (ClampMin = 1.0, ClampMax = 180.0, Units = "deg"))
	float ViewConeHalfAngle = 45.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting", meta = (ClampMin = 0.0))
	float DistanceWeight = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting", meta = (ClampMin = 0.0))
	float ViewAngleWeight = 0.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting", meta = (ClampMin = 0.0))
	float PriorityWeight = 0.25f;

	/** Require an unobstructed trace from the view origin to the target point. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting")
	bool bRequireLineOfSight = true;

	/** Cone used while switching: the camera faces the current target, so neighbours sit off-axis. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting|Switch", meta = (ClampMin = 1.0, ClampMax = 180.0, Units = "deg"))
	float SwitchConeHalfAngle = 80.f;

	/** Candidates whose screen-plane direction deviates more than this from the requested direction are ignored. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting|Switch", meta = (ClampMin = 1.0, ClampMax = 180.0, Units = "deg"))
	float SwitchMaxDirectionDeviation = 60.f;

	/** How strongly direction deviation inflates the screen distance when ranking switch candidates. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting|Switch", meta = (ClampMin = 0.0))
	float SwitchDeviationPenalty = 1.f;
};

/** The point of view a selection is made from. Angles are measured from Origin, distances from Pivot. */
struct UWTARGETING_API FUWTargetView
{
	FVector Origin = FVector::ZeroVector;
	FVector Pivot = FVector::ZeroVector;
	FVector Forward = FVector::ForwardVector;
	FVector Right = FVector::RightVector;
	FVector Up = FVector::UpVector;

	static FUWTargetView Make(const FVector& InOrigin, const FRotator& InRotation, const FVector& InPivot);
	static FUWTargetView Make(const FVector& InOrigin, const FRotator& InRotation) { return Make(InOrigin, InRotation, InOrigin); }
};

/** Everything the solver needs to know about one lockable point, already resolved from the world. */
struct UWTARGETING_API FUWTargetCandidate
{
	/** Caller-defined identity (stable across frames), used for exclusion and deterministic ties. */
	int32 Id = INDEX_NONE;
	FVector Location = FVector::ZeroVector;
	/** [0,1]; higher is preferred. */
	float Priority = 0.5f;
	/** > 0 replaces FUWTargetScoringParams::MaxDistance for this candidate. */
	float MaxDistanceOverride = 0.f;
	bool bEnabled = true;
	bool bHasLineOfSight = true;
	bool bPassesFilter = true;
	bool bHasCapacity = true;
};

/** Pure selection policy. No UObject, no world: everything here is unit-tested directly. */
struct UWTARGETING_API FUWTargetScoring
{
	/** Distance limit for a candidate after its override. */
	static float GetMaxDistance(const FUWTargetCandidate& Candidate, const FUWTargetScoringParams& Params);

	/**
	 * Score in [0,1] (higher = better) or -1 when the candidate is ineligible.
	 * @param bCheckLineOfSight  false lets a caller rank first and trace only the winners.
	 * @param ConeHalfAngleOverride  > 0 replaces Params.ViewConeHalfAngle (switching, soft-lock).
	 */
	static float Score(const FUWTargetCandidate& Candidate, const FUWTargetView& View, const FUWTargetScoringParams& Params,
	                   EUWTargetRejectReason* OutReason = nullptr, bool bCheckLineOfSight = true, float ConeHalfAngleOverride = -1.f);

	/** Indices (into Candidates) of every eligible candidate, best first. Ties: nearer first, then lower Id. */
	static TArray<int32> Rank(TConstArrayView<FUWTargetCandidate> Candidates, const FUWTargetView& View, const FUWTargetScoringParams& Params,
	                          bool bCheckLineOfSight = true, int32 ExcludeId = INDEX_NONE, float ConeHalfAngleOverride = -1.f);

	/** Index of the best candidate or INDEX_NONE. */
	static int32 SelectBest(TConstArrayView<FUWTargetCandidate> Candidates, const FUWTargetView& View, const FUWTargetScoringParams& Params,
	                        int32 ExcludeId = INDEX_NONE);

	/**
	 * Projects a world point onto the view's tangent plane at unit distance (x right, y up). This
	 * is screen space up to the projection's FOV scale, which is enough to compare directions and
	 * relative screen distances. Returns false for points at or behind the view plane.
	 */
	static bool ProjectToViewPlane(const FUWTargetView& View, const FVector& WorldLocation, FVector2D& OutPlane);

	/**
	 * The candidate to switch to from CurrentLocation in screen Direction ((1,0) right, (-1,0) left,
	 * (0,1) up). Candidates must be eligible under the switch cone and lie within
	 * SwitchMaxDirectionDeviation of Direction; among those the smallest screen distance wins,
	 * inflated by direction deviation. Returns INDEX_NONE when nothing lies that way.
	 */
	static int32 SelectSwitch(TConstArrayView<FUWTargetCandidate> Candidates, const FUWTargetView& View, const FUWTargetScoringParams& Params,
	                          const FVector& CurrentLocation, int32 CurrentId, const FVector2D& Direction);
};

/** Lock break policy, evaluated once per update while a target is held. */
struct UWTARGETING_API FUWLockBreakEvaluator
{
	/**
	 * @param AllowedDistance        already includes the lost-distance hysteresis scale.
	 * @param LostSightTimeout       seconds of continuous lost sight tolerated; <= 0 breaks immediately.
	 * @param InOutLostSightTime     accumulator owned by the caller; reset whenever sight returns.
	 * @return None to keep the lock, otherwise the reason it must end.
	 */
	static EUWTargetUnlockReason Evaluate(bool bTargetValid, bool bTargetEnabled, float Distance, float AllowedDistance,
	                                      bool bHasLineOfSight, float LostSightTimeout, float DeltaTime, float& InOutLostSightTime);
};

/** Settings for turning analog look input into discrete switch requests. */
USTRUCT(BlueprintType)
struct UWTARGETING_API FUWSwitchInputSettings
{
	GENERATED_BODY()

	/** Buffer magnitude (sum of clamped axis * seconds) that triggers a switch. Full deflection fills 1 per second. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting", meta = (ClampMin = 0.001))
	float Threshold = 0.08f;

	/** The buffer is emptied after this long without reaching the threshold, so slow drift never switches. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting", meta = (ClampMin = 0.01, Units = "s"))
	float BufferWindow = 0.2f;

	/** Minimum time between two switches. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting", meta = (ClampMin = 0.0, Units = "s"))
	float Cooldown = 0.25f;

	/** Per-axis input below this is treated as no input (stick noise). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting", meta = (ClampMin = 0.0))
	float DeadZone = 0.05f;

	/** After a switch, ignore input until the stick returns to rest — one flick, one switch. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting")
	bool bRequireReleaseBetweenSwitches = true;
};

/** Runtime state of the switch input buffer. */
struct UWTARGETING_API FUWSwitchInputGate
{
	FVector2D Buffer = FVector2D::ZeroVector;
	float WindowTime = 0.f;
	float CooldownRemaining = 0.f;
	bool bAwaitingRelease = false;

	/** Feeds one frame of input. Returns true and the normalised direction when a switch should fire. */
	bool Feed(const FUWSwitchInputSettings& Settings, const FVector2D& Input, float DeltaTime, FVector2D& OutDirection);
	void Reset();
};

/** Controller rotation math for a held lock. */
struct UWTARGETING_API FUWLockOnRotationMath
{
	/** Look-at rotation from ViewLocation to TargetLocation with PitchOffset applied and pitch clamped to [PitchMin, PitchMax]. Roll is 0. */
	static FRotator ComputeDesired(const FVector& ViewLocation, const FVector& TargetLocation, float PitchOffset, float PitchMin, float PitchMax);

	/**
	 * TargetSystem's distance pitch: (Distance * Coefficient + Offset) * -1, clamped. Close targets
	 * tilt the camera further down so the owner does not hide them.
	 */
	static float DistancePitchOffset(float Distance, float Coefficient, float Offset, float PitchMin, float PitchMax);

	/** Interpolates toward Desired; stays put inside SleepTolerance degrees so the camera does not jitter. Speed <= 0 snaps. */
	static FRotator Interp(const FRotator& Current, const FRotator& Desired, float DeltaTime, float Speed, float SleepToleranceDeg);
};
