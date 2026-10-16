// Copyright NALWorlds Team. All Rights Reserved.
//
// Adapted from LockOnTarget (MIT, J1blCblu / Ivan Baktenkov) — see ThirdPartyLicenses/LockOnTarget-J1blCblu-MIT.txt
// (LockOnTargetComponent, WeightedTargetHandler, ControllerRotationExtension)
// and TargetSystem (MIT, Mickael Daniel) — see ThirdPartyLicenses/TargetSystem-mklabs-MIT.txt
// (TargetSystemComponent: toggle, axis switching, LOS break delay, rotation control flags).

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/EngineTypes.h"
#include "GameplayTagContainer.h"
#include "UWTargetingTypes.h"
#include "UWLockOnComponent.generated.h"

class AController;
class APawn;
class UUWTargetableComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FUWOnTargetLocked, AActor*, Target, UUWTargetableComponent*, Targetable);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FUWOnTargetUnlocked, AActor*, PreviousTarget, EUWTargetUnlockReason, Reason);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FUWOnTargetSwitched, AActor*, PreviousTarget, AActor*, NewTarget);

/** Replicated lock state. The actor is replicated rather than the component: actor references map reliably for any replicated actor, components only when stably named. */
USTRUCT()
struct UWTARGETING_API FUWReplicatedLock
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<AActor> Actor = nullptr;

	UPROPERTY()
	int32 PointIndex = INDEX_NONE;
};

/** How the controller is steered toward a held target. */
USTRUCT(BlueprintType)
struct UWTARGETING_API FUWLockOnRotationSettings
{
	GENERATED_BODY()

	/** Drive the owning controller's control rotation toward the target point (locally controlled owners only). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting")
	bool bControlRotation = true;

	/** Ignore look input while locked so the player cannot fight the camera. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting")
	bool bBlockLookInput = true;

	/** RInterpTo speed; <= 0 snaps. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting", meta = (ClampMin = 0.0))
	float InterpSpeed = 10.f;

	/** Added to the look-at pitch (negative looks a little down, keeping the owner in frame). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting", meta = (Units = "deg"))
	float PitchOffset = -10.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting", meta = (ClampMin = -89.0, ClampMax = 89.0, Units = "deg"))
	float PitchMin = -50.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting", meta = (ClampMin = -89.0, ClampMax = 89.0, Units = "deg"))
	float PitchMax = 30.f;

	/** Replace PitchOffset with TargetSystem's distance formula: (Distance * Coefficient + Offset) * -1, clamped to [PitchMin, PitchMax]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting")
	bool bAdjustPitchByDistance = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting", meta = (EditCondition = "bAdjustPitchByDistance"))
	float PitchDistanceCoefficient = -0.02f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting", meta = (EditCondition = "bAdjustPitchByDistance"))
	float PitchDistanceOffset = 20.f;

	/** No rotation update while within this many degrees of the desired rotation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting", meta = (ClampMin = 0.0, ClampMax = 10.0, Units = "deg"))
	float SleepTolerance = 0.5f;
};

/**
 * Zelda-style lock-on for any pawn (or its controller): ToggleLock() acquires the best
 * targetable by weighted score, SwitchLeft/Right or analog AddSwitchInput() hops between
 * targets in screen space, and the lock breaks on distance, sustained lost sight, or the
 * target being disabled/destroyed. While locked it can steer the control rotation and put a
 * character into strafe mode, restoring the original movement flags on unlock.
 *
 * Networking: the locally controlled owner decides and predicts; the server validates the
 * choice through Server_SetLockTarget, replicates it to everyone else, and corrects the owner
 * with Client_LockRejected when it disagrees.
 */
UCLASS(ClassGroup = (UWMechanics), meta = (BlueprintSpawnableComponent), HideCategories = (Activation, Cooking, Collision))
class UWTARGETING_API UUWLockOnComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UUWLockOnComponent();

	// ─────────── Configuration ───────────

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting")
	FUWTargetScoringParams Scoring;

