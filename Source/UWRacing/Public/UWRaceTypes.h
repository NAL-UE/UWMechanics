// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "UWRaceTypes.generated.h"

class AActor;

UENUM(BlueprintType)
enum class EUWRaceState : uint8
{
	/** Track and participants are being configured; nothing is counted. */
	Setup,
	/** Racers are on the grid; the clock has not started. */
	Countdown,
	/** Laps, positions, items and catch-up are live. */
	Racing,
	/** Every participant has finished or been marked DNF; results are final. */
	Finished
};

/** One frame of driver intent - what a human stick or an AI writes into IUWRaceVehicle. */
USTRUCT(BlueprintType)
struct UWRACING_API FUWDriverCommand
{
	GENERATED_BODY()

	/** 0..1 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float Throttle = 0.0f;

	/** -1 (left) .. +1 (right) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float Steer = 0.0f;

	/** 0..1 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float Brake = 0.0f;
};

/** The replicated, client-readable view of one participant. */
USTRUCT(BlueprintType)
struct UWRACING_API FUWRaceStandingEntry
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	TObjectPtr<AActor> Racer = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	FString DisplayName;

	/** 1-based live position. */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	int32 Position = 0;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	int32 LapsCompleted = 0;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	int32 TotalLaps = 0;

	/** Distance driven along the track in this race, cm. Basis for gaps and catch-up. */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	float RaceDistance = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	bool bFinished = false;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	bool bDNF = false;

	/** Race time at the finish line, seconds; 0 while racing. */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	float FinishTime = 0.0f;

	/** 0 until a lap has been completed. */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	float BestLapTime = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	FGameplayTag HeldItem;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	int32 HeldItemUses = 0;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	bool bShielded = false;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	bool bWrongWay = false;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	bool bIsAI = false;
};

/** Final classification line. */
USTRUCT(BlueprintType)
struct UWRACING_API FUWRaceResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	TObjectPtr<AActor> Racer = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	FString DisplayName;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	int32 Position = 0;

	/** Seconds from the start signal to the finish line; 0 for a DNF. */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	float TotalTime = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	float BestLapTime = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	TArray<float> LapTimes;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	bool bDNF = false;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	bool bIsAI = false;
};

// ---------------------------------------------------------------------------------------------
// GameplayMessageSubsystem payloads (one struct per UW.Racing.Message.* channel)
// ---------------------------------------------------------------------------------------------

USTRUCT(BlueprintType)
struct UWRACING_API FUWRaceStateMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	EUWRaceState OldState = EUWRaceState::Setup;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	EUWRaceState NewState = EUWRaceState::Setup;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	float RaceTime = 0.0f;
};

USTRUCT(BlueprintType)
struct UWRACING_API FUWRaceLapMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	TObjectPtr<AActor> Racer = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	int32 LapsCompleted = 0;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	int32 TotalLaps = 0;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	float LapTime = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	float RaceTime = 0.0f;
};

USTRUCT(BlueprintType)
struct UWRACING_API FUWRacePositionMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	TObjectPtr<AActor> Racer = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	int32 OldPosition = 0;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	int32 NewPosition = 0;
};

USTRUCT(BlueprintType)
struct UWRACING_API FUWRaceFinishedMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	TObjectPtr<AActor> Racer = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	int32 Position = 0;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	float TotalTime = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	bool bDNF = false;
};

USTRUCT(BlueprintType)
struct UWRACING_API FUWRaceWrongWayMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	TObjectPtr<AActor> Racer = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	bool bWrongWay = false;
};

USTRUCT(BlueprintType)
struct UWRACING_API FUWRaceItemMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	TObjectPtr<AActor> Racer = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	FGameplayTag Item;

	/** For targeted items (Seeker) the racer it was fired at; otherwise null. */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	TObjectPtr<AActor> Target = nullptr;

	/** Uses still held after this event (TripleBoost counts down). */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	int32 UsesLeft = 0;
};

USTRUCT(BlueprintType)
struct UWRACING_API FUWRaceHitMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	TObjectPtr<AActor> Victim = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	TObjectPtr<AActor> Instigator = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	FGameplayTag Item;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	bool bBlockedByShield = false;
};
