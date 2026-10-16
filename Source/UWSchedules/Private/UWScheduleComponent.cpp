// Copyright NALWorlds Team. All Rights Reserved.

#include "UWScheduleComponent.h"

#include "UWScheduleAsset.h"
#include "UWScheduleSubsystem.h"

#include "AIController.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Navigation/PathFollowingComponent.h"
#include "Net/UnrealNetwork.h"

UUWScheduleComponent::UUWScheduleComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	// Ticks only while walking without an AI controller; the subsystem drives everything else.
	PrimaryComponentTick.bStartWithTickEnabled = false;
	SetIsReplicatedByDefault(true);
}

void UUWScheduleComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UUWScheduleComponent, CurrentActivity);
	DOREPLIFETIME(UUWScheduleComponent, CurrentEntryIndex);
}

void UUWScheduleComponent::BeginPlay()
{
	Super::BeginPlay();
	CaptureHomeIfNeeded();
	if (UUWScheduleSubsystem* Subsystem = GetScheduleSubsystem())
	{
		Subsystem->RegisterScheduleComponent(this);
	}
}

void UUWScheduleComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UUWScheduleSubsystem* Subsystem = GetScheduleSubsystem())
	{
		Subsystem->UnregisterScheduleComponent(this);
	}
	Super::EndPlay(EndPlayReason);
}

UUWScheduleSubsystem* UUWScheduleComponent::GetScheduleSubsystem() const
{
	const UWorld* World = GetWorld();
	return World ? World->GetSubsystem<UUWScheduleSubsystem>() : nullptr;
}

AAIController* UUWScheduleComponent::GetOwnerAIController() const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	return Pawn ? Cast<AAIController>(Pawn->GetController()) : nullptr;
}

void UUWScheduleComponent::CaptureHomeIfNeeded()
{
	if (!bHomeCaptured && GetOwner())
	{
		HomeLocation = GetOwner()->GetActorLocation();
		bHomeCaptured = true;
	}
}

void UUWScheduleComponent::SetSchedule(UUWScheduleAsset* NewSchedule)
{
	if (Schedule == NewSchedule)
	{
		return;
	}
	Schedule = NewSchedule;
	CurrentEntryIndex = INDEX_NONE;
	bNeedsMoveReissue = true;
	bScheduleDirty = true;
}

bool UUWScheduleComponent::GetCurrentEntry(FUWScheduleEntry& OutEntry) const
{
	if (Schedule && Schedule->Entries.IsValidIndex(CurrentEntryIndex))
	{
		OutEntry = Schedule->Entries[CurrentEntryIndex];
		return true;
	}
	return false;
}

bool UUWScheduleComponent::GetCurrentDestination(FVector& OutDestination) const
{
	if (bHasDestination)
	{
		OutDestination = CurrentDestination;
		return true;
	}
	return false;
}

bool UUWScheduleComponent::IsRelevantForSimulation() const
{
	if (RelevanceDistance <= 0.f)
	{
		return true;
	}
	const AActor* Owner = GetOwner();
	const UWorld* World = GetWorld();
	if (!Owner || !World)
	{
		return false;
	}
	const FVector Here = Owner->GetActorLocation();
	const double MaxDistSq = FMath::Square(static_cast<double>(RelevanceDistance));
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* PC = It->Get();
		const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
		if (Pawn && FVector::DistSquared(Pawn->GetActorLocation(), Here) <= MaxDistSq)
		{
			return true;
		}
	}
	return false;
}

void UUWScheduleComponent::SetActivity(FGameplayTag NewActivity)
{
	if (CurrentActivity == NewActivity)
	{
		return;
	}
	const FGameplayTag Old = CurrentActivity;
	CurrentActivity = NewActivity;
	OnActivityChanged.Broadcast(this, Old, NewActivity);
}

void UUWScheduleComponent::OnRep_CurrentActivity(FGameplayTag OldActivity)
{
	OnActivityChanged.Broadcast(this, OldActivity, CurrentActivity);
}

