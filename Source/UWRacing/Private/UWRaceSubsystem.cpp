// Copyright NALWorlds Team. All Rights Reserved.

#include "UWRaceSubsystem.h"

#include "Dom/JsonObject.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Controller.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "GameFramework/Pawn.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UWPawnRaceVehicleComponent.h"
#include "UWRaceActors.h"
#include "UWRaceItemTable.h"
#include "UWRaceTrack.h"
#include "UWRaceVehicle.h"
#include "UWRacingAIComponent.h"
#include "UWRacingLuaExtension.h"
#include "UWRacingModule.h"
#include "UWRacingTags.h"

namespace UWRaceSubsystemPrivate
{
	/** Catch-up is re-applied every step; the modifier outlives one step so a single late frame
	 *  does not drop it, and expires on its own once the race stops refreshing it. */
	constexpr float CatchUpRefreshDuration = 0.5f;

	const TCHAR* StateName(EUWRaceState State)
	{
		switch (State)
		{
		case EUWRaceState::Setup: return TEXT("Setup");
		case EUWRaceState::Countdown: return TEXT("Countdown");
		case EUWRaceState::Racing: return TEXT("Racing");
		case EUWRaceState::Finished: return TEXT("Finished");
		}
		return TEXT("Unknown");
	}
}

template <typename TMessage>
void UUWRaceSubsystem::BroadcastMessage(const FGameplayTag& Channel, const TMessage& Message) const
{
	// The router is a game-instance subsystem; a world without a game instance (a dedicated
	// harness, a test world) simply has nobody listening on it.
	const UWorld* World = GetWorld();
	if (World && World->GetGameInstance() && UGameplayMessageSubsystem::HasInstance(this))
	{
		UGameplayMessageSubsystem::Get(this).BroadcastMessage(Channel, Message);
	}
}

float FUWRaceParticipant::GetBestLap() const
{
	float Best = 0.0f;
	for (float T : LapTimes)
	{
		if (Best <= 0.0f || T < Best)
		{
			Best = T;
		}
	}
	return Best;
}

// ---------------------------------------------------------------------------------------------
// Lifetime
// ---------------------------------------------------------------------------------------------

bool UUWRaceSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UUWRaceSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	FUWRacingLuaExtension::AddSubsystem(this);
}

void UUWRaceSubsystem::Deinitialize()
{
	FUWRacingLuaExtension::RemoveSubsystem(this);
	Participants.Reset();
	Hazards.Reset();
	Seekers.Reset();
	ItemBoxes.Reset();
	Super::Deinitialize();
}

TStatId UUWRaceSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UUWRaceSubsystem, STATGROUP_Tickables);
}

bool UUWRaceSubsystem::IsTickable() const
{
	return !IsTemplate() && Track.IsValid() && Machine.State != EUWRaceState::Setup && Machine.State != EUWRaceState::Finished;
}

void UUWRaceSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	StepRace(DeltaTime);
}

bool UUWRaceSubsystem::HasRaceAuthority() const
{
	const UWorld* World = GetWorld();
	return World && World->GetNetMode() != NM_Client;
}

// ---------------------------------------------------------------------------------------------
// Setup
// ---------------------------------------------------------------------------------------------

bool UUWRaceSubsystem::CreateRace(AUWRaceTrack* InTrack, int32 Laps)
{
	if (!HasRaceAuthority())
	{
		return false;
	}
	if (!InTrack)
	{
		UE_LOG(LogUWRacing, Warning, TEXT("CreateRace: no track."));
		return false;
	}
	if (Machine.State == EUWRaceState::Countdown || Machine.State == EUWRaceState::Racing)
	{
		UE_LOG(LogUWRacing, Warning, TEXT("CreateRace: a race is already running; abort or finish it first."));
		return false;
	}

	ClearHazards();
	Seekers.Reset();
	Participants.Reset();
	NextParticipantId = 0;
	Track = InTrack;
	LapsOverride = FMath::Max(Laps, 0);
	TotalLaps = (LapsOverride > 0 && InTrack->bClosedLoop) ? LapsOverride : InTrack->GetEffectiveLapCount();
	const EUWRaceState Old = Machine.State;
	Machine.Reset();
	if (Old != EUWRaceState::Setup)
	{
		SetState(EUWRaceState::Setup);
	}
	EnsureStateActor();
	SyncStateActor();
	return true;
}

bool UUWRaceSubsystem::AddParticipant(AActor* Racer, bool bIsAI, const FString& DisplayName)
{
	if (!HasRaceAuthority() || !Racer)
	{
		return false;
	}
	if (Machine.State != EUWRaceState::Setup)
	{
		UE_LOG(LogUWRacing, Warning, TEXT("AddParticipant(%s): racers can only join during Setup."), *Racer->GetName());
		return false;
	}
	if (FindParticipant(Racer))
	{
		return false;
	}

	if (!UWRaceVehicle::Resolve(Racer))
	{
		if (!bAutoAddVehicleAdapter || !Racer->IsA<APawn>())
		{
			UE_LOG(LogUWRacing, Warning, TEXT("AddParticipant(%s): no IUWRaceVehicle and no adapter possible."), *Racer->GetName());
			return false;
		}
		UUWPawnRaceVehicleComponent* Adapter = NewObject<UUWPawnRaceVehicleComponent>(Racer, TEXT("UWRaceVehicleAdapter"));
		Racer->AddInstanceComponent(Adapter);
		Adapter->RegisterComponent();
	}

	if (bIsAI && !Racer->FindComponentByClass<UUWRacingAIComponent>())
	{
		UUWRacingAIComponent* AI = NewObject<UUWRacingAIComponent>(Racer, TEXT("UWRacingAI"));
		Racer->AddInstanceComponent(AI);
		AI->RegisterComponent();
	}

	FUWRaceParticipant& P = Participants.AddDefaulted_GetRef();
	P.Actor = Racer;
	P.Id = NextParticipantId++;
	P.bIsAI = bIsAI;
	P.DisplayName = DisplayName.IsEmpty() ? Racer->GetName() : DisplayName;
	P.Position = Participants.Num();
	SyncStateActor();
	return true;
}

