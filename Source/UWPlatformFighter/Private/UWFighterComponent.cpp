// Copyright NALWorlds Team. All Rights Reserved.

#include "UWFighterComponent.h"

#include "UWFighterMatchSubsystem.h"
#include "UWPlatformFighterModule.h"

#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Net/UnrealNetwork.h"

namespace UWFighterComponentPrivate
{
	constexpr float FrameSeconds = 1.f / FUWFighterMath::FramesPerSecond;

	/** Not zero: a few engine paths treat a zero dilation as "not ticking at all" and skip
	 *  bookkeeping a resumed actor then expects to have happened. A thousandth is frozen to
	 *  the eye. */
	constexpr float FrozenTimeDilation = 0.001f;

	/** Above this a blocking surface counts as floor when landing from a launch. */
	constexpr float FloorNormalZ = 0.7f;

	/** Longest real-time step taken in one go: a hitch must not turn into a burst of hundreds of
	 *  frames that teleports a launched fighter through the blast zone. */
	constexpr float MaxStepSeconds = 0.25f;
}

UUWFighterComponent::UUWFighterComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
	SetIsReplicatedByDefault(true);
}

// ---------------------------------------------------------------------------------------------
// Lifecycle
// ---------------------------------------------------------------------------------------------

void UUWFighterComponent::BeginPlay()
{
	Super::BeginPlay();

	if (AActor* Owner = GetOwner())
	{
		SpawnLocation = Owner->GetActorLocation();
		bHasSpawnLocation = true;
	}

	if (HasAuthorityOver())
	{
		Stocks = DefaultStocks;
		ShieldState = FUWShieldState();
		ShieldState.Health = GetRules().ShieldMaxHealth;
		ShieldHealth = ShieldState.Health;
	}

	if (bAutoRegisterWithMatch)
	{
		if (UUWFighterMatchSubsystem* Match = GetMatchSubsystem())
		{
			Match->RegisterFighter(this);
			bRegisteredWithMatch = true;
		}
	}
}

void UUWFighterComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// Never leave an actor stuck at a thousandth of normal speed because the fight ended
	// mid-hitlag.
	ReleaseFrozenAttacker();
	SetOwnerFrozen(false);

	if (bRegisteredWithMatch)
	{
		if (UUWFighterMatchSubsystem* Match = GetMatchSubsystem())
		{
			Match->UnregisterFighter(this);
		}
		bRegisteredWithMatch = false;
	}
	Super::EndPlay(EndPlayReason);
}

void UUWFighterComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	// DeltaTime here is scaled by the owner's CustomTimeDilation, which this component itself
	// sets to near zero during hitlag. The world delta is not, so hitlag still counts down.
	const UWorld* World = GetWorld();
	StepSimulation(World ? World->GetDeltaSeconds() : DeltaTime);
}

void UUWFighterComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UUWFighterComponent, State);
	DOREPLIFETIME(UUWFighterComponent, Percent);
	DOREPLIFETIME(UUWFighterComponent, Stocks);
	DOREPLIFETIME(UUWFighterComponent, ShieldHealth);
	DOREPLIFETIME(UUWFighterComponent, KOCount);
	DOREPLIFETIME(UUWFighterComponent, FallCount);
}

void UUWFighterComponent::OnRep_State(EUWFighterState OldState)
{
	// Clients do not simulate hitlag; they mirror the freeze so the impact reads the same.
	SetOwnerFrozen(State == EUWFighterState::Hitlag);
	OnStateChanged.Broadcast(State, OldState);
}

// ---------------------------------------------------------------------------------------------
// Rules / context
// ---------------------------------------------------------------------------------------------

const FUWFighterRules& UUWFighterComponent::GetDefaultRules()
{
	// Built on first use rather than at static init: the preset references native gameplay
	// tags, which are not registered yet while statics are constructed.
	static const FUWFighterRules Default = FUWFighterRules::MakePreset(EUWFighterRulesetPreset::UltimateLike);
	return Default;
}

const FUWFighterRules& UUWFighterComponent::GetRules() const
{
	if (Ruleset)
	{
		return Ruleset->Rules;
	}
	if (const UUWFighterMatchSubsystem* Match = GetMatchSubsystem())
	{
		if (const FUWFighterRules* Override = Match->GetRulesOverride())
		{
			return *Override;
		}
	}
	return GetDefaultRules();
}

