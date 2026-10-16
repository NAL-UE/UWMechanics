// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameplayTagContainer.h"
#include "UWRaceTypes.h"
#include "UWRaceActors.generated.h"

class USphereComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FUWOnRaceStandingsReplicated);

/**
 * Item pickup. Driving within PickupRadius breaks the box and - if the racer's item slot is
 * empty - grants an item rolled from the race's item table for the racer's position. The box
 * comes back after RespawnTime.
 *
 * Pickup is detected by the race subsystem from racer positions (like checkpoints), so it is
 * deterministic and server-side; the sphere is only the designer's view of the radius.
 */
UCLASS(Blueprintable)
class UWRACING_API AUWItemBox : public AActor
{
	GENERATED_BODY()

public:
	AUWItemBox();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UW Mechanics|Racing")
	TObjectPtr<USphereComponent> PickupSphere;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float PickupRadius = 250.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float RespawnTime = 3.0f;

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	bool IsAvailable() const { return bAvailable; }

	/** Server: break the box. False when it is already broken. */
	bool Consume();

	/** Server: count down the respawn. */
	void TickRespawn(float DeltaSeconds);

	/** Cosmetic hook on every machine. */
	UFUNCTION(BlueprintImplementableEvent, Category = "UW Mechanics|Racing")
	void OnAvailabilityChanged(bool bNowAvailable);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION()
	void OnRep_Available();

private:
	void ApplyAvailability();

	UPROPERTY(ReplicatedUsing = OnRep_Available)
	bool bAvailable = true;

	float RespawnRemaining = 0.0f;
};

/**
 * A dropped hazard (the Banana item): spins out the first racer that drives within HitRadius.
 * Subclass it in Blueprint for visuals and set the subclass on the race subsystem.
 */
UCLASS(Blueprintable)
class UWRACING_API AUWRaceHazard : public AActor
{
	GENERATED_BODY()

public:
	AUWRaceHazard();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UW Mechanics|Racing")
	TObjectPtr<USphereComponent> HitSphere;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float HitRadius = 180.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float SpinOutDuration = 1.2f;

	/** The racer who dropped it cannot hit it for this long (it spawns right behind them). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float OwnerImmunity = 1.0f;

	/** Seconds before it disappears on its own; 0 = until hit or race end. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float Lifetime = 0.0f;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "UW Mechanics|Racing")
	FGameplayTag Item;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "UW Mechanics|Racing")
	TObjectPtr<AActor> DroppedBy = nullptr;

	float Age = 0.0f;

	/** Cosmetic hook: something hit it (it is destroyed right after). */
	UFUNCTION(BlueprintImplementableEvent, Category = "UW Mechanics|Racing")
	void OnHazardHit(AActor* Victim, bool bBlockedByShield);

protected:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
};

/**
 * Replicated mirror of the race for clients: state, clock and standings. The server's race
 * subsystem spawns it and writes it every tick; clients' subsystems read from it.
 */
UCLASS(NotBlueprintable)
class UWRACING_API AUWRaceStateActor : public AActor
{
	GENERATED_BODY()

public:
	AUWRaceStateActor();

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "UW Mechanics|Racing")
	EUWRaceState State = EUWRaceState::Setup;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "UW Mechanics|Racing")
	float CountdownRemaining = 0.0f;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "UW Mechanics|Racing")
	float RaceTime = 0.0f;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "UW Mechanics|Racing")
	int32 TotalLaps = 0;

	UPROPERTY(ReplicatedUsing = OnRep_Standings, BlueprintReadOnly, Category = "UW Mechanics|Racing")
	TArray<FUWRaceStandingEntry> Standings;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "UW Mechanics|Racing")
	TArray<FUWRaceResult> Results;

	/** Fires on clients when new standings arrive. */
	UPROPERTY(BlueprintAssignable, Category = "UW Mechanics|Racing")
	FUWOnRaceStandingsReplicated OnStandingsReplicated;

protected:
	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION()
	void OnRep_Standings();
};