bool UUWRaceSubsystem::RemoveParticipant(AActor* Racer)
{
	if (!HasRaceAuthority())
	{
		return false;
	}
	FUWRaceParticipant* P = FindParticipant(Racer);
	if (!P)
	{
		return false;
	}
	if (Machine.State == EUWRaceState::Countdown || Machine.State == EUWRaceState::Racing)
	{
		// Mid-race a leaver is classified, not erased: the results must still add up.
		MarkDNF(*P);
		return true;
	}
	Participants.RemoveAll([Racer](const FUWRaceParticipant& X) { return X.Actor.Get() == Racer; });
	UpdateRanking(false);
	SyncStateActor();
	return true;
}

bool UUWRaceSubsystem::StartRace(bool bPlaceOnGrid)
{
	if (!HasRaceAuthority())
	{
		return false;
	}
	AUWRaceTrack* T = Track.Get();
	if (!T || Participants.IsEmpty())
	{
		UE_LOG(LogUWRacing, Warning, TEXT("StartRace: needs a track and at least one participant."));
		return false;
	}
	if (Machine.State == EUWRaceState::Finished)
	{
		ResetRace();
	}
	if (Machine.State != EUWRaceState::Setup)
	{
		return false;
	}

	Gates = T->BuildGateSet();
	if (!Gates.IsValid())
	{
		UE_LOG(LogUWRacing, Warning, TEXT("StartRace: track %s has no usable gates (length %.0f)."), *T->GetName(), Gates.TrackLength);
		return false;
	}
	TotalLaps = (LapsOverride > 0 && T->bClosedLoop) ? LapsOverride : T->GetEffectiveLapCount();
	Stream.Initialize(RandomSeed);
	ClearHazards();
	Seekers.Reset();
	ScanItemBoxes();

	for (int32 i = 0; i < Participants.Num(); ++i)
	{
		FUWRaceParticipant& P = Participants[i];
		AActor* A = P.Actor.Get();
		P.Tracker.Reset();
		P.WrongWay.Reset();
		P.bFinished = P.bDNF = false;
		P.FinishTime = 0.0f;
		P.LapStartTime = 0.0f;
		P.LapTimes.Reset();
		P.HeldItem = FGameplayTag();
		P.HeldUses = 0;
		P.HeldTime = 0.0f;
		P.ShieldRemaining = 0.0f;
		P.bHasLastLocation = false;
		P.TravelSpeed = 0.0f;
		P.CatchUpMultiplier = 1.0f;
		if (!A)
		{
			P.bDNF = true;
			continue;
		}

		if (bPlaceOnGrid)
		{
			const FTransform Slot = T->GetGridTransform(i);
			A->SetActorLocationAndRotation(Slot.GetLocation() + FVector(0.0, 0.0, GridSpawnHeight), Slot.GetRotation(), false, nullptr, ETeleportType::TeleportPhysics);
			if (APawn* Pawn = Cast<APawn>(A))
			{
				if (AController* C = Pawn->GetController())
				{
					C->SetControlRotation(Slot.Rotator());
				}
			}
		}
		if (UUWPawnRaceVehicleComponent* Adapter = A->FindComponentByClass<UUWPawnRaceVehicleComponent>())
		{
			Adapter->SetKinematicSpeed(0.0f);
		}

		float Dist = 0.0f, Lateral = 0.0f;
		FVector Dir;
		T->ProjectLocation(A->GetActorLocation(), Dist, Lateral, Dir);
		P.Tracker.SetDistanceNoCount(Dist);
		P.LastLateral = Lateral;
		P.LastLocation = A->GetActorLocation();
		P.bHasLastLocation = true;

		if (IUWRaceVehicle* V = GetVehicle(P))
		{
			V->SetInputLocked(true);
		}
	}

	Machine.CountdownDuration = CountdownSeconds;
	Machine.DNFTimeoutAfterFirstFinish = DNFTimeoutAfterFirstFinish;
	Machine.MaxRaceTime = MaxRaceTime;
	EnsureStateActor();
	UpdateRanking(false);

	Machine.BeginCountdown();
	if (Machine.State == EUWRaceState::Racing)
	{
		SetState(EUWRaceState::Countdown);
		EnterRacing();
	}
	else
	{
		SetState(EUWRaceState::Countdown);
	}
	SyncStateActor();
	return true;
}

bool UUWRaceSubsystem::AbortRace()
{
	if (!HasRaceAuthority() || (Machine.State != EUWRaceState::Racing && Machine.State != EUWRaceState::Countdown))
	{
		return false;
	}
	if (Machine.State == EUWRaceState::Countdown)
	{
		// Skip to Racing so the state machine can legally finish.
		Machine.CountdownRemaining = 0.0f;
		Machine.Tick(0.0f);
		EnterRacing();
	}
	for (FUWRaceParticipant& P : Participants)
	{
		if (!P.IsDone())
		{
			MarkDNF(P);
		}
	}
	FinishRace();
	return true;
}