UUWFighterMatchSubsystem* UUWFighterComponent::GetMatchSubsystem() const
{
	const UWorld* World = GetWorld();
	return World ? World->GetSubsystem<UUWFighterMatchSubsystem>() : nullptr;
}

bool UUWFighterComponent::HasAuthorityOver() const
{
	const AActor* Owner = GetOwner();
	return Owner && Owner->HasAuthority();
}

bool UUWFighterComponent::IsOneVsOne() const
{
	const UUWFighterMatchSubsystem* Match = GetMatchSubsystem();
	return Match && Match->IsOneVsOne();
}

bool UUWFighterComponent::IsCrouching() const
{
	if (bCrouching)
	{
		return true;
	}
	const ACharacter* Character = Cast<ACharacter>(GetOwner());
	return Character && Character->bIsCrouched;
}

bool UUWFighterComponent::IsGrounded() const
{
	if (bLaunched)
	{
		return false;
	}
	const AActor* Owner = GetOwner();
	if (!Owner)
	{
		return false;
	}
	if (const ACharacter* Character = Cast<ACharacter>(Owner))
	{
		if (const UCharacterMovementComponent* Movement = Character->GetCharacterMovement())
		{
			if (Movement->MovementMode != MOVE_None)
			{
				return Movement->IsMovingOnGround();
			}
		}
	}

	// Pawns without character movement: probe just below the bounds.
	const UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}
	FVector Origin, Extent;
	Owner->GetActorBounds(/*bOnlyCollidingComponents*/ true, Origin, Extent);
	const FVector Start = Owner->GetActorLocation();
	const FVector End = FVector(Start.X, Start.Y, Origin.Z - Extent.Z - 5.f);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(UWFighterGroundProbe), false, Owner);
	FHitResult Hit;
	return World->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params);
}

float UUWFighterComponent::GetStaleMultiplier(FName MoveId) const
{
	return StaleQueue.GetMultiplier(MoveId, GetRules());
}

FVector UUWFighterComponent::GetLaunchVelocity() const
{
	if (!bLaunched)
	{
		return FVector::ZeroVector;
	}
	const float Scale = GetRules().UnitToCm * FUWFighterMath::FramesPerSecond;
	return (LaunchAway * LaunchVelocity2D.X + FVector::UpVector * (LaunchVelocity2D.Y + FallVelocity)) * Scale;
}

FVector UUWFighterComponent::ComputeAwayDirection(const AActor* Attacker) const
{
	const AActor* Owner = GetOwner();
	if (Owner && Attacker && Attacker != Owner)
	{
		FVector Away = Owner->GetActorLocation() - Attacker->GetActorLocation();
		Away.Z = 0.f;
		if (Away.Normalize())
		{
			return Away;
		}
		// Stacked exactly on top of each other: the attacker's facing decides.
		FVector Facing = Attacker->GetActorForwardVector();
		Facing.Z = 0.f;
		if (Facing.Normalize())
		{
			return Facing;
		}
	}
	if (Owner)
	{
		// No attacker (stage hazard, script): knocked backwards.
		FVector Back = -Owner->GetActorForwardVector();
		Back.Z = 0.f;
		if (Back.Normalize())
		{
			return Back;
		}
	}
	return FVector::ForwardVector;
}

FVector2D UUWFighterComponent::StickToLaunchPlane(const FVector2D& Stick, const FVector& Away) const
{
	FVector Right = PlaneRightAxis;
	Right.Z = 0.f;
	if (!Right.Normalize())
	{
		Right = Away;
	}
	// The stick lives in screen space (right, up); DI lives in the launch plane (away, up).
	const FVector StickWorld = Right * Stick.X;
	return FVector2D(FVector::DotProduct(StickWorld, Away), Stick.Y);
}

// ---------------------------------------------------------------------------------------------
// Combat
// ---------------------------------------------------------------------------------------------

