// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "UWScheduleAnchor.generated.h"

/**
 * A named spot schedules can send NPCs to ("Inn.Bed", "Market.Stall3"). Moving the anchor in
 * the level moves every schedule that refers to it, which an explicit FVector cannot do.
 */
UCLASS(BlueprintType, Blueprintable, meta = (DisplayName = "UW Schedule Anchor"))
class UWSCHEDULES_API AUWScheduleAnchor : public AActor
{
	GENERATED_BODY()

public:
	AUWScheduleAnchor();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules")
	FName AnchorName;

	/** Where an NPC should stand; the actor location unless a child scene component moves it. */
	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Schedules")
	FVector GetStandLocation() const { return GetActorLocation(); }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
};