void UUWRaceSubsystem::ResetRace()
{
	if (!HasRaceAuthority())
	{
		return;
	}
	ClearHazards();
	Seekers.Reset();
	for (FUWRaceParticipant& P : Participants)
	{
		P.Tracker.Reset();
		P.WrongWay.Reset();
		P.bFinished = P.bDNF = false;
		P.FinishTime = 0.0f;
		P.LapTimes.Reset();
		P.HeldItem = FGameplayTag();
		P.HeldUses = 0;
		P.ShieldRemaining = 0.0f;
		if (IUWRaceVehicle* V = GetVehicle(P))
		{
			V->SetInputLocked(false);
			V->ApplySpeedMultiplier(1.0f, 0.0f, UWRacingTags::Effect_CatchUp);
		}
	}
	const EUWRaceState Old = Machine.State;
	Machine.Reset();
	if (Old != EUWRaceState::Setup)
	{
		SetState(EUWRaceState::Setup);
	}
	SyncStateActor();
}

// ---------------------------------------------------------------------------------------------
// Simulation
// ---------------------------------------------------------------------------------------------

void UUWRaceSubsystem::StepRace(float DeltaSeconds)
{
	if (!HasRaceAuthority() || !Track.IsValid())
	{
		return;
	}
	if (Machine.State == EUWRaceState::Setup || Machine.State == EUWRaceState::Finished)
	{
		return;
	}
	DeltaSeconds = FMath::Max(DeltaSeconds, 0.0f);

	if (Machine.Tick(DeltaSeconds))
	{
		EnterRacing();
	}

	TArray<int32> NewlyFinished;
	UpdateParticipants(DeltaSeconds, NewlyFinished);
	UpdateRanking(Machine.State == EUWRaceState::Racing);

	// Finish messages go out after ranking so they carry the final classified position; two
	// racers finishing in the same step are ordered by their interpolated crossing times.
	for (int32 Index : NewlyFinished)
	{
		const FUWRaceParticipant& P = Participants[Index];
		FUWRaceFinishedMessage Msg;
		Msg.Racer = P.Actor.Get();
		Msg.Position = P.Position;
		Msg.TotalTime = P.FinishTime;
		Msg.bDNF = false;
		BroadcastMessage(UWRacingTags::Message_Finished, Msg);
		OnRacerFinished.Broadcast(Msg);
		OnRacerFinishedNative.Broadcast(Msg);
	}

	if (Machine.State == EUWRaceState::Racing)
	{
		ApplyCatchUp();
		UpdateItems(DeltaSeconds);

		if (Machine.IsDNFDue())
		{
			for (FUWRaceParticipant& P : Participants)
			{
				if (!P.IsDone())
				{
					MarkDNF(P);
				}
			}
		}

		const bool bAllDone = !Participants.ContainsByPredicate([](const FUWRaceParticipant& P) { return !P.IsDone(); });
		if (bAllDone)
		{
			FinishRace();
		}
	}
	SyncStateActor();
}

void UUWRaceSubsystem::EnterRacing()
{
	for (FUWRaceParticipant& P : Participants)
	{
		// The countdown overshoot already counts as race time; laps start at the signal.
		P.LapStartTime = 0.0f;
		if (IUWRaceVehicle* V = GetVehicle(P))
		{
			V->SetInputLocked(false);
		}
	}
	SetState(EUWRaceState::Racing);
}

void UUWRaceSubsystem::UpdateParticipants(float DeltaSeconds, TArray<int32>& OutNewlyFinished)
{
	AUWRaceTrack* T = Track.Get();
	const bool bRacing = Machine.State == EUWRaceState::Racing;
	const float StepStartTime = Machine.RaceTime - DeltaSeconds;

	for (int32 Index = 0; Index < Participants.Num(); ++Index)
	{
		FUWRaceParticipant& P = Participants[Index];
		AActor* A = P.Actor.Get();
		if (!A)
		{
			if (bRacing && !P.IsDone())
			{
				MarkDNF(P);
			}
			continue;
		}

		const FVector Location = A->GetActorLocation();
		float Dist = 0.0f, Lateral = 0.0f;
		FVector Dir;
		T->ProjectLocation(Location, Dist, Lateral, Dir);
		P.LastLateral = Lateral;

		// Travel velocity from positions, not GetVelocity(): a kinematically moved actor has no
		// component velocity, and position deltas are what the track actually saw.
		FVector Velocity = FVector::ZeroVector;
		if (P.bHasLastLocation && DeltaSeconds > 0.0f)
		{
			Velocity = (Location - P.LastLocation) / DeltaSeconds;
			Velocity.Z = 0.0;
		}
		P.LastLocation = Location;
		P.bHasLastLocation = true;
		P.TravelSpeed = static_cast<float>(Velocity.Size());

		if (!bRacing || P.IsDone())
		{
			P.Tracker.SetDistanceNoCount(Dist);
			continue;
		}

		TArray<FUWLapEvent> Events;
		P.Tracker.Update(Gates, Dist, Lateral, &Events);
		for (const FUWLapEvent& Event : Events)
		{
			if (Event.Type != EUWLapEventType::LapCompleted)
			{
				continue;
			}
			const float CrossTime = FMath::Max(StepStartTime + DeltaSeconds * Event.StepFraction, 0.0f);
			const float LapTime = CrossTime - P.LapStartTime;
			P.LapTimes.Add(LapTime);
			P.LapStartTime = CrossTime;

			FUWRaceLapMessage Msg;
			Msg.Racer = A;
			Msg.LapsCompleted = Event.LapsCompleted;
			Msg.TotalLaps = TotalLaps;
			Msg.LapTime = LapTime;
			Msg.RaceTime = CrossTime;
			BroadcastMessage(UWRacingTags::Message_LapCompleted, Msg);
			OnLapCompleted.Broadcast(Msg);
			OnLapCompletedNative.Broadcast(Msg);

			if (Event.LapsCompleted >= TotalLaps && !P.bFinished)
			{
				P.bFinished = true;
				P.FinishTime = CrossTime;
				Machine.NotifyRacerFinished();
				OutNewlyFinished.Add(Index);
				if (IUWRaceVehicle* V = GetVehicle(P))
				{
					V->ApplySpeedMultiplier(1.0f, 0.0f, UWRacingTags::Effect_CatchUp);
				}
				break;
			}
		}

		const float Alignment = P.TravelSpeed > KINDA_SMALL_NUMBER
			? static_cast<float>(FVector::DotProduct(Velocity / P.TravelSpeed, Dir))
			: 1.0f;
		if (P.WrongWay.Update(Alignment, P.TravelSpeed, DeltaSeconds))
		{
			FUWRaceWrongWayMessage Msg;
			Msg.Racer = A;
			Msg.bWrongWay = P.WrongWay.bWrongWay;
			BroadcastMessage(UWRacingTags::Message_WrongWay, Msg);
		}
	}
}