FUWHitResult UUWFighterComponent::ApplyHit(AActor* Attacker, const FUWFighterHitbox& Hitbox, FVector2D StickInput)
{
	FUWHitResult Result;
	Result.PercentAfter = Percent;

	if (!HasAuthorityOver() || State == EUWFighterState::KO || IsInvincible())
	{
		Result.bIgnored = true;
		return Result;
	}

	const FUWFighterRules& Rules = GetRules();
	UUWFighterComponent* AttackerFighter = Attacker ? Attacker->FindComponentByClass<UUWFighterComponent>() : nullptr;
	if (AttackerFighter == this)
	{
		AttackerFighter = nullptr;
	}
	const bool b1v1 = IsOneVsOne();

	const float Stale = AttackerFighter ? AttackerFighter->StaleQueue.GetMultiplier(Hitbox.MoveId, Rules) : 1.f;
	float Damage = Hitbox.Damage * Stale;
	if (b1v1 && Rules.bApply1v1Multipliers)
	{
		Damage *= Rules.OneVOneDamageMultiplier;
	}
	Result.StaleMultiplier = Stale;
	Result.Damage = Damage;

	// The stick at impact is the starting point for SDI; a fresh press after this triggers it.
	CurrentStick = StickInput;
	PreviousStick = StickInput;

	const bool bCrouch = IsCrouching();
	const int32 QueueLength = Rules.StaleReductions.Num();

	// ---- Shield ----
	if (State == EUWFighterState::Shield && !Hitbox.bUnblockable && !ShieldState.bBroken)
	{
		Result.bShielded = true;
		const bool bBroke = FUWFighterMath::ApplyShieldHit(ShieldState, Damage, Hitbox.ShieldDamage, Rules);
		ShieldHealth = ShieldState.Health;
		Result.ShieldstunFrames = bBroke ? 0 : ShieldState.ShieldstunFrames;
		Result.HitlagFrames = FMath::FloorToInt(
			FUWFighterMath::HitlagFrames(Damage, Hitbox.HitlagMultiplier, Hitbox.ElementTag, false, Rules) * Rules.ShieldHitlagMultiplier);

		if (AttackerFighter && Rules.bShieldHitsStale)
		{
			AttackerFighter->StaleQueue.Push(Hitbox.MoveId, QueueLength);
		}
		if (Attacker && Result.HitlagFrames > 0)
		{
			if (AttackerFighter)
			{
				AttackerFighter->FreezeForHitlag(Result.HitlagFrames);
			}
			else
			{
				FreezeOtherActor(Attacker, Result.HitlagFrames);
			}
		}
		if (bBroke)
		{
			Result.bShieldBroken = true;
			bWantsShield = false;
			SetState(EUWFighterState::ShieldBreak);
		}

		OnHit.Broadcast(Result, Attacker);
		if (UUWFighterMatchSubsystem* Match = GetMatchSubsystem())
		{
			Match->NotifyFighterHit(this, Attacker, Result);
		}
		return Result;
	}

	// ---- Body hit ----
	Result.bHit = true;
	Percent = FMath::Min(Percent + Damage, Rules.MaxPercent);
	Result.PercentAfter = Percent;

	FUWKnockbackInput KBIn;
	KBIn.PercentAfter = Percent;
	KBIn.Damage = Damage;
	KBIn.Weight = Weight;
	KBIn.KnockbackGrowth = Hitbox.KnockbackGrowth;
	KBIn.BaseKnockback = Hitbox.BaseKnockback;
	KBIn.bUseSetKnockback = Hitbox.bUseSetKnockback;
	KBIn.SetKnockback = Hitbox.SetKnockback;
	KBIn.bWeightIndependent = Hitbox.bWeightIndependent;
	KBIn.bCrouching = bCrouch;
	KBIn.AttackerPercent = AttackerFighter ? AttackerFighter->Percent : 0.f;
	KBIn.b1v1 = b1v1;
	const float KB = FUWFighterMath::ComputeKnockback(KBIn, Rules);

	const FVector Away = ComputeAwayDirection(Attacker);
	FVector2D AttackerVelocity2D = FVector2D::ZeroVector;
	if (Attacker)
	{
		// cm/s into game units per frame, expressed in the launch plane.
		const FVector V = Attacker->GetVelocity() / (Rules.UnitToCm * FUWFighterMath::FramesPerSecond);
		AttackerVelocity2D = FVector2D(FVector::DotProduct(V, Away), V.Z);
	}

	const float Angle = FUWFighterMath::ResolveLaunchAngle(Hitbox.AngleDeg, KB, IsGrounded(), AttackerVelocity2D, Rules);

	Result.Knockback = KB;
	Result.LaunchAngleDeg = Angle;
	Result.FinalAngleDeg = FUWFighterMath::ApplyDI(Angle, StickToLaunchPlane(StickInput, Away), Rules);
	Result.LaunchSpeed = FUWFighterMath::LaunchSpeed(KB, Rules);
	Result.HitstunFrames = FUWFighterMath::HitstunFrames(KB, Rules);
	Result.HitlagFrames = FUWFighterMath::HitlagFrames(Damage, Hitbox.HitlagMultiplier, Hitbox.ElementTag, bCrouch, Rules);
	Result.bTumble = FUWFighterMath::IsTumble(KB, Rules);

	if (AttackerFighter)
	{
		AttackerFighter->StaleQueue.Push(Hitbox.MoveId, QueueLength);
	}
	LastAttacker = Attacker;
	LastHitFrame = SimFrame;

	// A hit replaces whatever launch was in progress, as in the games: combos re-launch.
	bLaunched = false;
	LaunchVelocity2D = FVector2D::ZeroVector;
	FallVelocity = 0.f;
	LaunchAway = Away;
	bWantsShield = false;

	PendingKnockback = KB;
	PendingAngleDeg = Angle;
	PendingHitstunFrames = Result.HitstunFrames;
	bPendingTumble = Result.bTumble;
	PendingSDIMultiplier = Hitbox.SDIMultiplier;
	bHasPendingLaunch = true;

	HitlagFramesRemaining = Result.HitlagFrames;
	HitstunFramesRemaining = 0;
	DisableOwnerMovement();

	if (Attacker && Result.HitlagFrames > 0)
	{
		if (AttackerFighter)
		{
			AttackerFighter->FreezeForHitlag(Result.HitlagFrames);
		}
		else
		{
			FreezeOtherActor(Attacker, Result.HitlagFrames);
		}
	}

	if (HitlagFramesRemaining > 0)
	{
		SetOwnerFrozen(true);
		SetState(EUWFighterState::Hitlag);
	}
	else
	{
		BeginLaunch();
	}

	OnHit.Broadcast(Result, Attacker);
	if (UUWFighterMatchSubsystem* Match = GetMatchSubsystem())
	{
		Match->NotifyFighterHit(this, Attacker, Result);
	}
	return Result;
}

