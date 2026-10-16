// Copyright NALWorlds Team. All Rights Reserved.

#include "UWBlastZone.h"

#include "UWFighterComponent.h"
#include "UWFighterMatchSubsystem.h"

#include "Components/BoxComponent.h"
#include "Engine/World.h"

AUWBlastZone::AUWBlastZone()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostPhysics;

	Bounds = CreateDefaultSubobject<UBoxComponent>(TEXT("Bounds"));
	Bounds->SetBoxExtent(FVector(4000.f, 4000.f, 2500.f));
	Bounds->SetCollisionProfileName(TEXT("Trigger"));
	Bounds->SetGenerateOverlapEvents(true);
	SetRootComponent(Bounds);
}

void AUWBlastZone::BeginPlay()
{
	Super::BeginPlay();
	Bounds->OnComponentEndOverlap.AddDynamic(this, &AUWBlastZone::HandleEndOverlap);
	if (UWorld* World = GetWorld())
	{
		if (UUWFighterMatchSubsystem* Match = World->GetSubsystem<UUWFighterMatchSubsystem>())
		{
			Match->RegisterBlastZone(this);
		}
	}
}

void AUWBlastZone::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		if (UUWFighterMatchSubsystem* Match = World->GetSubsystem<UUWFighterMatchSubsystem>())
		{
			Match->UnregisterBlastZone(this);
		}
	}
	Super::EndPlay(EndPlayReason);
}

void AUWBlastZone::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (bPollFighters && HasAuthority())
	{
		EvaluateFighters();
	}
}

bool AUWBlastZone::IsInside(const FVector& WorldLocation) const
{
	// In the box's own space so a rotated or scaled zone still works.
	const FVector Local = Bounds->GetComponentTransform().InverseTransformPosition(WorldLocation);
	const FVector Extent = Bounds->GetUnscaledBoxExtent();
	return FMath::Abs(Local.X) <= Extent.X && FMath::Abs(Local.Y) <= Extent.Y && FMath::Abs(Local.Z) <= Extent.Z;
}

int32 AUWBlastZone::EvaluateFighters()
{
	UWorld* World = GetWorld();
	UUWFighterMatchSubsystem* Match = World ? World->GetSubsystem<UUWFighterMatchSubsystem>() : nullptr;
	if (!Match)
	{
		return 0;
	}
	int32 KOs = 0;
	for (UUWFighterComponent* Fighter : Match->GetFighters())
	{
		if (EvaluateActor(Fighter->GetOwner()))
		{
			++KOs;
		}
	}
	return KOs;
}

bool AUWBlastZone::EvaluateActor(AActor* Actor)
{
	if (!Actor || !HasAuthority())
	{
		return false;
	}
	UUWFighterComponent* Fighter = Actor->FindComponentByClass<UUWFighterComponent>();
	if (!Fighter || Fighter->GetFighterState() == EUWFighterState::KO || IsInside(Actor->GetActorLocation()))
	{
		return false;
	}
	Fighter->KnockOut(this);
	return true;
}

TArray<FVector> AUWBlastZone::GetRespawnLocations() const
{
	TArray<FVector> Out;
	for (const AActor* Point : RespawnPoints)
	{
		if (Point)
		{
			Out.Add(Point->GetActorLocation());
		}
	}
	if (Out.Num() == 0)
	{
		Out.Add(Bounds->GetComponentLocation() + GetActorRotation().RotateVector(DefaultRespawnOffset));
	}
	return Out;
}

void AUWBlastZone::HandleEndOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
	UPrimitiveComponent* OtherComp, int32 OtherBodyIndex)
{
	EvaluateActor(OtherActor);
}