void UUWRaceSubsystem::UpdateRanking(bool bBroadcast)
{
	TArray<FUWRankInput> Inputs;
	Inputs.Reserve(Participants.Num());
	for (const FUWRaceParticipant& P : Participants)
	{
		FUWRankInput& In = Inputs.AddDefaulted_GetRef();
		In.Id = P.Id;
		In.bFinished = P.bFinished;
		In.bDNF = P.bDNF;
		In.FinishTime = P.FinishTime;
		In.GatesPassed = P.Tracker.GatesPassed;
		In.DistanceSinceGate = Gates.IsValid() ? P.Tracker.GetDistanceSinceLastGate(Gates) : 0.0f;
	}

	const TArray<int32> Order = UWRaceRanking::ComputeOrder(Inputs);
	for (int32 Rank = 0; Rank < Order.Num(); ++Rank)
	{
		FUWRaceParticipant& P = Participants[Order[Rank]];
		const int32 NewPosition = Rank + 1;
		if (P.Position != NewPosition)
		{
			const int32 Old = P.Position;
			P.Position = NewPosition;
			if (bBroadcast)
			{
				FUWRacePositionMessage Msg;
				Msg.Racer = P.Actor.Get();
				Msg.OldPosition = Old;
				Msg.NewPosition = NewPosition;
				BroadcastMessage(UWRacingTags::Message_PositionChanged, Msg);
				OnPositionChanged.Broadcast(Msg);
			}
		}
	}
}

void UUWRaceSubsystem::ApplyCatchUp()
{
	if (!Gates.IsValid())
	{
		return;
	}

	// References: the leader for humans; for AI the best human still racing (so the pack
	// gathers around the players), or the leader in an all-AI race.
	float LeaderDistance = -TNumericLimits<float>::Max();
	float BestHumanDistance = -TNumericLimits<float>::Max();
	bool bAnyHumanRacing = false;
	for (const FUWRaceParticipant& P : Participants)
	{
		if (P.IsDone())
		{
			continue;
		}
		const float D = P.Tracker.GetRaceDistance(Gates);
		LeaderDistance = FMath::Max(LeaderDistance, D);
		if (!P.bIsAI)
		{
			bAnyHumanRacing = true;
			BestHumanDistance = FMath::Max(BestHumanDistance, D);
		}
	}

	for (FUWRaceParticipant& P : Participants)
	{
		IUWRaceVehicle* V = GetVehicle(P);
		if (!V || P.IsDone())
		{
			continue;
		}
		const float Mine = P.Tracker.GetRaceDistance(Gates);
		float Multiplier = 1.0f;
		if (P.bIsAI)
		{
			FUWCatchUpSettings Settings = AICatchUp;
			if (const UUWRacingAIComponent* AI = P.Actor->FindComponentByClass<UUWRacingAIComponent>())
			{
				Settings.Strength *= AI->Profile.CatchUpStrength;
			}
			const float Reference = bAnyHumanRacing ? BestHumanDistance : LeaderDistance;
			Multiplier = FUWCatchUpModel::ComputeMultiplier(Settings, Reference - Mine);
		}
		else
		{
			Multiplier = FUWCatchUpModel::ComputeMultiplier(HumanCatchUp, LeaderDistance - Mine);
		}

		P.CatchUpMultiplier = Multiplier;
		V->ApplySpeedMultiplier(Multiplier, FMath::IsNearlyEqual(Multiplier, 1.0f) ? 0.0f : UWRaceSubsystemPrivate::CatchUpRefreshDuration,
			UWRacingTags::Effect_CatchUp);
	}
}