void UUWFighterComponent::BeginLaunch()
{
	if (!bHasPendingLaunch)
	{
		return;
	}
	bHasPendingLaunch = false;

	const FUWFighterRules& Rules = GetRules();
	// DI reads the stick as it is NOW, at the end of hitlag, not as it was at impact.
	const float FinalAngle = FUWFighterMath::ApplyDI(PendingAngleDeg, StickToLaunchPlane(CurrentStick, LaunchAway), Rules);
	LaunchVelocity2D = FUWFighterMath::LaunchVelocity2D(FinalAngle, PendingKnockback, Rules);
	FallVelocity = 0.f;
	bLaunched = !LaunchVelocity2D.IsNearlyZero();
	HitstunFramesRemaining = PendingHitstunFrames;

	if (HitstunFramesRemaining > 0)
	{
		SetState(bPendingTumble ? EUWFighterState::Tumble : EUWFighterState::Hitstun);
	}
	else
	{
		ReturnToNeutralState();
	}

	if (bLaunched)
	{
		OnLaunched.Broadcast(GetLaunchVelocity());
	}
	else if (HitstunFramesRemaining <= 0)
	{
		// Nothing to fly and nothing to wait for: give the body straight back.
		RestoreOwnerMovement(FVector::ZeroVector);
	}
}

bool UUWFighterComponent::CanAct() const
{
	switch (State)
	{
	case EUWFighterState::Idle:
	case EUWFighterState::Invincible:
	case EUWFighterState::Shield:
		return ShieldState.ShieldstunFrames == 0;
	default:
		return false;
	}
}