	/** Targetables whose GetTargetTags() fail this query are ignored. Empty = accept all. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting")
	FGameplayTagQuery TargetFilter;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting")
	TEnumAsByte<ECollisionChannel> LineOfSightChannel = ECC_Visibility;

	/** Seconds of continuous lost sight before the lock breaks. <= 0 breaks on the first blocked trace. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting", meta = (Units = "s"))
	float LostSightTimeout = 2.f;

	/** Hysteresis: a held target breaks at MaxDistance * this, so it does not flicker at the acquisition edge. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting", meta = (ClampMin = 1.0))
	float LostDistanceScale = 1.1f;

	/** Extra slack the server allows over the client's distance before rejecting a lock (latency). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting|Network", meta = (ClampMin = 1.0))
	float ServerDistanceTolerance = 1.25f;

	/** When the held target is destroyed/disabled/lost, immediately try to lock the next best one. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting")
	bool bAutoLockNextOnTargetLost = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting")
	FUWSwitchInputSettings SwitchInput;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting")
	FUWLockOnRotationSettings Rotation;

	/**
	 * While locked, make an ACharacter owner face the controller (bOrientRotationToMovement off,
	 * bUseControllerDesiredRotation on) so it strafes around the target. Originals are restored on unlock.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Targeting")
	bool bStrafeWhileLocked = true;

	// ─────────── Events ───────────

	UPROPERTY(BlueprintAssignable, Category = "UW Mechanics|Targeting")
	FUWOnTargetLocked OnTargetLocked;

	UPROPERTY(BlueprintAssignable, Category = "UW Mechanics|Targeting")
	FUWOnTargetUnlocked OnTargetUnlocked;

	UPROPERTY(BlueprintAssignable, Category = "UW Mechanics|Targeting")
	FUWOnTargetSwitched OnTargetSwitched;

	// ─────────── Commands ───────────

	/** Unlocks if locked, otherwise acquires the best target. Returns true if a target is held afterwards. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Targeting")
	bool ToggleLock();

	/** Acquires the best-scoring visible target. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Targeting")
	bool TryLockBest();

	/**
	 * Locks a specific actor (scripted / Lua locks). Checks enabled, filter, capacity and range,
	 * but not the view cone or line of sight. PointIndex < 0 picks the best point.
	 */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Targeting")
	bool LockOnto(AActor* Target, int32 PointIndex = -1);

	/** Why LockOnto(Target) would fail, or None. */
	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Targeting")
	EUWTargetRejectReason CanLockOnto(AActor* Target) const;

	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Targeting")
	void Unlock();

	/** Switches to the nearest target in a screen-space direction ((1,0) right, (-1,0) left, (0,1) up). */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Targeting")
	bool SwitchTarget(FVector2D ScreenDirection);

	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Targeting")
	bool SwitchLeft() { return SwitchTarget(FVector2D(-1.0, 0.0)); }

	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Targeting")
	bool SwitchRight() { return SwitchTarget(FVector2D(1.0, 0.0)); }

	/** Feed look axis (stick or mouse delta, X = yaw right, Y = pitch up) every frame; flicks become switches. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Targeting")
	void AddSwitchInput(FVector2D LookAxis);

	/** Disabling releases the current target (LockDisabled) and refuses new locks. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Targeting")
	void SetLockEnabled(bool bEnabled);

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Targeting")
	bool IsLockEnabled() const { return bLockEnabled; }

	// ─────────── Soft lock / aim assist ───────────

	/**
	 * Best target inside a cone around the view forward without locking it — melee swing
	 * direction, projectile aim assist. Capacity is ignored (nothing is held).
	 */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Targeting")
	AActor* FindSoftTarget(float ConeHalfAngle, float Range, bool bRequireLineOfSight = true) const;

	/** FindSoftTarget that also returns the chosen point's world location. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Targeting")
	bool FindSoftTargetPoint(float ConeHalfAngle, float Range, bool bRequireLineOfSight, AActor*& OutTarget, FVector& OutPoint) const;

	// ─────────── Queries ───────────

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Targeting")
	bool IsLocked() const { return bIsLocked; }

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Targeting")
	AActor* GetTargetActor() const { return bIsLocked ? LockedActor.Get() : nullptr; }

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Targeting")
	UUWTargetableComponent* GetTargetComponent() const { return bIsLocked ? LockedTarget.Get() : nullptr; }

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Targeting")
	int32 GetTargetPointIndex() const { return IsLocked() ? LockedPointIndex : INDEX_NONE; }

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Targeting")
	FVector GetTargetPointLocation() const;

	/** UW.Targeting.State.Locked while a target is held. */
	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Targeting")
	FGameplayTagContainer GetLockStateTags() const;

	/** Why the most recent lock ended (None until the first unlock). */
	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Targeting")
	EUWTargetUnlockReason GetLastUnlockReason() const { return LastUnlockReason; }

	/** Seconds the current target has been continuously out of sight. */
	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Targeting")
	float GetLostSightTime() const { return LostSightTime; }

	/** The pawn this component steers: the owner if it is a pawn, else the owning controller's pawn. */
	APawn* GetOwnerPawn() const;
	AController* GetOwnerController() const;