void UUWRaceSubsystem::UpdateItems(float DeltaSeconds)
{
	for (FUWRaceParticipant& P : Participants)
	{
		if (P.HeldItem.IsValid())
		{
			P.HeldTime += DeltaSeconds;
		}
		P.ShieldRemaining = FMath::Max(P.ShieldRemaining - DeltaSeconds, 0.0f);
	}

	// Item boxes: the first eligible racer inside the radius breaks the box.
	ItemBoxes.RemoveAll([](const TWeakObjectPtr<AUWItemBox>& B) { return !B.IsValid(); });
	for (const TWeakObjectPtr<AUWItemBox>& BoxPtr : ItemBoxes)
	{
		AUWItemBox* Box = BoxPtr.Get();
		Box->TickRespawn(DeltaSeconds);
		if (!Box->IsAvailable())
		{
			continue;
		}
		const FVector BoxLocation = Box->GetActorLocation();
		for (FUWRaceParticipant& P : Participants)
		{
			AActor* A = P.Actor.Get();
			if (!A || P.IsDone() || FVector::Dist(A->GetActorLocation(), BoxLocation) > Box->PickupRadius)
			{
				continue;
			}
			Box->Consume();
			if (!P.HeldItem.IsValid())
			{
				int32 Uses = 0;
				const FGameplayTag Item = GetItemTable()->RollItem(P.Position, Participants.Num(), Stream, Uses);
				if (Item.IsValid())
				{
					GiveItem(A, Item, Uses);
				}
			}
			break;
		}
	}

	// Hazards.
	for (int32 h = Hazards.Num() - 1; h >= 0; --h)
	{
		AUWRaceHazard* Hazard = Hazards[h];
		if (!IsValid(Hazard))
		{
			Hazards.RemoveAt(h);
			continue;
		}
		Hazard->Age += DeltaSeconds;
		if (Hazard->Lifetime > 0.0f && Hazard->Age >= Hazard->Lifetime)
		{
			Hazard->Destroy();
			Hazards.RemoveAt(h);
			continue;
		}
		const FVector HazardLocation = Hazard->GetActorLocation();
		for (FUWRaceParticipant& P : Participants)
		{
			AActor* A = P.Actor.Get();
			if (!A || P.IsDone())
			{
				continue;
			}
			if (A == Hazard->DroppedBy && Hazard->Age < Hazard->OwnerImmunity)
			{
				continue;
			}
			if (FVector::Dist(A->GetActorLocation(), HazardLocation) > Hazard->HitRadius)
			{
				continue;
			}
			const float Duration = Hazard->SpinOutDuration;
			HitRacer(P, Hazard->DroppedBy, Hazard->Item, [Duration](IUWRaceVehicle& V) { V.ApplySpinOut(Duration); });
			Hazard->OnHazardHit(A, false);
			Hazard->Destroy();
			Hazards.RemoveAt(h);
			break;
		}
	}

	// Seekers in flight.
	for (int32 s = Seekers.Num() - 1; s >= 0; --s)
	{
		FUWPendingSeeker& Seeker = Seekers[s];
		Seeker.TimeRemaining -= DeltaSeconds;
		if (Seeker.TimeRemaining > 0.0f)
		{
			continue;
		}
		const FUWPendingSeeker Done = Seeker;
		Seekers.RemoveAt(s);
		if (FUWRaceParticipant* Target = FindParticipant(Done.Target.Get()))
		{
			if (!Target->IsDone())
			{
				const float Duration = SpinOutDuration;
				HitRacer(*Target, Done.Instigator.Get(), Done.Item, [Duration](IUWRaceVehicle& V) { V.ApplySpinOut(Duration); });
			}
		}
	}
}

void UUWRaceSubsystem::HitRacer(FUWRaceParticipant& Victim, AActor* Instigator, FGameplayTag Item, TFunctionRef<void(IUWRaceVehicle&)> Effect)
{
	FUWRaceHitMessage Msg;
	Msg.Victim = Victim.Actor.Get();
	Msg.Instigator = Instigator;
	Msg.Item = Item;
	if (Victim.ShieldRemaining > 0.0f)
	{
		// A shield absorbs exactly one hit.
		Victim.ShieldRemaining = 0.0f;
		Msg.bBlockedByShield = true;
	}
	else if (IUWRaceVehicle* V = GetVehicle(Victim))
	{
		Effect(*V);
	}
	BroadcastMessage(UWRacingTags::Message_Hit, Msg);
	OnRacerHit.Broadcast(Msg);
}

void UUWRaceSubsystem::MarkDNF(FUWRaceParticipant& P)
{
	if (P.IsDone())
	{
		return;
	}
	P.bDNF = true;
	if (IUWRaceVehicle* V = GetVehicle(P))
	{
		V->ApplySpeedMultiplier(1.0f, 0.0f, UWRacingTags::Effect_CatchUp);
	}
	UpdateRanking(false);

	FUWRaceFinishedMessage Msg;
	Msg.Racer = P.Actor.Get();
	Msg.Position = P.Position;
	Msg.TotalTime = 0.0f;
	Msg.bDNF = true;
	BroadcastMessage(UWRacingTags::Message_Finished, Msg);
	OnRacerFinished.Broadcast(Msg);
	OnRacerFinishedNative.Broadcast(Msg);
}

void UUWRaceSubsystem::FinishRace()
{
	if (Machine.Finish())
	{
		UpdateRanking(false);
		ClearHazards();
		Seekers.Reset();
		SetState(EUWRaceState::Finished);
		SyncStateActor();
		UE_LOG(LogUWRacing, Log, TEXT("Race finished after %.2f s.\n%s"), Machine.RaceTime, *StandingsToJson());
	}
}

void UUWRaceSubsystem::SetState(EUWRaceState NewState)
{
	// The machine has usually moved already, so "old" is what was last announced, not what
	// the machine holds.
	FUWRaceStateMessage Msg;
	Msg.NewState = NewState;
	Msg.RaceTime = Machine.RaceTime;
	Msg.OldState = AnnouncedState;
	AnnouncedState = NewState;
	UE_LOG(LogUWRacing, Verbose, TEXT("Race state %s -> %s"), UWRaceSubsystemPrivate::StateName(Msg.OldState), UWRaceSubsystemPrivate::StateName(NewState));
	BroadcastMessage(UWRacingTags::Message_StateChanged, Msg);
	OnRaceStateChanged.Broadcast(Msg.OldState, NewState);
	OnRaceStateChangedNative.Broadcast(Msg.OldState, NewState);
}

// ---------------------------------------------------------------------------------------------
// Items
// ---------------------------------------------------------------------------------------------

UUWRaceItemTable* UUWRaceSubsystem::GetItemTable()
{
	if (!ItemTable)
	{
		ItemTable = UUWRaceItemTable::CreateDefaultTable(this);
	}
	return ItemTable;
}

bool UUWRaceSubsystem::GiveItem(AActor* Racer, FGameplayTag Item, int32 Uses)
{
	if (!HasRaceAuthority() || !Item.IsValid())
	{
		return false;
	}
	FUWRaceParticipant* P = FindParticipant(Racer);
	if (!P || P->IsDone())
	{
		return false;
	}
	P->HeldItem = Item;
	P->HeldUses = Uses > 0 ? Uses : GetItemTable()->GetUsesFor(Item);
	P->HeldTime = 0.0f;

	FUWRaceItemMessage Msg;
	Msg.Racer = Racer;
	Msg.Item = Item;
	Msg.UsesLeft = P->HeldUses;
	BroadcastMessage(UWRacingTags::Message_ItemPickedUp, Msg);
	OnItemPickedUp.Broadcast(Msg);
	return true;
}

