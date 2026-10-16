// Copyright NALWorlds Team. All Rights Reserved.
//
// Adapted from LockOnTarget (MIT, J1blCblu / Ivan Baktenkov) — see ThirdPartyLicenses/LockOnTarget-J1blCblu-MIT.txt
// and TargetSystem (MIT, Mickael Daniel) — see ThirdPartyLicenses/TargetSystem-mklabs-MIT.txt

#include "UWLockOnComponent.h"
#include "UWTargetableComponent.h"
#include "UWTargetingLog.h"
#include "UWTargetingSubsystem.h"
#include "UWTargetingTags.h"

#include "CollisionQueryParams.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/SpringArmComponent.h"
#include "HAL/IConsoleManager.h"
#include "Net/UnrealNetwork.h"

namespace UWTargetingPrivate
{
	static TAutoConsoleVariable<int32> CVarTargetingDebug(
		TEXT("uw.targeting.debug"),
		0,
		TEXT("Lock-on debug draw. 0 = off, 1 = current target, 2 = also every candidate point (green eligible, red rejected)."),
		ECVF_Cheat);
}

UUWLockOnComponent::UUWLockOnComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	// After movement, before the spring arm / camera manager read the control rotation.
	PrimaryComponentTick.TickGroup = TG_PostPhysics;
	SetIsReplicatedByDefault(true);
}

void UUWLockOnComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	// The owner predicts its own lock; everyone else follows the server.
	DOREPLIFETIME_CONDITION(UUWLockOnComponent, ReplicatedLock, COND_SkipOwner);
}

void UUWLockOnComponent::BeginPlay()
{
	Super::BeginPlay();

	// ControllerRotationExtension: tick before the spring arm so it reads this frame's rotation.
	if (APawn* Pawn = GetOwnerPawn())
	{
		if (USpringArmComponent* SpringArm = Pawn->FindComponentByClass<USpringArmComponent>())
		{
			SpringArm->PrimaryComponentTick.AddPrerequisite(this, PrimaryComponentTick);
		}
	}
}

void UUWLockOnComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (bIsLocked)
	{
		// Local only: an RPC during teardown would go nowhere useful.
		ApplyLock(nullptr, INDEX_NONE, EUWTargetUnlockReason::LockDisabled);
	}
	if (APawn* Pawn = GetOwnerPawn())
	{
		if (USpringArmComponent* SpringArm = Pawn->FindComponentByClass<USpringArmComponent>())
		{
			SpringArm->PrimaryComponentTick.RemovePrerequisite(this, PrimaryComponentTick);
		}
	}
	Super::EndPlay(EndPlayReason);
}

void UUWLockOnComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	UpdateLockOn(DeltaTime);
}

// ─────────────────────────────── Ownership / view ───────────────────────────────

APawn* UUWLockOnComponent::GetOwnerPawn() const
{
	AActor* Owner = GetOwner();
	if (APawn* Pawn = Cast<APawn>(Owner))
	{
		return Pawn;
	}
	if (const AController* Controller = Cast<AController>(Owner))
	{
		return Controller->GetPawn();
	}
	return nullptr;
}

AController* UUWLockOnComponent::GetOwnerController() const
{
	AActor* Owner = GetOwner();
	if (AController* Controller = Cast<AController>(Owner))
	{
		return Controller;
	}
	if (const APawn* Pawn = Cast<APawn>(Owner))
	{
		return Pawn->GetController();
	}
	return nullptr;
}

bool UUWLockOnComponent::HasLocalControl() const
{
	const AActor* Owner = GetOwner();
	if (!Owner)
	{
		return false;
	}
	if (GetNetMode() == NM_Standalone)
	{
		return true;
	}
	if (const AController* Controller = Cast<AController>(Owner))
	{
		return Controller->IsLocalController();
	}
	if (const APawn* Pawn = Cast<APawn>(Owner))
	{
		// AI controllers are local on the server; an unpossessed pawn is decided by its authority.
		return Pawn->GetController() ? Pawn->IsLocallyControlled() : Pawn->HasAuthority();
	}
	return Owner->HasAuthority();
}

