// Copyright NALWorlds Team. All Rights Reserved.

#include "UWScheduleAnchor.h"

#include "UWScheduleSubsystem.h"

#include "Components/SceneComponent.h"
#include "Engine/World.h"

AUWScheduleAnchor::AUWScheduleAnchor()
{
	PrimaryActorTick.bCanEverTick = false;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

void AUWScheduleAnchor::BeginPlay()
{
	Super::BeginPlay();
	if (UUWScheduleSubsystem* Subsystem = GetWorld() ? GetWorld()->GetSubsystem<UUWScheduleSubsystem>() : nullptr)
	{
		Subsystem->RegisterAnchor(this);
	}
}

void AUWScheduleAnchor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UUWScheduleSubsystem* Subsystem = GetWorld() ? GetWorld()->GetSubsystem<UUWScheduleSubsystem>() : nullptr)
	{
		Subsystem->UnregisterAnchor(this);
	}
	Super::EndPlay(EndPlayReason);
}
