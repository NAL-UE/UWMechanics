// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/EngineTypes.h"
#include "UWFighterMath.h"
#include "UWFighterRuleset.h"
#include "UWFighterTypes.h"
#include "UWFighterComponent.generated.h"

class UUWFighterMatchSubsystem;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FUWOnFighterHit, const FUWHitResult&, Result, AActor*, Attacker);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FUWOnFighterLaunched, FVector, LaunchVelocityCmPerSecond);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FUWOnFighterKO, AActor*, Killer, int32, StocksRemaining);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FUWOnFighterStateChanged, EUWFighterState, NewState, EUWFighterState, OldState);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FUWOnFighterRespawned);

/**
 * Makes any pawn (or plain actor) a platform fighter: percent, weight, stocks, hitlag,
 * knockback launch, hitstun, shield, KO and respawn.
 *
 * ── Simulation ──
 * The rules are frame-based, so the component runs its own fixed 60 Hz step (StepSimulation
 * accumulates real time; AdvanceFrames steps exactly). The launch is integrated here rather than
 * handed to UCharacterMovementComponent: the documented launch has a per-frame speed decay that
 * is separate from gravity, which no engine movement mode models. While launched, an owning
 * character's movement is switched off and the owner is swept through the world directly; when
 * the launch ends the movement component gets the body back in MOVE_Falling with the residual
 * fall speed.
 *
 * ── Hitlag ──
 * Victim and attacker are frozen with CustomTimeDilation (so animation and every other ticking
 * component of theirs freezes too). This component counts hitlag against the world's delta,
 * which ignores CustomTimeDilation, so it is never slowed by its own freeze.
 *
 * ── Authority ──
 * ApplyHit, KO and the simulation run on the server. Percent, stocks, state and shield replicate;
 * position replicates through the owner's normal movement replication. Clients mirror the hitlag
 * freeze from the replicated state so the impact reads the same on every screen.
 */