FUWTargetView UUWLockOnComponent::GetSelectionView() const
{
	FVector Location = FVector::ZeroVector;
	FRotator ViewRotation = FRotator::ZeroRotator;
	const AActor* Owner = GetOwner();
	const APawn* Pawn = GetOwnerPawn();

	if (const AController* Controller = GetOwnerController())
	{
		Controller->GetPlayerViewPoint(Location, ViewRotation);
	}
	else if (Pawn)
	{
		Pawn->GetActorEyesViewPoint(Location, ViewRotation);
	}
	else if (Owner)
	{
		Owner->GetActorEyesViewPoint(Location, ViewRotation);
	}

	const FVector Pivot = Pawn ? Pawn->GetActorLocation() : (Owner ? Owner->GetActorLocation() : Location);
	return FUWTargetView::Make(Location, ViewRotation, Pivot);
}

FVector UUWLockOnComponent::GetTargetPointLocation() const
{
	const UUWTargetableComponent* Target = GetTargetComponent();
	return Target ? Target->GetTargetPointLocation(LockedPointIndex) : FVector::ZeroVector;
}

FGameplayTagContainer UUWLockOnComponent::GetLockStateTags() const
{
	FGameplayTagContainer Tags;
	if (bIsLocked)
	{
		Tags.AddTag(UWTargetingTags::State_Locked);
	}
	return Tags;
}

// ─────────────────────────────── Candidates ───────────────────────────────

bool UUWLockOnComponent::PassesFilter(const UUWTargetableComponent* Targetable) const
{
	// An empty FGameplayTagQuery matches nothing, which would make "no filter" mean "no targets".
	return TargetFilter.IsEmpty() || TargetFilter.Matches(Targetable->GetTargetTags());
}

float UUWLockOnComponent::GetDistanceToPoint(const FVector& Point) const
{
	const APawn* Pawn = GetOwnerPawn();
	const AActor* Pivot = Pawn ? static_cast<const AActor*>(Pawn) : GetOwner();
	return Pivot ? static_cast<float>(FVector::Dist(Pivot->GetActorLocation(), Point)) : 0.f;
}

float UUWLockOnComponent::GetAllowedHoldDistance(const UUWTargetableComponent* Targetable) const
{
	const float Base = (Targetable && Targetable->MaxLockDistanceOverride > 0.f) ? Targetable->MaxLockDistanceOverride : Scoring.MaxDistance;
	return Base * FMath::Max(LostDistanceScale, 1.f);
}

bool UUWLockOnComponent::HasLineOfSight(const FVector& From, const FVector& To, const AActor* TargetActor) const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}
	FCollisionQueryParams Params(SCENE_QUERY_STAT(UWTargetingLineOfSight), /*bTraceComplex*/ false);
	Params.AddIgnoredActor(GetOwner());
	if (const APawn* Pawn = GetOwnerPawn())
	{
		Params.AddIgnoredActor(Pawn);
	}
	if (TargetActor)
	{
		Params.AddIgnoredActor(TargetActor);
	}
	FHitResult Hit;
	return !World->LineTraceSingleByChannel(Hit, From, To, LineOfSightChannel, Params);
}

void UUWLockOnComponent::BuildCandidates(TArray<FUWTargetCandidate>& OutCandidates, TArray<FCandidateRef>& OutRefs, bool bIgnoreCapacity) const
{
	OutCandidates.Reset();
	OutRefs.Reset();

	const UUWTargetingSubsystem* Subsystem = UUWTargetingSubsystem::Get(this);
	if (!Subsystem)
	{
		return;
	}

	const AActor* Owner = GetOwner();
	const APawn* Pawn = GetOwnerPawn();
	for (UUWTargetableComponent* Targetable : Subsystem->GetTargetables())
	{
		const AActor* TargetOwner = Targetable->GetOwner();
		if (!TargetOwner || TargetOwner == Owner || TargetOwner == Pawn)
		{
			continue;
		}

		const bool bEnabled = Targetable->IsTargetable();
		const bool bFilter = PassesFilter(Targetable);
		const bool bCapacity = bIgnoreCapacity || Targetable->HasCapacityFor(this);
		for (int32 Point = 0; Point < Targetable->GetNumTargetPoints(); ++Point)
		{
			FUWTargetCandidate& Candidate = OutCandidates.AddDefaulted_GetRef();
			Candidate.Id = OutRefs.Num();
			Candidate.Location = Targetable->GetTargetPointLocation(Point);
			Candidate.Priority = Targetable->Priority;
			Candidate.MaxDistanceOverride = Targetable->MaxLockDistanceOverride;
			Candidate.bEnabled = bEnabled;
			Candidate.bPassesFilter = bFilter;
			Candidate.bHasCapacity = bCapacity;
			Candidate.bHasLineOfSight = true;
			OutRefs.Add({ Targetable, Point });
		}
	}
}