bool UUWRaceSubsystem::UseItem(AActor* Racer)
{
	if (!HasRaceAuthority() || Machine.State != EUWRaceState::Racing)
	{
		return false;
	}
	FUWRaceParticipant* P = FindParticipant(Racer);
	if (!P || P->IsDone() || !P->HeldItem.IsValid() || P->HeldUses <= 0)
	{
		return false;
	}

	const FGameplayTag Item = P->HeldItem;
	IUWRaceVehicle* Vehicle = GetVehicle(*P);
	AActor* Target = nullptr;

	if (Item == UWRacingTags::Item_Boost || Item == UWRacingTags::Item_TripleBoost)
	{
		if (Vehicle)
		{
			Vehicle->ApplySpeedMultiplier(BoostMultiplier, BoostDuration, UWRacingTags::Effect_Boost);
		}
	}
	else if (Item == UWRacingTags::Item_Shield)
	{
		P->ShieldRemaining = ShieldDuration;
	}
	else if (Item == UWRacingTags::Item_Banana)
	{
		UWorld* World = GetWorld();
		FVector Back = -Racer->GetActorForwardVector();
		Back.Z = 0.0;
		Back = Back.GetSafeNormal(UE_SMALL_NUMBER, FVector::BackwardVector);
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		UClass* Class = HazardClass ? HazardClass.Get() : AUWRaceHazard::StaticClass();
		const FVector SpawnAt = Racer->GetActorLocation() + Back * HazardDropDistance;
		if (AUWRaceHazard* Hazard = World ? World->SpawnActor<AUWRaceHazard>(Class, SpawnAt, Racer->GetActorRotation(), Params) : nullptr)
		{
			Hazard->Item = Item;
			Hazard->DroppedBy = Racer;
			Hazard->SpinOutDuration = SpinOutDuration;
			Hazards.Add(Hazard);
		}
	}
	else if (Item == UWRacingTags::Item_Seeker)
	{
		// Homes in on the racer directly ahead; fired from the lead it flies off and misses.
		if (const FUWRaceParticipant* Ahead = FindByPosition(P->Position - 1))
		{
			if (!Ahead->IsDone() && Ahead->Actor.IsValid())
			{
				Target = Ahead->Actor.Get();
				const float Gap = FMath::Max(Ahead->Tracker.GetRaceDistance(Gates) - P->Tracker.GetRaceDistance(Gates), 0.0f);
				FUWPendingSeeker& Seeker = Seekers.AddDefaulted_GetRef();
				Seeker.Instigator = Racer;
				Seeker.Target = Target;
				Seeker.Item = Item;
				Seeker.TimeRemaining = FMath::Clamp(Gap / FMath::Max(SeekerSpeed, 1.0f), 0.1f, 5.0f);
			}
		}
	}
	else if (Item == UWRacingTags::Item_Storm)
	{
		const int32 UserPosition = P->Position;
		const float Mult = StormMultiplier;
		const float Duration = StormDuration;
		for (FUWRaceParticipant& Other : Participants)
		{
			if (&Other != P && !Other.IsDone() && Other.Position < UserPosition)
			{
				HitRacer(Other, Racer, Item, [Mult, Duration](IUWRaceVehicle& V) { V.ApplySpeedMultiplier(Mult, Duration, UWRacingTags::Effect_Storm); });
			}
		}
	}
	// Any other tag is a custom item: the ItemUsed broadcast below is its whole implementation
	// here, and the project's listener supplies the effect.

	// The slot may have been touched by a hit above; re-find to be safe against reallocation.
	P = FindParticipant(Racer);
	P->HeldUses = FMath::Max(P->HeldUses - 1, 0);
	if (P->HeldUses == 0)
	{
		P->HeldItem = FGameplayTag();
		P->HeldTime = 0.0f;
	}

	FUWRaceItemMessage Msg;
	Msg.Racer = Racer;
	Msg.Item = Item;
	Msg.Target = Target;
	Msg.UsesLeft = P->HeldUses;
	BroadcastMessage(UWRacingTags::Message_ItemUsed, Msg);
	OnItemUsed.Broadcast(Msg);
	SyncStateActor();
	return true;
}

FGameplayTag UUWRaceSubsystem::GetHeldItem(AActor* Racer) const
{
	if (!HasRaceAuthority())
	{
		FUWRaceStandingEntry Entry;
		return GetStanding(Racer, Entry) ? Entry.HeldItem : FGameplayTag();
	}
	const FUWRaceParticipant* P = FindParticipant(Racer);
	return P ? P->HeldItem : FGameplayTag();
}

float UUWRaceSubsystem::GetHeldItemTime(AActor* Racer) const
{
	const FUWRaceParticipant* P = FindParticipant(Racer);
	return P ? P->HeldTime : 0.0f;
}

bool UUWRaceSubsystem::IsShielded(AActor* Racer) const
{
	if (!HasRaceAuthority())
	{
		FUWRaceStandingEntry Entry;
		return GetStanding(Racer, Entry) && Entry.bShielded;
	}
	const FUWRaceParticipant* P = FindParticipant(Racer);
	return P && P->ShieldRemaining > 0.0f;
}

void UUWRaceSubsystem::RegisterItemBox(AUWItemBox* Box)
{
	if (Box && !ItemBoxes.Contains(Box))
	{
		ItemBoxes.Add(Box);
	}
}

