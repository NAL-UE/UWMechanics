// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "UWBlastZone.generated.h"

class UBoxComponent;
class UPrimitiveComponent;

/**
 * The stage's boundary box. A fighter whose location leaves it is KO'd.
 *
 * Detection is a position test, not only an overlap event: a fighter launched fast enough can
 * cross the boundary between two overlap updates, and a teleport generates no end-overlap at
 * all. The end-overlap event is kept as the low-latency path; the per-tick sweep over the
 * match's fighters is the one that cannot miss.
 */
UCLASS(BlueprintType, Blueprintable)
class UWPLATFORMFIGHTER_API AUWBlastZone : public AActor
{
	GENERATED_BODY()

public:
	AUWBlastZone();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UW Mechanics|PlatformFighter")
	TObjectPtr<UBoxComponent> Bounds;

	/** Where KO'd fighters come back. Empty: DefaultRespawnOffset from the zone's centre. */
	UPROPERTY(EditInstanceOnly, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter")
	TArray<TObjectPtr<AActor>> RespawnPoints;

	/** Respawn location relative to the box centre when RespawnPoints is empty. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter")
	FVector DefaultRespawnOffset = FVector(0.f, 0.f, 600.f);

	/** Check every registered fighter each tick. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter")
	bool bPollFighters = true;

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|PlatformFighter")
	bool IsInside(const FVector& WorldLocation) const;

	/** KOs every registered fighter that is outside. Returns how many were KO'd. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "UW Mechanics|PlatformFighter")
	int32 EvaluateFighters();

	/** KOs Actor if it is a live fighter outside the zone. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "UW Mechanics|PlatformFighter")
	bool EvaluateActor(AActor* Actor);

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|PlatformFighter")
	TArray<FVector> GetRespawnLocations() const;

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

private:
	UFUNCTION()
	void HandleEndOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
		UPrimitiveComponent* OtherComp, int32 OtherBodyIndex);
};