void UUWFighterComponent::SetShieldHeld(bool bHeld)
{
	bWantsShield = bHeld;
	if (!HasAuthorityOver())
	{
		return;
	}
	if (bHeld && CanAct() && State != EUWFighterState::Shield && !ShieldState.bBroken)
	{
		// Shielding gives up respawn invincibility, as raising a shield is an action.
		InvincibleFramesRemaining = 0;
		SetState(EUWFighterState::Shield);
	}
	// Releasing is resolved by the frame step, which keeps the shield up through shieldstun.
}

void UUWFighterComponent::SetStickInput(FVector2D Stick)
{
	if (HasAuthorityOver())
	{
		CurrentStick = Stick;
	}
	else
	{
		ServerSetStickInput(Stick);
	}
}

void UUWFighterComponent::ServerSetStickInput_Implementation(FVector2D Stick)
{
	// Clamp: a client must not get more DI than a fully tilted stick by sending a long vector.
	CurrentStick = Stick.GetClampedToMaxSize(1.0);
}

void UUWFighterComponent::FreezeForHitlag(int32 Frames)
{
	if (Frames <= 0 || !HasAuthorityOver())
	{
		return;
	}
	AttackerFreezeFramesRemaining = FMath::Max(AttackerFreezeFramesRemaining, Frames);
	SetOwnerFrozen(true);
}

void UUWFighterComponent::GrantInvincibility(float Seconds)
{
	if (!HasAuthorityOver())
	{
		return;
	}
	InvincibleFramesRemaining = FMath::Max(InvincibleFramesRemaining, FUWFighterMath::SecondsToFrames(Seconds));
	if (InvincibleFramesRemaining > 0 && State == EUWFighterState::Idle)
	{
		SetState(EUWFighterState::Invincible);
	}
}

void UUWFighterComponent::SetPercent(float NewPercent)
{
	if (HasAuthorityOver())
	{
		Percent = FMath::Clamp(NewPercent, 0.f, GetRules().MaxPercent);
	}
}

void UUWFighterComponent::KnockOut(AActor* Source)
{
	if (!HasAuthorityOver() || State == EUWFighterState::KO)
	{
		return;
	}
	const FUWFighterRules& Rules = GetRules();

	bLaunched = false;
	bHasPendingLaunch = false;
	LaunchVelocity2D = FVector2D::ZeroVector;
	FallVelocity = 0.f;
	HitlagFramesRemaining = 0;
	HitstunFramesRemaining = 0;
	InvincibleFramesRemaining = 0;
	bWantsShield = false;
	ReleaseFrozenAttacker();
	SetOwnerFrozen(false);
	DisableOwnerMovement();

	// Credit the KO to whoever last hit us, if that was recent enough to be "their" KO.
	AActor* Killer = nullptr;
	if (AActor* Last = LastAttacker.Get())
	{
		const int64 Window = FUWFighterMath::SecondsToFrames(Rules.KOCreditSeconds);
		if (SimFrame - LastHitFrame <= Window)
		{
			Killer = Last;
			if (UUWFighterComponent* KillerFighter = Last->FindComponentByClass<UUWFighterComponent>())
			{
				++KillerFighter->KOCount;
			}
		}
	}
	LastAttacker.Reset();

	++FallCount;
	if (Stocks > 0)
	{
		--Stocks;
	}
	SetState(EUWFighterState::KO);

	// Stocks == 0 is elimination; INDEX_NONE (infinite) always comes back.
	RespawnFramesRemaining = (Stocks == 0) ? 0 : FMath::Max(1, FUWFighterMath::SecondsToFrames(Rules.RespawnDelaySeconds));

	UE_LOG(LogUWPlatformFighter, Log, TEXT("%s KO'd by %s (source %s); stocks left %d"),
		*GetNameSafe(GetOwner()), *GetNameSafe(Killer), *GetNameSafe(Source), Stocks);

	OnKO.Broadcast(Killer, Stocks);
	if (UUWFighterMatchSubsystem* Match = GetMatchSubsystem())
	{
		Match->NotifyFighterKO(this, Killer);
	}
}