void UUWRaceSubsystem::UnregisterItemBox(AUWItemBox* Box)
{
	ItemBoxes.Remove(Box);
}

void UUWRaceSubsystem::ScanItemBoxes()
{
	// Boxes register in BeginPlay; the scan also catches boxes in a world that never routed
	// BeginPlay (a harness world) or that were placed before this subsystem existed.
	if (UWorld* World = GetWorld())
	{
		for (TActorIterator<AUWItemBox> It(World); It; ++It)
		{
			RegisterItemBox(*It);
		}
	}
}

void UUWRaceSubsystem::ClearHazards()
{
	for (AUWRaceHazard* Hazard : Hazards)
	{
		if (IsValid(Hazard))
		{
			Hazard->Destroy();
		}
	}
	Hazards.Reset();
}

// ---------------------------------------------------------------------------------------------
// Catch-up
// ---------------------------------------------------------------------------------------------

void UUWRaceSubsystem::SetCatchUp(bool bEnabled, float Strength, bool bAlsoHumans)
{
	AICatchUp.bEnabled = bEnabled;
	AICatchUp.Strength = FMath::Max(Strength, 0.0f);
	if (bAlsoHumans)
	{
		HumanCatchUp.bEnabled = bEnabled;
		HumanCatchUp.Strength = FMath::Max(Strength, 0.0f);
	}
	if (!bEnabled)
	{
		for (FUWRaceParticipant& P : Participants)
		{
			if (IUWRaceVehicle* V = GetVehicle(P); V && (P.bIsAI || bAlsoHumans))
			{
				V->ApplySpeedMultiplier(1.0f, 0.0f, UWRacingTags::Effect_CatchUp);
				P.CatchUpMultiplier = 1.0f;
			}
		}
	}
}

float UUWRaceSubsystem::GetCatchUpMultiplier(AActor* Racer) const
{
	const FUWRaceParticipant* P = FindParticipant(Racer);
	return P ? P->CatchUpMultiplier : 1.0f;
}

// ---------------------------------------------------------------------------------------------
// Queries
// ---------------------------------------------------------------------------------------------

EUWRaceState UUWRaceSubsystem::GetRaceState() const
{
	if (!HasRaceAuthority() && StateActor.IsValid())
	{
		return StateActor->State;
	}
	return Machine.State;
}

float UUWRaceSubsystem::GetRaceTime() const
{
	if (!HasRaceAuthority() && StateActor.IsValid())
	{
		return StateActor->RaceTime;
	}
	return Machine.RaceTime;
}

float UUWRaceSubsystem::GetCountdownRemaining() const
{
	if (!HasRaceAuthority() && StateActor.IsValid())
	{
		return StateActor->CountdownRemaining;
	}
	return Machine.CountdownRemaining;
}

int32 UUWRaceSubsystem::GetTotalLaps() const
{
	if (!HasRaceAuthority() && StateActor.IsValid())
	{
		return StateActor->TotalLaps;
	}
	return TotalLaps;
}

FUWRaceStandingEntry UUWRaceSubsystem::MakeEntry(const FUWRaceParticipant& P) const
{
	FUWRaceStandingEntry E;
	E.Racer = P.Actor.Get();
	E.DisplayName = P.DisplayName;
	E.Position = P.Position;
	E.LapsCompleted = P.Tracker.LapsCompleted;
	E.TotalLaps = TotalLaps;
	E.RaceDistance = Gates.IsValid() ? P.Tracker.GetRaceDistance(Gates) : 0.0f;
	E.bFinished = P.bFinished;
	E.bDNF = P.bDNF;
	E.FinishTime = P.FinishTime;
	E.BestLapTime = P.GetBestLap();
	E.HeldItem = P.HeldItem;
	E.HeldItemUses = P.HeldUses;
	E.bShielded = P.ShieldRemaining > 0.0f;
	E.bWrongWay = P.WrongWay.bWrongWay;
	E.bIsAI = P.bIsAI;
	return E;
}

TArray<FUWRaceStandingEntry> UUWRaceSubsystem::GetStandings() const
{
	if (!HasRaceAuthority())
	{
		return StateActor.IsValid() ? StateActor->Standings : TArray<FUWRaceStandingEntry>();
	}
	TArray<FUWRaceStandingEntry> Out;
	Out.Reserve(Participants.Num());
	for (const FUWRaceParticipant& P : Participants)
	{
		Out.Add(MakeEntry(P));
	}
	Out.Sort([](const FUWRaceStandingEntry& A, const FUWRaceStandingEntry& B) { return A.Position < B.Position; });
	return Out;
}

TArray<FUWRaceResult> UUWRaceSubsystem::GetResults() const
{
	if (!HasRaceAuthority())
	{
		return StateActor.IsValid() ? StateActor->Results : TArray<FUWRaceResult>();
	}
	TArray<FUWRaceResult> Out;
	for (const FUWRaceParticipant& P : Participants)
	{
		FUWRaceResult& R = Out.AddDefaulted_GetRef();
		R.Racer = P.Actor.Get();
		R.DisplayName = P.DisplayName;
		R.Position = P.Position;
		R.TotalTime = P.bFinished ? P.FinishTime : 0.0f;
		R.BestLapTime = P.GetBestLap();
		R.LapTimes = P.LapTimes;
		R.bDNF = P.bDNF;
		R.bIsAI = P.bIsAI;
	}
	Out.Sort([](const FUWRaceResult& A, const FUWRaceResult& B) { return A.Position < B.Position; });
	return Out;
}