int32 UUWLockOnComponent::PickFirstVisible(const TArray<int32>& Ranked, const TArray<FUWTargetCandidate>& Candidates, const TArray<FCandidateRef>& Refs,
                                           const FUWTargetView& View, bool bRequireLineOfSight) const
{
	// WeightedTargetHandler's secondary pass: rank on cheap factors, then trace in order and
	// stop at the first visible one, so a crowd costs one or two traces instead of N.
	for (const int32 Index : Ranked)
	{
		const UUWTargetableComponent* Targetable = Refs[Index].Targetable.Get();
		if (!Targetable)
		{
			continue;
		}
		if (!bRequireLineOfSight || HasLineOfSight(View.Origin, Candidates[Index].Location, Targetable->GetOwner()))
		{
			return Index;
		}
	}
	return INDEX_NONE;
}

// ─────────────────────────────── Commands ───────────────────────────────

bool UUWLockOnComponent::ToggleLock()
{
	if (bIsLocked)
	{
		Unlock();
		return false;
	}
	return TryLockBest();
}

bool UUWLockOnComponent::TryLockBest()
{
	if (!bLockEnabled || !HasLocalControl())
	{
		return false;
	}

	TArray<FUWTargetCandidate> Candidates;
	TArray<FCandidateRef> Refs;
	BuildCandidates(Candidates, Refs, /*bIgnoreCapacity*/ false);

	const FUWTargetView View = GetSelectionView();
	const TArray<int32> Ranked = FUWTargetScoring::Rank(Candidates, View, Scoring, /*bCheckLineOfSight*/ false);
	const int32 Best = PickFirstVisible(Ranked, Candidates, Refs, View, Scoring.bRequireLineOfSight);
	if (Best == INDEX_NONE)
	{
		return false;
	}

	RequestLock(Refs[Best].Targetable.Get(), Refs[Best].PointIndex, EUWTargetUnlockReason::Manual);
	return bIsLocked;
}

EUWTargetRejectReason UUWLockOnComponent::CanLockOnto(AActor* Target) const
{
	if (!bLockEnabled)
	{
		return EUWTargetRejectReason::Disabled;
	}
	if (!IsValid(Target))
	{
		return EUWTargetRejectReason::Disabled;
	}
	if (Target == GetOwner() || Target == GetOwnerPawn())
	{
		return EUWTargetRejectReason::Self;
	}
	const UUWTargetableComponent* Targetable = Target->FindComponentByClass<UUWTargetableComponent>();
	if (!Targetable || !Targetable->IsTargetable())
	{
		return EUWTargetRejectReason::Disabled;
	}
	if (!PassesFilter(Targetable))
	{
		return EUWTargetRejectReason::FilteredOut;
	}
	if (!Targetable->HasCapacityFor(this))
	{
		return EUWTargetRejectReason::AtCapacity;
	}

	const float MaxDistance = Targetable->MaxLockDistanceOverride > 0.f ? Targetable->MaxLockDistanceOverride : Scoring.MaxDistance;
	for (int32 Point = 0; Point < Targetable->GetNumTargetPoints(); ++Point)
	{
		if (GetDistanceToPoint(Targetable->GetTargetPointLocation(Point)) <= MaxDistance)
		{
			return EUWTargetRejectReason::None;
		}
	}
	return EUWTargetRejectReason::OutOfRange;
}