void UUWFighterComponent::RespawnAt(FVector Location)
{
	AActor* Owner = GetOwner();
	if (!Owner || !HasAuthorityOver())
	{
		return;
	}
	const FUWFighterRules& Rules = GetRules();

	Owner->SetActorLocation(Location, false, nullptr, ETeleportType::ResetPhysics);
	Percent = 0.f;
	ShieldState = FUWShieldState();
	ShieldState.Health = Rules.ShieldMaxHealth;
	ShieldHealth = ShieldState.Health;
	bLaunched = false;
	bHasPendingLaunch = false;
	LaunchVelocity2D = FVector2D::ZeroVector;
	FallVelocity = 0.f;
	HitlagFramesRemaining = 0;
	HitstunFramesRemaining = 0;
	RespawnFramesRemaining = 0;
	InvincibleFramesRemaining = FUWFighterMath::SecondsToFrames(Rules.RespawnInvincibilitySeconds);
	SetState(InvincibleFramesRemaining > 0 ? EUWFighterState::Invincible : EUWFighterState::Idle);
	RestoreOwnerMovement(FVector::ZeroVector);
	OnRespawned.Broadcast();
}

void UUWFighterComponent::ResetForMatch(int32 InStocks)
{
	if (!HasAuthorityOver())
	{
		return;
	}
	const FUWFighterRules& Rules = GetRules();
	Stocks = InStocks;
	Percent = 0.f;
	KOCount = 0;
	FallCount = 0;
	StaleQueue.Reset();
	ShieldState = FUWShieldState();
	ShieldState.Health = Rules.ShieldMaxHealth;
	ShieldHealth = ShieldState.Health;
	bLaunched = false;
	bHasPendingLaunch = false;
	LaunchVelocity2D = FVector2D::ZeroVector;
	FallVelocity = 0.f;
	HitlagFramesRemaining = 0;
	HitstunFramesRemaining = 0;
	InvincibleFramesRemaining = 0;
	RespawnFramesRemaining = 0;
	LastAttacker.Reset();
	ReleaseFrozenAttacker();
	SetOwnerFrozen(false);
	if (bMovementDisabledByUs)
	{
		RestoreOwnerMovement(FVector::ZeroVector);
	}
	SetState(EUWFighterState::Idle);
}

// ---------------------------------------------------------------------------------------------
// Frame step
// ---------------------------------------------------------------------------------------------

void UUWFighterComponent::StepSimulation(float DeltaSeconds)
{
	using namespace UWFighterComponentPrivate;

	FrameAccumulator += FMath::Clamp(DeltaSeconds, 0.f, MaxStepSeconds);
	while (FrameAccumulator + KINDA_SMALL_NUMBER >= FrameSeconds)
	{
		FrameAccumulator -= FrameSeconds;
		SimulateFrame();
	}
	FrameAccumulator = FMath::Max(0.f, FrameAccumulator);
}

void UUWFighterComponent::AdvanceFrames(int32 Frames)
{
	for (int32 Index = 0; Index < Frames; ++Index)
	{
		SimulateFrame();
	}
}

void UUWFighterComponent::ReturnToNeutralState()
{
	SetState(InvincibleFramesRemaining > 0 ? EUWFighterState::Invincible : EUWFighterState::Idle);
}