bool UUWRaceSubsystem::GetStanding(AActor* Racer, FUWRaceStandingEntry& OutEntry) const
{
	if (!Racer)
	{
		return false;
	}
	if (!HasRaceAuthority())
	{
		if (StateActor.IsValid())
		{
			if (const FUWRaceStandingEntry* Found = StateActor->Standings.FindByPredicate([Racer](const FUWRaceStandingEntry& E) { return E.Racer == Racer; }))
			{
				OutEntry = *Found;
				return true;
			}
		}
		return false;
	}
	const FUWRaceParticipant* P = FindParticipant(Racer);
	if (!P)
	{
		return false;
	}
	OutEntry = MakeEntry(*P);
	return true;
}

int32 UUWRaceSubsystem::GetPosition(AActor* Racer) const
{
	FUWRaceStandingEntry E;
	return GetStanding(Racer, E) ? E.Position : 0;
}

float UUWRaceSubsystem::GetRaceDistance(AActor* Racer) const
{
	FUWRaceStandingEntry E;
	return GetStanding(Racer, E) ? E.RaceDistance : 0.0f;
}

AActor* UUWRaceSubsystem::GetRacerAhead(AActor* Racer) const
{
	const int32 Pos = GetPosition(Racer);
	if (Pos <= 1)
	{
		return nullptr;
	}
	for (const FUWRaceStandingEntry& E : GetStandings())
	{
		if (E.Position == Pos - 1)
		{
			return E.Racer;
		}
	}
	return nullptr;
}

AActor* UUWRaceSubsystem::GetRacerBehind(AActor* Racer) const
{
	const int32 Pos = GetPosition(Racer);
	if (Pos <= 0)
	{
		return nullptr;
	}
	for (const FUWRaceStandingEntry& E : GetStandings())
	{
		if (E.Position == Pos + 1)
		{
			return E.Racer;
		}
	}
	return nullptr;
}

FString UUWRaceSubsystem::StandingsToJson() const
{
	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("state"), UWRaceSubsystemPrivate::StateName(GetRaceState()));
	Root->SetNumberField(TEXT("raceTime"), GetRaceTime());
	Root->SetNumberField(TEXT("countdown"), GetCountdownRemaining());
	Root->SetNumberField(TEXT("totalLaps"), GetTotalLaps());
	Root->SetStringField(TEXT("track"), Track.IsValid() ? Track->GetName() : FString());

	TArray<TSharedPtr<FJsonValue>> Rows;
	for (const FUWRaceStandingEntry& E : GetStandings())
	{
		const TSharedRef<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetNumberField(TEXT("position"), E.Position);
		Row->SetStringField(TEXT("racer"), E.Racer ? E.Racer->GetName() : FString());
		Row->SetStringField(TEXT("name"), E.DisplayName);
		Row->SetBoolField(TEXT("ai"), E.bIsAI);
		Row->SetNumberField(TEXT("laps"), E.LapsCompleted);
		Row->SetNumberField(TEXT("raceDistance"), E.RaceDistance);
		Row->SetBoolField(TEXT("finished"), E.bFinished);
		Row->SetBoolField(TEXT("dnf"), E.bDNF);
		Row->SetNumberField(TEXT("finishTime"), E.FinishTime);
		Row->SetNumberField(TEXT("bestLap"), E.BestLapTime);
		Row->SetStringField(TEXT("item"), E.HeldItem.IsValid() ? E.HeldItem.ToString() : FString());
		Row->SetNumberField(TEXT("itemUses"), E.HeldItemUses);
		Row->SetBoolField(TEXT("shield"), E.bShielded);
		Row->SetBoolField(TEXT("wrongWay"), E.bWrongWay);
		Rows.Add(MakeShared<FJsonValueObject>(Row));
	}
	Root->SetArrayField(TEXT("standings"), Rows);

	FString Out;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Out);
	FJsonSerializer::Serialize(Root, Writer);
	return Out;
}

// ---------------------------------------------------------------------------------------------
// Replication mirror
// ---------------------------------------------------------------------------------------------

void UUWRaceSubsystem::SetReplicatedStateActor(AUWRaceStateActor* InActor)
{
	StateActor = InActor;
}

void UUWRaceSubsystem::EnsureStateActor()
{
	if (StateActor.IsValid() || !HasRaceAuthority())
	{
		return;
	}
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Params.ObjectFlags |= RF_Transient;
	StateActor = World->SpawnActor<AUWRaceStateActor>(AUWRaceStateActor::StaticClass(), FTransform::Identity, Params);
}

void UUWRaceSubsystem::SyncStateActor()
{
	AUWRaceStateActor* A = StateActor.Get();
	if (!A || !HasRaceAuthority())
	{
		return;
	}
	A->State = Machine.State;
	A->CountdownRemaining = Machine.CountdownRemaining;
	A->RaceTime = Machine.RaceTime;
	A->TotalLaps = TotalLaps;
	A->Standings = GetStandings();
	if (Machine.State == EUWRaceState::Finished)
	{
		A->Results = GetResults();
	}
	else if (!A->Results.IsEmpty())
	{
		A->Results.Reset();
	}
}

// ---------------------------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------------------------

FUWRaceParticipant* UUWRaceSubsystem::FindParticipant(const AActor* Racer)
{
	return Racer ? Participants.FindByPredicate([Racer](const FUWRaceParticipant& P) { return P.Actor.Get() == Racer; }) : nullptr;
}

const FUWRaceParticipant* UUWRaceSubsystem::FindParticipant(const AActor* Racer) const
{
	return Racer ? Participants.FindByPredicate([Racer](const FUWRaceParticipant& P) { return P.Actor.Get() == Racer; }) : nullptr;
}

const FUWRaceParticipant* UUWRaceSubsystem::FindByPosition(int32 Position) const
{
	return Participants.FindByPredicate([Position](const FUWRaceParticipant& P) { return P.Position == Position; });
}

IUWRaceVehicle* UUWRaceSubsystem::GetVehicle(const FUWRaceParticipant& P) const
{
	return UWRaceVehicle::Resolve(P.Actor.Get());
}