UCLASS(ClassGroup = (UWMechanics), BlueprintType, Blueprintable, meta = (BlueprintSpawnableComponent))
class UWPLATFORMFIGHTER_API UUWFighterComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UUWFighterComponent();

	// ---------------- Configuration ----------------

	/** Rules for this fighter. Falls back to the match subsystem's ruleset, then to the built-in
	 *  Ultimate-like preset. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter")
	TObjectPtr<UUWFighterRuleset> Ruleset;

	/** Heavier fighters take less knockback; 100 is the reference weight. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter", meta = (ClampMin = "1"))
	float Weight = 100.f;

	/** Game units per frame squared, on the fall channel during a launch. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter", meta = (ClampMin = "0"))
	float Gravity = 0.1f;

	/** Maximum fall speed, game units per frame. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter", meta = (ClampMin = "0"))
	float FallSpeed = 1.8f;

	/** Stocks outside a match (a match overrides this). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter", meta = (ClampMin = "1"))
	int32 DefaultStocks = 3;

	/** World direction that a stick's +X means. Side-view games keep the default; a free-camera
	 *  game updates it from the camera. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter")
	FVector PlaneRightAxis = FVector(0.f, 1.f, 0.f);

	/** Crouching (for crouch cancel). An owning ACharacter's bIsCrouched also counts. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter")
	bool bCrouching = false;

	/** Join the world's match subsystem on BeginPlay. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter")
	bool bAutoRegisterWithMatch = true;

	// ---------------- Events ----------------

	UPROPERTY(BlueprintAssignable, Category = "UW Mechanics|PlatformFighter")
	FUWOnFighterHit OnHit;

	UPROPERTY(BlueprintAssignable, Category = "UW Mechanics|PlatformFighter")
	FUWOnFighterLaunched OnLaunched;

	UPROPERTY(BlueprintAssignable, Category = "UW Mechanics|PlatformFighter")
	FUWOnFighterKO OnKO;

	UPROPERTY(BlueprintAssignable, Category = "UW Mechanics|PlatformFighter")
	FUWOnFighterStateChanged OnStateChanged;

	UPROPERTY(BlueprintAssignable, Category = "UW Mechanics|PlatformFighter")
	FUWOnFighterRespawned OnRespawned;

	// ---------------- Combat ----------------

	/**
	 * Server-side: runs the full rules for one hit. Shield absorbs it if held; otherwise percent
	 * goes up, both fighters freeze for hitlag, and the victim launches when hitlag ends.
	 * @param StickInput  victim's stick in the fighter plane (X along PlaneRightAxis, Y up),
	 *                    used for DI. The stick is read again at the end of hitlag.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "UW Mechanics|PlatformFighter")
	FUWHitResult ApplyHit(AActor* Attacker, const FUWFighterHitbox& Hitbox, FVector2D StickInput);

	/** Whether the owner may start an action (attack, jump, shield). */
	UFUNCTION(BlueprintPure, Category = "UW Mechanics|PlatformFighter")
	bool CanAct() const;

	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|PlatformFighter")
	void SetShieldHeld(bool bHeld);

	/** Feeds the victim's stick (DI and SDI). Forwards to the server from an owning client. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|PlatformFighter")
	void SetStickInput(FVector2D Stick);

	/** Freezes this fighter for the attacker side of hitlag. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "UW Mechanics|PlatformFighter")
	void FreezeForHitlag(int32 Frames);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "UW Mechanics|PlatformFighter")
	void GrantInvincibility(float Seconds);

	/** Server-side KO (normally called by AUWBlastZone). Credits the last attacker inside the
	 *  ruleset's credit window, takes a stock, and schedules the respawn. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "UW Mechanics|PlatformFighter")
	void KnockOut(AActor* Source);

	/** Puts the fighter back into play at Location with respawn invincibility. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "UW Mechanics|PlatformFighter")
	void RespawnAt(FVector Location);

	/** Fresh percent/shield/state and the given stocks (INDEX_NONE = infinite). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "UW Mechanics|PlatformFighter")
	void ResetForMatch(int32 InStocks);

	// ---------------- Simulation ----------------

	/** Accumulates real time and runs whole 60 Hz frames. Called from TickComponent. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|PlatformFighter")
	void StepSimulation(float DeltaSeconds);

	/** Runs exactly N frames (lockstep, replays, tests). */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|PlatformFighter")
	void AdvanceFrames(int32 Frames);

	// ---------------- Queries ----------------

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|PlatformFighter")
	float GetPercent() const { return Percent; }

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "UW Mechanics|PlatformFighter")
	void SetPercent(float NewPercent);

	/** INDEX_NONE when infinite. */
	UFUNCTION(BlueprintPure, Category = "UW Mechanics|PlatformFighter")
	int32 GetStocks() const { return Stocks; }

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "UW Mechanics|PlatformFighter")
	void SetStocks(int32 NewStocks) { Stocks = NewStocks; }

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|PlatformFighter")
	EUWFighterState GetFighterState() const { return State; }

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|PlatformFighter")
	bool IsInvincible() const { return InvincibleFramesRemaining > 0; }

	/** Out of stocks. */
	UFUNCTION(BlueprintPure, Category = "UW Mechanics|PlatformFighter")
	bool IsEliminated() const { return State == EUWFighterState::KO && Stocks == 0; }

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|PlatformFighter")
	float GetShieldHealth() const { return ShieldHealth; }

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|PlatformFighter")
	bool IsLaunched() const { return bLaunched; }

	/** Current launch + fall velocity in world cm per second. */
	UFUNCTION(BlueprintPure, Category = "UW Mechanics|PlatformFighter")
	FVector GetLaunchVelocity() const;

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|PlatformFighter")
	int32 GetHitlagFramesRemaining() const { return HitlagFramesRemaining; }

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|PlatformFighter")
	int32 GetHitstunFramesRemaining() const { return HitstunFramesRemaining; }

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|PlatformFighter")
	int32 GetShieldstunFramesRemaining() const { return ShieldState.ShieldstunFrames; }

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|PlatformFighter")
	int32 GetKOCount() const { return KOCount; }

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|PlatformFighter")
	int32 GetFallCount() const { return FallCount; }

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|PlatformFighter")
	bool IsGrounded() const;

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|PlatformFighter")
	bool IsCrouching() const;

	/** Stale multiplier this fighter's next use of MoveId would get. */
	UFUNCTION(BlueprintPure, Category = "UW Mechanics|PlatformFighter")
	float GetStaleMultiplier(FName MoveId) const;

	/** The rules in effect (own ruleset, else the match's, else the built-in default). */
	const FUWFighterRules& GetRules() const;

	/** The built-in fallback rules (Ultimate-like preset). */
	static const FUWFighterRules& GetDefaultRules();

	const FUWStaleMoveQueue& GetStaleQueue() const { return StaleQueue; }

	// UActorComponent
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	UPROPERTY(ReplicatedUsing = OnRep_State, BlueprintReadOnly, Category = "UW Mechanics|PlatformFighter")
	EUWFighterState State = EUWFighterState::Idle;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "UW Mechanics|PlatformFighter")
	float Percent = 0.f;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "UW Mechanics|PlatformFighter")
	int32 Stocks = 3;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "UW Mechanics|PlatformFighter")
	float ShieldHealth = 50.f;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "UW Mechanics|PlatformFighter")
	int32 KOCount = 0;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "UW Mechanics|PlatformFighter")
	int32 FallCount = 0;

	UFUNCTION()
	void OnRep_State(EUWFighterState OldState);

	UFUNCTION(Server, Unreliable)
	void ServerSetStickInput(FVector2D Stick);