bool UUWLockOnComponent::LockOnto(AActor* Target, int32 PointIndex)
{
	if (CanLockOnto(Target) != EUWTargetRejectReason::None)
	{
		return false;
	}
	UUWTargetableComponent* Targetable = Target->FindComponentByClass<UUWTargetableComponent>();

	int32 Point = PointIndex;
	if (Point < 0)
	{
		// The point closest to where the view already looks: least camera travel.
		const FUWTargetView View = GetSelectionView();
		double BestDot = -2.0;
		Point = 0;
		for (int32 Index = 0; Index < Targetable->GetNumTargetPoints(); ++Index)
		{
			const FVector Direction = (Targetable->GetTargetPointLocation(Index) - View.Origin).GetSafeNormal();
			const double Dot = FVector::DotProduct(Direction, View.Forward);
			if (Dot > BestDot)
			{
				BestDot = Dot;
				Point = Index;
			}
		}
	}
	Point = FMath::Clamp(Point, 0, Targetable->GetNumTargetPoints() - 1);

	RequestLock(Targetable, Point, EUWTargetUnlockReason::Manual);
	return bIsLocked && LockedTarget.Get() == Targetable;
}

void UUWLockOnComponent::Unlock()
{
	if (bIsLocked)
	{
		RequestLock(nullptr, INDEX_NONE, EUWTargetUnlockReason::Manual);
	}
}

bool UUWLockOnComponent::SwitchTarget(FVector2D ScreenDirection)
{
	if (!bIsLocked || !bLockEnabled || !HasLocalControl())
	{
		return false;
	}

	TArray<FUWTargetCandidate> Candidates;
	TArray<FCandidateRef> Refs;
	BuildCandidates(Candidates, Refs, /*bIgnoreCapacity*/ false);

	const UUWTargetableComponent* Current = LockedTarget.Get();
	int32 CurrentId = INDEX_NONE;
	for (int32 Index = 0; Index < Refs.Num(); ++Index)
	{
		if (Refs[Index].Targetable.Get() == Current && Refs[Index].PointIndex == LockedPointIndex)
		{
			CurrentId = Candidates[Index].Id;
			break;
		}
	}

	// Trace only the candidates that already pass every cheap test under the switch cone.
	const FUWTargetView View = GetSelectionView();
	for (int32 Index = 0; Index < Candidates.Num(); ++Index)
	{
		FUWTargetCandidate& Candidate = Candidates[Index];
		if (Candidate.Id == CurrentId || !Scoring.bRequireLineOfSight)
		{
			continue;
		}
		if (FUWTargetScoring::Score(Candidate, View, Scoring, nullptr, /*bCheckLineOfSight*/ false, Scoring.SwitchConeHalfAngle) >= 0.f)
		{
			const UUWTargetableComponent* Targetable = Refs[Index].Targetable.Get();
			Candidate.bHasLineOfSight = Targetable && HasLineOfSight(View.Origin, Candidate.Location, Targetable->GetOwner());
		}
	}

	const int32 Chosen = FUWTargetScoring::SelectSwitch(Candidates, View, Scoring, GetTargetPointLocation(), CurrentId, ScreenDirection);
	if (Chosen == INDEX_NONE)
	{
		return false;
	}
	RequestLock(Refs[Chosen].Targetable.Get(), Refs[Chosen].PointIndex, EUWTargetUnlockReason::Manual);
	return true;
}

void UUWLockOnComponent::AddSwitchInput(FVector2D LookAxis)
{
	PendingSwitchInput += LookAxis;
}

void UUWLockOnComponent::SetLockEnabled(bool bEnabled)
{
	if (bLockEnabled == bEnabled)
	{
		return;
	}
	bLockEnabled = bEnabled;
	if (!bLockEnabled && bIsLocked)
	{
		RequestLock(nullptr, INDEX_NONE, EUWTargetUnlockReason::LockDisabled);
	}
}

// ─────────────────────────────── Soft lock ───────────────────────────────

AActor* UUWLockOnComponent::FindSoftTarget(float ConeHalfAngle, float Range, bool bRequireLineOfSight) const
{
	AActor* Target = nullptr;
	FVector Point;
	FindSoftTargetPoint(ConeHalfAngle, Range, bRequireLineOfSight, Target, Point);
	return Target;
}