bool UUWScheduleComponent::ResolveEntryDestination(int32 EntryIndex, FVector& OutLocation) const
{
	if (!Schedule || !Schedule->Entries.IsValidIndex(EntryIndex))
	{
		return false;
	}
	const FUWScheduleDestination& Destination = Schedule->Entries[EntryIndex].Destination;
	if (Destination.Kind == EUWScheduleDestinationKind::Location)
	{
		// Needs no world, so it also works for a component evaluated outside one.
		OutLocation = Destination.Location;
		return true;
	}
	const UUWScheduleSubsystem* Subsystem = GetScheduleSubsystem();
	return Subsystem && Subsystem->ResolveDestination(Destination, OutLocation);
}

void UUWScheduleComponent::EvaluateSchedule(const FUWCycleClock& Clock, const FUWWorldFlags& Flags, bool bForceCatchUp)
{
	AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority())
	{
		return;
	}
	CaptureHomeIfNeeded();

	FUWScheduleMatch Match;
	if (Schedule)
	{
		Match = FUWScheduleEvaluator::Evaluate(Schedule->Entries, Clock.MakeTimeContext(), Flags);
	}

	const bool bEntryChanged = !bEvaluatedOnce || Match.EntryIndex != CurrentEntryIndex;
	if (bEntryChanged)
	{
		CurrentEntryIndex = Match.EntryIndex;
		ScheduledActivity = Match.IsValid() ? Schedule->Entries[Match.EntryIndex].Activity
			: (Schedule ? Schedule->DefaultActivity : FGameplayTag());
		bHasDestination = ResolveEntryDestination(Match.EntryIndex, CurrentDestination);
		if (!IsOverridden())
		{
			SetActivity(ScheduledActivity);
		}
	}
	else if (Match.IsValid() && !bHasDestination)
	{
		// The anchor may have streamed in since the entry began.
		bHasDestination = ResolveEntryDestination(Match.EntryIndex, CurrentDestination);
	}

	const bool bFirst = !bEvaluatedOnce;
	bEvaluatedOnce = true;

	if (IsOverridden())
	{
		// The schedule keeps its bookkeeping (entry, destination) so resuming is exact, but
		// the NPC stays put until the conversation or cutscene lets go.
		return;
	}

	const bool bRelevant = IsRelevantForSimulation();
	const bool bCatchUp = bForceCatchUp || (bFirst && bCatchUpOnFirstEvaluation) || !bRelevant;

	if (bCatchUp && Match.IsValid())
	{
		PlaceAtCatchUp(Clock, Flags, Match);
		bNeedsMoveReissue = false;
		return;
	}

	if ((bEntryChanged || bNeedsMoveReissue) && bHasDestination)
	{
		StartMoveTo(CurrentDestination);
	}
	else if (bEntryChanged && !bHasDestination)
	{
		StopMoving();
	}
	bNeedsMoveReissue = false;
}

void UUWScheduleComponent::PlaceAtCatchUp(const FUWCycleClock& Clock, const FUWWorldFlags& Flags, const FUWScheduleMatch& Match)
{
	AActor* Owner = GetOwner();
	StopMoving();
	if (!bHasDestination || !Owner)
	{
		return;
	}

	// The walk began where the previous entry left the NPC. Asking the schedule what applied
	// just before this occurrence started reconstructs that without any stored history, so a
	// save loaded cold or a skip of two days lands on the same answer as continuous play.
	const double StartedAt = Clock.AbsoluteHours - Match.HoursSinceStart;
	FVector Origin = Owner->GetActorLocation();
	constexpr double JustBefore = 1.0 / 3600.0;
	if (StartedAt - JustBefore >= 0.0)
	{
		const FUWScheduleMatch Previous = FUWScheduleEvaluator::Evaluate(
			Schedule->Entries, Clock.MakeTimeContextAt(StartedAt - JustBefore), Flags);
		FVector PreviousDestination;
		if (Previous.IsValid() && Previous.EntryIndex != Match.EntryIndex
			&& ResolveEntryDestination(Previous.EntryIndex, PreviousDestination))
		{
			Origin = PreviousDestination;
		}
	}
	else
	{
		// At the very start of a cycle the NPC begins from home, not from wherever the last
		// loop happened to leave it.
		Origin = HomeLocation;
	}

	const double SpeedPerGameHour = static_cast<double>(TravelSpeed) * Clock.GetRealSecondsPerGameHour();
	bool bArrived = false;
	const FVector Location = FUWScheduleEvaluator::InterpolateTravel(
		Origin, CurrentDestination, Match.HoursSinceStart, SpeedPerGameHour, bArrived);
	Owner->SetActorLocation(Location, false, nullptr, ETeleportType::TeleportPhysics);

	// Mid-road and someone is watching: carry on walking from here.
	if (!bArrived && IsRelevantForSimulation())
	{
		StartMoveTo(CurrentDestination);
	}
}

