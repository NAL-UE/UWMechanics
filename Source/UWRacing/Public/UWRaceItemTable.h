// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "Math/RandomStream.h"
#include "UWRaceItemTable.generated.h"

/** One item kind and its odds per position band. */
USTRUCT(BlueprintType)
struct UWRACING_API FUWRaceItemEntry
{
	GENERATED_BODY()

	/** A UW.Racing.Item.* tag, or any project tag for a custom item. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	FGameplayTag Item;

	/** How many times the item can be used once held (3 for a triple boost). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing", meta = (ClampMin = "1"))
	int32 Uses = 1;

	/** Relative weight per band, front of the field first. Missing bands count as 0. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	TArray<float> WeightsByBand;
};

/**
 * Position-weighted item odds, the kart-racer way: the leader mostly draws defensive or weak
 * items, the back of the field draws the strong ones. The field is split into NumBands equal
 * bands by normalised position ((Position-1)/(Racers-1)), and each entry carries one weight per
 * band. Rolls take an FRandomStream so a seeded race replays identically.
 */
UCLASS(BlueprintType)
class UWRACING_API UUWRaceItemTable : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	TArray<FUWRaceItemEntry> Entries;

	/** Number of position bands; entries should carry this many weights. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing", meta = (ClampMin = "1"))
	int32 NumBands = 4;

	/** 0 = front band. */
	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	int32 GetBandForPosition(int32 Position, int32 NumRacers) const;

	/** Probability of each entry (same order as Entries) for that position; sums to 1 unless
	 *  every weight is 0, in which case all are 0. */
	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	TArray<float> GetProbabilities(int32 Position, int32 NumRacers) const;

	/**
	 * Draws one item. Returns an empty tag when the band has no weight at all.
	 * @param OutUses  uses of the drawn item.
	 */
	FGameplayTag RollItem(int32 Position, int32 NumRacers, FRandomStream& Stream, int32& OutUses) const;

	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Racing", meta = (DisplayName = "Roll Item"))
	FGameplayTag K2_RollItem(int32 Position, int32 NumRacers, UPARAM(ref) FRandomStream& Stream, int32& OutUses) const;

	/** Uses of Item per its entry, 1 when the table does not list it. */
	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	int32 GetUsesFor(FGameplayTag Item) const;

	/** Fills the table with the built-in items and front-weak / back-strong odds. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Racing")
	void PopulateDefaults();

	/** A transient table with PopulateDefaults applied. */
	static UUWRaceItemTable* CreateDefaultTable(UObject* Outer);

private:
	float GetWeight(const FUWRaceItemEntry& Entry, int32 Band) const;
};