bool UUWLockOnComponent::FindSoftTargetPoint(float ConeHalfAngle, float Range, bool bRequireLineOfSight, AActor*& OutTarget, FVector& OutPoint) const
{
	OutTarget = nullptr;
	OutPoint = FVector::ZeroVector;
	if (ConeHalfAngle <= 0.f || Range <= 0.f)
	{
		return false;
	}

	TArray<FUWTargetCandidate> Candidates;
	TArray<FCandidateRef> Refs;
	BuildCandidates(Candidates, Refs, /*bIgnoreCapacity*/ true);
	for (FUWTargetCandidate& Candidate : Candidates)
	{
		// The caller's range is the question being asked; a per-target lock distance is not.
		Candidate.MaxDistanceOverride = 0.f;
	}

	FUWTargetScoringParams Params = Scoring;
	Params.MaxDistance = Range;
	Params.MinDistance = FMath::Min(Params.MinDistance, Range);
	Params.ViewConeHalfAngle = FMath::Clamp(ConeHalfAngle, 1.f, 180.f);
	Params.bRequireLineOfSight = bRequireLineOfSight;

	const FUWTargetView View = GetSelectionView();
	const TArray<int32> Ranked = FUWTargetScoring::Rank(Candidates, View, Params, /*bCheckLineOfSight*/ false);
	const int32 Best = PickFirstVisible(Ranked, Candidates, Refs, View, bRequireLineOfSight);
	if (Best == INDEX_NONE)
	{
		return false;
	}
	OutTarget = Refs[Best].Targetable->GetOwner();
	OutPoint = Candidates[Best].Location;
	return OutTarget != nullptr;
}

// ─────────────────────────────── Update ───────────────────────────────

void UUWLockOnComponent::UpdateLockOn(float DeltaTime)
{
	const FVector2D Input = PendingSwitchInput;
	PendingSwitchInput = FVector2D::ZeroVector;

	if (!bIsLocked)
	{
		SwitchGate.Reset();
		DrawDebug();
		return;
	}

	if (HasLocalControl())
	{
		FVector2D Direction;
		if (SwitchGate.Feed(SwitchInput, Input, DeltaTime, Direction))
		{
			SwitchTarget(Direction);
		}

		UUWTargetableComponent* Target = LockedTarget.Get();
		const bool bValid = IsValid(Target) && IsValid(Target->GetOwner());
		const FVector Point = bValid ? Target->GetTargetPointLocation(LockedPointIndex) : FVector::ZeroVector;
		const FUWTargetView View = GetSelectionView();
		const bool bVisible = bValid && (!Scoring.bRequireLineOfSight || HasLineOfSight(View.Origin, Point, Target->GetOwner()));

		const EUWTargetUnlockReason Reason = FUWLockBreakEvaluator::Evaluate(
			bValid, bValid && Target->IsTargetable(), GetDistanceToPoint(Point), GetAllowedHoldDistance(Target),
			bVisible, LostSightTimeout, DeltaTime, LostSightTime);
		if (Reason != EUWTargetUnlockReason::None)
		{
			HandleLockLost(Reason);
			DrawDebug();
			return;
		}

		ApplyControlRotation(DeltaTime);
	}
	else if (GetOwner() && GetOwner()->HasAuthority())
	{
		// Server sanity for a remote owner: the client breaks its own locks, but a client that
		// never does must not keep gameplay-relevant lock state the server considers impossible.
		UUWTargetableComponent* Target = LockedTarget.Get();
		AActor* TargetActor = LockedActor.Get();
		if (!IsValid(Target)
			|| GetDistanceToPoint(Target->GetTargetPointLocation(LockedPointIndex)) > GetAllowedHoldDistance(Target) * ServerDistanceTolerance)
		{
			ApplyLock(nullptr, INDEX_NONE, IsValid(Target) ? EUWTargetUnlockReason::OutOfRange : EUWTargetUnlockReason::TargetDestroyed);
			Client_LockRejected(TargetActor);
		}
	}

	DrawDebug();
}

void UUWLockOnComponent::HandleLockLost(EUWTargetUnlockReason Reason)
{
	RequestLock(nullptr, INDEX_NONE, Reason);
	const UWorld* World = GetWorld();
	if (bAutoLockNextOnTargetLost && Reason != EUWTargetUnlockReason::Manual && Reason != EUWTargetUnlockReason::LockDisabled
		&& World && !World->bIsTearingDown)
	{
		TryLockBest();
	}
}

void UUWLockOnComponent::HandleTargetInvalidated(UUWTargetableComponent* Targetable, EUWTargetUnlockReason Reason)
{
	if (!bIsLocked || Targetable != LockedTarget.Get())
	{
		return;
	}
	if (HasLocalControl())
	{
		HandleLockLost(Reason);
	}
	else
	{
		// Server for a remote owner, or a simulated proxy: the owner reacts to the same event itself.
		ApplyLock(nullptr, INDEX_NONE, Reason);
	}
}