void UUWFighterComponent::SimulateFrame()
{
	if (!HasAuthorityOver())
	{
		return;
	}
	++SimFrame;
	const FUWFighterRules& Rules = GetRules();

	// ---- Attacker-side freezes ----
	if (AttackerFreezeFramesRemaining > 0 && --AttackerFreezeFramesRemaining == 0 && State != EUWFighterState::Hitlag)
	{
		SetOwnerFrozen(false);
	}
	if (FrozenAttackerFramesRemaining > 0 && --FrozenAttackerFramesRemaining == 0)
	{
		ReleaseFrozenAttacker();
	}

	// ---- KO / respawn ----
	if (State == EUWFighterState::KO)
	{
		if (RespawnFramesRemaining > 0 && --RespawnFramesRemaining == 0)
		{
			FVector Location = bHasSpawnLocation ? SpawnLocation : FVector::ZeroVector;
			if (const UUWFighterMatchSubsystem* Match = GetMatchSubsystem())
			{
				Match->GetRespawnLocation(this, Location);
			}
			RespawnAt(Location);
		}
		return;
	}

	// ---- Hitlag (with SDI) ----
	if (State == EUWFighterState::Hitlag)
	{
		const FVector2D SDI = FUWFighterMath::SDIStep(PreviousStick, CurrentStick, PendingSDIMultiplier, Rules);
		if (!SDI.IsNearlyZero())
		{
			// SDI is screen-space: the stick's X is along the plane's right axis.
			FVector Right = PlaneRightAxis;
			Right.Z = 0.f;
			Right.Normalize();
			FHitResult Hit;
			MoveOwner((Right * SDI.X + FVector::UpVector * SDI.Y) * Rules.UnitToCm, Hit);
		}
		PreviousStick = CurrentStick;

		if (--HitlagFramesRemaining <= 0)
		{
			HitlagFramesRemaining = 0;
			if (AttackerFreezeFramesRemaining <= 0)
			{
				SetOwnerFrozen(false);
			}
			BeginLaunch();
		}
		return;
	}

	// ---- Shield ----
	if (State == EUWFighterState::ShieldBreak)
	{
		FUWFighterMath::StepShield(ShieldState, false, Rules);
		if (!ShieldState.bBroken)
		{
			ReturnToNeutralState();
		}
	}
	else
	{
		const bool bHolding = State == EUWFighterState::Shield;
		if (FUWFighterMath::StepShield(ShieldState, bHolding, Rules))
		{
			bWantsShield = false;
			SetState(EUWFighterState::ShieldBreak);
		}
		else if (bHolding && !bWantsShield && ShieldState.ShieldstunFrames == 0)
		{
			ReturnToNeutralState();
		}
	}
	ShieldHealth = ShieldState.Health;

	// ---- Hitstun ----
	if (State == EUWFighterState::Hitstun || State == EUWFighterState::Tumble)
	{
		if (--HitstunFramesRemaining <= 0)
		{
			HitstunFramesRemaining = 0;
			ReturnToNeutralState();
		}
	}

	// ---- Invincibility ----
	if (InvincibleFramesRemaining > 0 && --InvincibleFramesRemaining == 0 && State == EUWFighterState::Invincible)
	{
		SetState(EUWFighterState::Idle);
	}

	// ---- Launch ----
	if (bLaunched)
	{
		IntegrateLaunchFrame();
	}

	PreviousStick = CurrentStick;
}

void UUWFighterComponent::IntegrateLaunchFrame()
{
	using namespace UWFighterComponentPrivate;
	const FUWFighterRules& Rules = GetRules();

	const FVector DeltaUnits = LaunchAway * LaunchVelocity2D.X + FVector::UpVector * (LaunchVelocity2D.Y + FallVelocity);
	FHitResult Hit;
	if (MoveOwner(DeltaUnits * Rules.UnitToCm, Hit) && Hit.bBlockingHit)
	{
		// Slide: drop the part of the launch driving into the surface.
		const FVector N = Hit.ImpactNormal.GetSafeNormal();
		FVector LaunchWorld = LaunchAway * LaunchVelocity2D.X + FVector::UpVector * LaunchVelocity2D.Y;
		const double Into = FVector::DotProduct(LaunchWorld, N);
		if (Into < 0.0)
		{
			LaunchWorld -= N * Into;
		}
		LaunchVelocity2D = FVector2D(FVector::DotProduct(LaunchWorld, LaunchAway), LaunchWorld.Z);
		if (N.Z > FloorNormalZ && FallVelocity < 0.f)
		{
			FallVelocity = 0.f;
		}
		else if (N.Z < -FloorNormalZ && FallVelocity > 0.f)
		{
			FallVelocity = 0.f;
		}
	}

	LaunchVelocity2D = FUWFighterMath::DecayLaunchVelocity(LaunchVelocity2D, Rules);
	FallVelocity = FUWFighterMath::StepFallSpeed(FallVelocity, Gravity, FallSpeed);

	const bool bStunned = State == EUWFighterState::Hitstun || State == EUWFighterState::Tumble;
	if (LaunchVelocity2D.IsNearlyZero() && !bStunned)
	{
		EndLaunch();
	}
}