	/** True where lock decisions are made: standalone, the locally controlled owner, or the server for AI / uncontrolled owners. */
	bool HasLocalControl() const;

	/** View the selection is made from. Override for custom cameras. */
	virtual FUWTargetView GetSelectionView() const;

	/**
	 * One lock-on update: switch input, break evaluation, rotation, debug draw. TickComponent
	 * calls this; it is public so headless tests (whose worlds never tick) can step it.
	 */
	void UpdateLockOn(float DeltaTime);

	/** Called by a held targetable that was disabled or is being destroyed. */
	void HandleTargetInvalidated(UUWTargetableComponent* Targetable, EUWTargetUnlockReason Reason);

	//~ UActorComponent
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	/** One candidate point paired with the component it came from. */
	struct FCandidateRef
	{
		TWeakObjectPtr<UUWTargetableComponent> Targetable;
		int32 PointIndex = INDEX_NONE;
	};

	/** Resolves every registered targetable point into solver candidates. LOS is left true; callers trace lazily. */
	void BuildCandidates(TArray<FUWTargetCandidate>& OutCandidates, TArray<FCandidateRef>& OutRefs, bool bIgnoreCapacity) const;

	/** First of Ranked (indices into Candidates) that passes the line-of-sight trace, or INDEX_NONE. */
	int32 PickFirstVisible(const TArray<int32>& Ranked, const TArray<FUWTargetCandidate>& Candidates, const TArray<FCandidateRef>& Refs,
	                       const FUWTargetView& View, bool bRequireLineOfSight) const;

	bool PassesFilter(const UUWTargetableComponent* Targetable) const;
	bool HasLineOfSight(const FVector& From, const FVector& To, const AActor* TargetActor) const;
	float GetDistanceToPoint(const FVector& Point) const;
	float GetAllowedHoldDistance(const UUWTargetableComponent* Targetable) const;

	/** Applies a new lock locally, and forwards it to the server when this is a remote owning client. */
	void RequestLock(UUWTargetableComponent* NewTarget, int32 PointIndex, EUWTargetUnlockReason ReasonIfClearing);

	/** The single place lock state changes: notifies targetables, movement/look state, delegates, message, replication. */
	void ApplyLock(UUWTargetableComponent* NewTarget, int32 PointIndex, EUWTargetUnlockReason ReasonIfClearing);

	void BeginLockedMode();
	void EndLockedMode();
	void ApplyControlRotation(float DeltaTime);
	void BroadcastLockMessage(AActor* Previous, AActor* New, EUWLockChangeType Type, EUWTargetUnlockReason Reason) const;
	void DrawDebug() const;

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_SetLockTarget(AActor* Target, int32 PointIndex);

	/** Server refused a lock the owner predicted. Applied only if the owner still holds RejectedTarget, so a later accepted switch is not undone. */
	UFUNCTION(Client, Reliable)
	void Client_LockRejected(AActor* RejectedTarget);

	/** Server-initiated change (Lua / server gameplay) for an owner the server does not control locally. */
	UFUNCTION(Client, Reliable)
	void Client_ForceLock(AActor* Target, int32 PointIndex, EUWTargetUnlockReason Reason);

	/** Lost the target for Reason: clear it (through the authority path) and optionally chain to the next. */
	void HandleLockLost(EUWTargetUnlockReason Reason);

	UFUNCTION()
	void OnRep_ReplicatedLock();

	UPROPERTY(Transient, ReplicatedUsing = OnRep_ReplicatedLock)
	FUWReplicatedLock ReplicatedLock;

private:
	/** Explicit flag: a weak pointer alone would make a garbage-collected target vanish without an unlock event. */
	bool bIsLocked = false;
	TWeakObjectPtr<UUWTargetableComponent> LockedTarget;
	TWeakObjectPtr<AActor> LockedActor;
	int32 LockedPointIndex = INDEX_NONE;
	float LostSightTime = 0.f;
	EUWTargetUnlockReason LastUnlockReason = EUWTargetUnlockReason::None;
	FVector2D PendingSwitchInput = FVector2D::ZeroVector;
	FUWSwitchInputGate SwitchGate;
	bool bLockEnabled = true;

	/** Saved before strafe / look changes so unlock restores exactly what was there. */
	bool bLockedModeActive = false;
	bool bSavedOrientRotationToMovement = false;
	bool bSavedUseControllerDesiredRotation = false;
	bool bSavedUseControllerRotationYaw = false;
	bool bSavedMovementFlags = false;
	bool bBlockedLookInput = false;
};