void UUWLockOnComponent::ApplyControlRotation(float DeltaTime)
{
	if (!Rotation.bControlRotation)
	{
		return;
	}
	AController* Controller = GetOwnerController();
	if (!Controller || !Controller->IsLocalController())
	{
		return;
	}

	const FUWTargetView View = GetSelectionView();
	const FVector Point = GetTargetPointLocation();
	const float PitchOffset = Rotation.bAdjustPitchByDistance
		? FUWLockOnRotationMath::DistancePitchOffset(GetDistanceToPoint(Point), Rotation.PitchDistanceCoefficient, Rotation.PitchDistanceOffset, Rotation.PitchMin, Rotation.PitchMax)
		: Rotation.PitchOffset;
	const FRotator Desired = FUWLockOnRotationMath::ComputeDesired(View.Origin, Point, PitchOffset, Rotation.PitchMin, Rotation.PitchMax);
	Controller->SetControlRotation(FUWLockOnRotationMath::Interp(Controller->GetControlRotation(), Desired, DeltaTime, Rotation.InterpSpeed, Rotation.SleepTolerance));
}

// ─────────────────────────────── State changes / network ───────────────────────────────

void UUWLockOnComponent::RequestLock(UUWTargetableComponent* NewTarget, int32 PointIndex, EUWTargetUnlockReason ReasonIfClearing)
{
	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}

	if (HasLocalControl())
	{
		ApplyLock(NewTarget, PointIndex, ReasonIfClearing);
		if (GetOwnerRole() == ROLE_AutonomousProxy)
		{
			Server_SetLockTarget(NewTarget ? NewTarget->GetOwner() : nullptr, NewTarget ? LockedPointIndex : INDEX_NONE);
		}
	}
	else if (Owner->HasAuthority())
	{
		// Server acting for a remote owner (Lua, server gameplay): apply and push it to the owner,
		// which would otherwise never hear about it because the property skips the owner.
		ApplyLock(NewTarget, PointIndex, ReasonIfClearing);
		Client_ForceLock(NewTarget ? NewTarget->GetOwner() : nullptr, NewTarget ? LockedPointIndex : INDEX_NONE, ReasonIfClearing);
	}
}

bool UUWLockOnComponent::Server_SetLockTarget_Validate(AActor* Target, int32 PointIndex)
{
	// Structural sanity only. Gameplay disagreement (range, capacity) is a correction, not a kick.
	return PointIndex >= INDEX_NONE && PointIndex < 1024;
}

void UUWLockOnComponent::Server_SetLockTarget_Implementation(AActor* Target, int32 PointIndex)
{
	if (!Target)
	{
		ApplyLock(nullptr, INDEX_NONE, EUWTargetUnlockReason::Manual);
		return;
	}

	UUWTargetableComponent* Targetable = Target->FindComponentByClass<UUWTargetableComponent>();
	bool bAccepted = bLockEnabled && Targetable && Targetable->IsTargetable()
		&& Target != GetOwner() && Target != GetOwnerPawn()
		&& PassesFilter(Targetable) && Targetable->HasCapacityFor(this);
	if (bAccepted)
	{
		const int32 Point = FMath::Clamp(PointIndex, 0, Targetable->GetNumTargetPoints() - 1);
		const float Distance = GetDistanceToPoint(Targetable->GetTargetPointLocation(Point));
		bAccepted = Distance <= GetAllowedHoldDistance(Targetable) * ServerDistanceTolerance;
		if (bAccepted)
		{
			ApplyLock(Targetable, Point, EUWTargetUnlockReason::Manual);
			return;
		}
	}

	UE_LOG(LogUWTargeting, Verbose, TEXT("%s: server rejected lock on %s"), *GetNameSafe(GetOwner()), *GetNameSafe(Target));
	if (bIsLocked)
	{
		ApplyLock(nullptr, INDEX_NONE, EUWTargetUnlockReason::ServerRejected);
	}
	Client_LockRejected(Target);
}

void UUWLockOnComponent::Client_LockRejected_Implementation(AActor* RejectedTarget)
{
	if (bIsLocked && LockedActor.Get() == RejectedTarget)
	{
		ApplyLock(nullptr, INDEX_NONE, EUWTargetUnlockReason::ServerRejected);
	}
}