void UUWScheduleComponent::StartMoveTo(const FVector& Destination)
{
	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}
	StopMoving();

	if (bUseAIController)
	{
		if (AAIController* AI = GetOwnerAIController())
		{
			const EPathFollowingRequestResult::Type Result = AI->MoveToLocation(Destination, AcceptanceRadius);
			if (Result != EPathFollowingRequestResult::Failed)
			{
				bAIMoveIssued = Result == EPathFollowingRequestResult::RequestSuccessful;
				return;
			}
			// No path (no navmesh, off-mesh destination): fall through to direct movement
			// rather than leaving the NPC standing in the wrong place all day.
		}
	}

	if (TravelSpeed <= 0.f || FVector::Dist(Owner->GetActorLocation(), Destination) <= AcceptanceRadius)
	{
		Owner->SetActorLocation(Destination, false, nullptr, ETeleportType::TeleportPhysics);
		return;
	}
	bDirectTravel = true;
	SetComponentTickEnabled(true);
}

void UUWScheduleComponent::StopMoving()
{
	if (bAIMoveIssued)
	{
		if (AAIController* AI = GetOwnerAIController())
		{
			AI->StopMovement();
		}
	}
	bAIMoveIssued = false;
	bDirectTravel = false;
	SetComponentTickEnabled(false);
}

void UUWScheduleComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	AActor* Owner = GetOwner();
	if (!bDirectTravel || !Owner || !bHasDestination)
	{
		bDirectTravel = false;
		SetComponentTickEnabled(false);
		return;
	}

	const FVector Here = Owner->GetActorLocation();
	const FVector ToGo = CurrentDestination - Here;
	const double Distance = ToGo.Size();
	const double Step = static_cast<double>(TravelSpeed) * DeltaTime;
	if (Distance <= FMath::Max(Step, static_cast<double>(KINDA_SMALL_NUMBER)))
	{
		Owner->SetActorLocation(CurrentDestination);
		bDirectTravel = false;
		SetComponentTickEnabled(false);
		return;
	}
	Owner->SetActorLocation(Here + ToGo / Distance * Step);
}

int32 UUWScheduleComponent::PushOverride(FGameplayTag Reason, FGameplayTag Activity)
{
	FUWScheduleOverride& Override = Overrides.AddDefaulted_GetRef();
	Override.Handle = NextOverrideHandle++;
	Override.Reason = Reason;
	Override.Activity = Activity;

	StopMoving();
	if (Activity.IsValid())
	{
		SetActivity(Activity);
	}
	return Override.Handle;
}

bool UUWScheduleComponent::PopOverride(int32 Handle)
{
	const int32 Index = Overrides.IndexOfByPredicate([Handle](const FUWScheduleOverride& O) { return O.Handle == Handle; });
	if (Index == INDEX_NONE)
	{
		return false;
	}
	Overrides.RemoveAt(Index);

	if (Overrides.Num() > 0)
	{
		// The next override down decides what is shown, if it says anything.
		for (int32 i = Overrides.Num() - 1; i >= 0; --i)
		{
			if (Overrides[i].Activity.IsValid())
			{
				SetActivity(Overrides[i].Activity);
				break;
			}
		}
		return true;
	}

	// Resume. The schedule may have moved on while suspended; evaluate against the clock as it
	// is NOW and walk on from where the conversation left the NPC (no teleport in front of the
	// player). Not-relevant NPCs are caught up by the evaluation itself.
	SetActivity(ScheduledActivity);
	bNeedsMoveReissue = true;
	bScheduleDirty = true;
	if (UUWScheduleSubsystem* Subsystem = GetScheduleSubsystem())
	{
		Subsystem->EvaluateComponentNow(this, false);
	}
	return true;
}