private:
	void SimulateFrame();
	void BeginLaunch();
	void IntegrateLaunchFrame();
	void EndLaunch();
	void SetState(EUWFighterState NewState);
	void SetOwnerFrozen(bool bFrozen);
	void FreezeOtherActor(AActor* Other, int32 Frames);
	void ReleaseFrozenAttacker();
	void DisableOwnerMovement();
	void RestoreOwnerMovement(const FVector& VelocityCmPerSecond);
	bool MoveOwner(const FVector& DeltaCm, FHitResult& OutHit);
	bool HasAuthorityOver() const;
	bool IsOneVsOne() const;
	FVector ComputeAwayDirection(const AActor* Attacker) const;
	FVector2D StickToLaunchPlane(const FVector2D& Stick, const FVector& Away) const;
	UUWFighterMatchSubsystem* GetMatchSubsystem() const;
	void ReturnToNeutralState();

	// Frame counters (all at 60 Hz).
	int32 HitlagFramesRemaining = 0;
	int32 HitstunFramesRemaining = 0;
	int32 InvincibleFramesRemaining = 0;
	int32 RespawnFramesRemaining = 0;
	int32 AttackerFreezeFramesRemaining = 0;
	int64 SimFrame = 0;
	int64 LastHitFrame = MIN_int64;
	float FrameAccumulator = 0.f;

	// Pending launch (decided at impact, applied when hitlag ends).
	float PendingKnockback = 0.f;
	float PendingAngleDeg = 0.f;
	int32 PendingHitstunFrames = 0;
	bool bPendingTumble = false;
	float PendingSDIMultiplier = 1.f;
	bool bHasPendingLaunch = false;

	// Active launch, in game units per frame. LaunchAway is the world-space horizontal direction
	// the 2D launch plane's +X maps to.
	bool bLaunched = false;
	FVector2D LaunchVelocity2D = FVector2D::ZeroVector;
	float FallVelocity = 0.f;
	FVector LaunchAway = FVector::ForwardVector;

	// Input.
	FVector2D CurrentStick = FVector2D::ZeroVector;
	FVector2D PreviousStick = FVector2D::ZeroVector;
	bool bWantsShield = false;

	FUWShieldState ShieldState;
	FUWStaleMoveQueue StaleQueue;

	// Freeze bookkeeping.
	bool bOwnerFrozen = false;
	float SavedOwnerTimeDilation = 1.f;
	TWeakObjectPtr<AActor> FrozenAttacker;
	float FrozenAttackerSavedDilation = 1.f;
	int32 FrozenAttackerFramesRemaining = 0;

	// Owner movement handoff.
	bool bMovementDisabledByUs = false;

	TWeakObjectPtr<AActor> LastAttacker;
	FVector SpawnLocation = FVector::ZeroVector;
	bool bHasSpawnLocation = false;
	bool bRegisteredWithMatch = false;
};