void UUWLockOnComponent::Client_ForceLock_Implementation(AActor* Target, int32 PointIndex, EUWTargetUnlockReason Reason)
{
	UUWTargetableComponent* Targetable = Target ? Target->FindComponentByClass<UUWTargetableComponent>() : nullptr;
	ApplyLock(Targetable, PointIndex, Reason);
}

void UUWLockOnComponent::OnRep_ReplicatedLock()
{
	AActor* Target = ReplicatedLock.Actor;
	UUWTargetableComponent* Targetable = Target ? Target->FindComponentByClass<UUWTargetableComponent>() : nullptr;
	ApplyLock(Targetable, ReplicatedLock.PointIndex, EUWTargetUnlockReason::Manual);
}

void UUWLockOnComponent::ApplyLock(UUWTargetableComponent* NewTarget, int32 PointIndex, EUWTargetUnlockReason ReasonIfClearing)
{
	if (NewTarget && (!IsValid(NewTarget) || !IsValid(NewTarget->GetOwner())))
	{
		NewTarget = nullptr;
	}
	const int32 NewPoint = NewTarget ? FMath::Clamp(PointIndex, 0, NewTarget->GetNumTargetPoints() - 1) : INDEX_NONE;

	const bool bWasLocked = bIsLocked;
	UUWTargetableComponent* OldTarget = LockedTarget.Get();
	AActor* OldActor = LockedActor.Get();
	const int32 OldPoint = LockedPointIndex;

	if (bWasLocked == (NewTarget != nullptr) && OldTarget == NewTarget && OldPoint == NewPoint)
	{
		return;
	}

	AActor* NewActor = NewTarget ? NewTarget->GetOwner() : nullptr;
	bIsLocked = NewTarget != nullptr;
	LockedTarget = NewTarget;
	LockedActor = NewActor;
	LockedPointIndex = NewPoint;
	LostSightTime = 0.f;

	if (OldTarget && OldTarget != NewTarget)
	{
		// None marks "switched away" for the targetable; a real loss carries its reason.
		OldTarget->NotifyUnlocked(this, NewTarget ? EUWTargetUnlockReason::None : ReasonIfClearing);
	}
	if (NewTarget && NewTarget != OldTarget)
	{
		NewTarget->NotifyLocked(this, NewPoint);
	}

	if (GetOwner() && GetOwner()->HasAuthority())
	{
		ReplicatedLock.Actor = NewActor;
		ReplicatedLock.PointIndex = NewPoint;
	}

	if (!bWasLocked && bIsLocked)
	{
		BeginLockedMode();
		OnTargetLocked.Broadcast(NewActor, NewTarget);
		BroadcastLockMessage(nullptr, NewActor, EUWLockChangeType::Locked, EUWTargetUnlockReason::None);
	}
	else if (bWasLocked && !bIsLocked)
	{
		LastUnlockReason = ReasonIfClearing;
		EndLockedMode();
		OnTargetUnlocked.Broadcast(OldActor, ReasonIfClearing);
		BroadcastLockMessage(OldActor, nullptr, EUWLockChangeType::Unlocked, ReasonIfClearing);
	}
	else
	{
		OnTargetSwitched.Broadcast(OldActor, NewActor);
		BroadcastLockMessage(OldActor, NewActor, EUWLockChangeType::Switched, EUWTargetUnlockReason::None);
	}
}

void UUWLockOnComponent::BeginLockedMode()
{
	if (bLockedModeActive)
	{
		return;
	}
	bLockedModeActive = true;

	APawn* Pawn = GetOwnerPawn();
	if (bStrafeWhileLocked && Pawn)
	{
		if (UCharacterMovementComponent* Movement = Pawn->FindComponentByClass<UCharacterMovementComponent>())
		{
			bSavedOrientRotationToMovement = Movement->bOrientRotationToMovement;
			bSavedUseControllerDesiredRotation = Movement->bUseControllerDesiredRotation;
			bSavedUseControllerRotationYaw = Pawn->bUseControllerRotationYaw;
			bSavedMovementFlags = true;

			// Face the controller (smoothly, via RotationRate) instead of the velocity: strafing.
			Movement->bOrientRotationToMovement = false;
			Movement->bUseControllerDesiredRotation = true;
			Pawn->bUseControllerRotationYaw = false;
		}
	}

	if (Rotation.bBlockLookInput)
	{
		AController* Controller = GetOwnerController();
		if (Controller && Controller->IsLocalController())
		{
			Controller->SetIgnoreLookInput(true);
			bBlockedLookInput = true;
		}
	}
}

