// Copyright NALWorlds Team. All Rights Reserved.

#include "UWRaceActors.h"

#include "Components/SphereComponent.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"
#include "UWRaceSubsystem.h"

// ---------------------------------------------------------------------------------------------
// AUWItemBox
// ---------------------------------------------------------------------------------------------

AUWItemBox::AUWItemBox()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;

	PickupSphere = CreateDefaultSubobject<USphereComponent>(TEXT("PickupSphere"));
	PickupSphere->InitSphereRadius(PickupRadius);
	PickupSphere->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	PickupSphere->SetGenerateOverlapEvents(false);
	SetRootComponent(PickupSphere);
}

void AUWItemBox::BeginPlay()
{
	Super::BeginPlay();
	if (PickupSphere)
	{
		PickupSphere->SetSphereRadius(PickupRadius);
	}
	if (UUWRaceSubsystem* Race = GetWorld() ? GetWorld()->GetSubsystem<UUWRaceSubsystem>() : nullptr)
	{
		Race->RegisterItemBox(this);
	}
}

void AUWItemBox::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UUWRaceSubsystem* Race = GetWorld() ? GetWorld()->GetSubsystem<UUWRaceSubsystem>() : nullptr)
	{
		Race->UnregisterItemBox(this);
	}
	Super::EndPlay(EndPlayReason);
}

void AUWItemBox::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AUWItemBox, bAvailable);
}

bool AUWItemBox::Consume()
{
	if (!bAvailable)
	{
		return false;
	}
	bAvailable = false;
	RespawnRemaining = RespawnTime;
	ApplyAvailability();
	return true;
}

void AUWItemBox::TickRespawn(float DeltaSeconds)
{
	if (bAvailable)
	{
		return;
	}
	RespawnRemaining -= DeltaSeconds;
	if (RespawnRemaining <= 0.0f)
	{
		bAvailable = true;
		ApplyAvailability();
	}
}

void AUWItemBox::OnRep_Available()
{
	ApplyAvailability();
}

void AUWItemBox::ApplyAvailability()
{
	SetActorHiddenInGame(!bAvailable);
	OnAvailabilityChanged(bAvailable);
}

// ---------------------------------------------------------------------------------------------
// AUWRaceHazard
// ---------------------------------------------------------------------------------------------

AUWRaceHazard::AUWRaceHazard()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	SetReplicatingMovement(true);

	HitSphere = CreateDefaultSubobject<USphereComponent>(TEXT("HitSphere"));
	HitSphere->InitSphereRadius(HitRadius);
	HitSphere->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	HitSphere->SetGenerateOverlapEvents(false);
	SetRootComponent(HitSphere);
}

void AUWRaceHazard::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AUWRaceHazard, Item);
	DOREPLIFETIME(AUWRaceHazard, DroppedBy);
}

// ---------------------------------------------------------------------------------------------
// AUWRaceStateActor
// ---------------------------------------------------------------------------------------------

AUWRaceStateActor::AUWRaceStateActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	bAlwaysRelevant = true;
	SetNetUpdateFrequency(10.0f);

	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

void AUWRaceStateActor::BeginPlay()
{
	Super::BeginPlay();
	if (!HasAuthority())
	{
		if (UUWRaceSubsystem* Race = GetWorld() ? GetWorld()->GetSubsystem<UUWRaceSubsystem>() : nullptr)
		{
			Race->SetReplicatedStateActor(this);
		}
	}
}

void AUWRaceStateActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AUWRaceStateActor, State);
	DOREPLIFETIME(AUWRaceStateActor, CountdownRemaining);
	DOREPLIFETIME(AUWRaceStateActor, RaceTime);
	DOREPLIFETIME(AUWRaceStateActor, TotalLaps);
	DOREPLIFETIME(AUWRaceStateActor, Standings);
	DOREPLIFETIME(AUWRaceStateActor, Results);
}

void AUWRaceStateActor::OnRep_Standings()
{
	OnStandingsReplicated.Broadcast();
}