void UUWFighterComponent::EndLaunch()
{
	const FUWFighterRules& Rules = GetRules();
	bLaunched = false;
	LaunchVelocity2D = FVector2D::ZeroVector;
	// Hand the residual fall speed to the movement component so the body keeps falling
	// smoothly instead of hovering for a frame.
	const FVector Residual = FVector::UpVector * FallVelocity * Rules.UnitToCm * FUWFighterMath::FramesPerSecond;
	FallVelocity = 0.f;
	RestoreOwnerMovement(Residual);
}

bool UUWFighterComponent::MoveOwner(const FVector& DeltaCm, FHitResult& OutHit)
{
	AActor* Owner = GetOwner();
	if (!Owner || DeltaCm.IsNearlyZero())
	{
		return false;
	}
	const FVector Target = Owner->GetActorLocation() + DeltaCm;
	Owner->SetActorLocation(Target, /*bSweep*/ true, &OutHit, ETeleportType::None);
	if (OutHit.bStartPenetrating)
	{
		// Starting inside geometry (spawned overlapping, or another body pushed into us): a
		// sweep would refuse to move at all and pin the fighter for the whole launch.
		Owner->SetActorLocation(Target, false, nullptr, ETeleportType::None);
		OutHit = FHitResult();
	}
	return true;
}

// ---------------------------------------------------------------------------------------------
// Freeze / movement handoff
// ---------------------------------------------------------------------------------------------

void UUWFighterComponent::SetState(EUWFighterState NewState)
{
	if (State == NewState)
	{
		return;
	}
	const EUWFighterState Old = State;
	State = NewState;
	OnStateChanged.Broadcast(NewState, Old);
}

void UUWFighterComponent::SetOwnerFrozen(bool bFrozen)
{
	AActor* Owner = GetOwner();
	if (!Owner || bFrozen == bOwnerFrozen)
	{
		return;
	}
	if (bFrozen)
	{
		SavedOwnerTimeDilation = Owner->CustomTimeDilation;
		Owner->CustomTimeDilation = UWFighterComponentPrivate::FrozenTimeDilation;
	}
	else
	{
		Owner->CustomTimeDilation = SavedOwnerTimeDilation;
	}
	bOwnerFrozen = bFrozen;
}

void UUWFighterComponent::FreezeOtherActor(AActor* Other, int32 Frames)
{
	if (!Other || Frames <= 0)
	{
		return;
	}
	if (FrozenAttacker.Get() != Other)
	{
		ReleaseFrozenAttacker();
		FrozenAttacker = Other;
		FrozenAttackerSavedDilation = Other->CustomTimeDilation;
		Other->CustomTimeDilation = UWFighterComponentPrivate::FrozenTimeDilation;
	}
	FrozenAttackerFramesRemaining = FMath::Max(FrozenAttackerFramesRemaining, Frames);
}

void UUWFighterComponent::ReleaseFrozenAttacker()
{
	if (AActor* Other = FrozenAttacker.Get())
	{
		Other->CustomTimeDilation = FrozenAttackerSavedDilation;
	}
	FrozenAttacker.Reset();
	FrozenAttackerFramesRemaining = 0;
}

void UUWFighterComponent::DisableOwnerMovement()
{
	if (bMovementDisabledByUs)
	{
		return;
	}
	if (ACharacter* Character = Cast<ACharacter>(GetOwner()))
	{
		if (UCharacterMovementComponent* Movement = Character->GetCharacterMovement())
		{
			Movement->StopMovementImmediately();
			Movement->DisableMovement();
			bMovementDisabledByUs = true;
		}
	}
}

void UUWFighterComponent::RestoreOwnerMovement(const FVector& VelocityCmPerSecond)
{
	if (!bMovementDisabledByUs)
	{
		return;
	}
	bMovementDisabledByUs = false;
	if (ACharacter* Character = Cast<ACharacter>(GetOwner()))
	{
		if (UCharacterMovementComponent* Movement = Character->GetCharacterMovement())
		{
			Movement->SetMovementMode(MOVE_Falling);
			Movement->Velocity = VelocityCmPerSecond;
		}
	}
}