void UUWLockOnComponent::EndLockedMode()
{
	if (!bLockedModeActive)
	{
		return;
	}
	bLockedModeActive = false;

	if (bSavedMovementFlags)
	{
		if (APawn* Pawn = GetOwnerPawn())
		{
			if (UCharacterMovementComponent* Movement = Pawn->FindComponentByClass<UCharacterMovementComponent>())
			{
				Movement->bOrientRotationToMovement = bSavedOrientRotationToMovement;
				Movement->bUseControllerDesiredRotation = bSavedUseControllerDesiredRotation;
			}
			Pawn->bUseControllerRotationYaw = bSavedUseControllerRotationYaw;
		}
		bSavedMovementFlags = false;
	}

	if (bBlockedLookInput)
	{
		// SetIgnoreLookInput is a counter; undo exactly the one increment made on lock.
		if (AController* Controller = GetOwnerController())
		{
			Controller->SetIgnoreLookInput(false);
		}
		bBlockedLookInput = false;
	}
}

void UUWLockOnComponent::BroadcastLockMessage(AActor* Previous, AActor* New, EUWLockChangeType Type, EUWTargetUnlockReason Reason) const
{
	const UWorld* World = GetWorld();
	if (!World || !World->GetGameInstance() || !UGameplayMessageSubsystem::HasInstance(this))
	{
		return;
	}

	FUWLockChangedMessage Message;
	Message.Instigator = GetOwner();
	Message.LockOnComponent = const_cast<UUWLockOnComponent*>(this);
	Message.PreviousTarget = Previous;
	Message.NewTarget = New;
	Message.TargetPointIndex = bIsLocked ? LockedPointIndex : INDEX_NONE;
	Message.ChangeType = Type;
	Message.UnlockReason = Reason;
	UGameplayMessageSubsystem::Get(this).BroadcastMessage(UWTargetingTags::Message_LockChanged, Message);
}

void UUWLockOnComponent::DrawDebug() const
{
#if ENABLE_DRAW_DEBUG
	const int32 Level = UWTargetingPrivate::CVarTargetingDebug.GetValueOnGameThread();
	const UWorld* World = GetWorld();
	if (Level <= 0 || !World || !HasLocalControl())
	{
		return;
	}

	const FUWTargetView View = GetSelectionView();
	if (bIsLocked)
	{
		const FVector Point = GetTargetPointLocation();
		DrawDebugLine(World, View.Pivot, Point, FColor::Yellow, false, -1.f, 0, 2.f);
		DrawDebugSphere(World, Point, 30.f, 12, LostSightTime > 0.f ? FColor::Orange : FColor::Yellow, false, -1.f, 0, 2.f);
	}

	if (Level >= 2)
	{
		TArray<FUWTargetCandidate> Candidates;
		TArray<FCandidateRef> Refs;
		BuildCandidates(Candidates, Refs, false);
		for (const FUWTargetCandidate& Candidate : Candidates)
		{
			EUWTargetRejectReason Reason = EUWTargetRejectReason::None;
			const float CandidateScore = FUWTargetScoring::Score(Candidate, View, Scoring, &Reason, false);
			DrawDebugPoint(World, Candidate.Location, 12.f, CandidateScore >= 0.f ? FColor::Green : FColor::Red, false, -1.f);
			if (CandidateScore >= 0.f)
			{
				DrawDebugString(World, Candidate.Location + FVector(0, 0, 25), FString::Printf(TEXT("%.2f"), CandidateScore), nullptr, FColor::White, 0.f, false, 1.f);
			}
		}
		DrawDebugCone(World, View.Origin, View.Forward, Scoring.MaxDistance, FMath::DegreesToRadians(Scoring.ViewConeHalfAngle),
			FMath::DegreesToRadians(Scoring.ViewConeHalfAngle), 16, FColor::Cyan, false, -1.f, 0, 1.f);
	}
#endif
}
