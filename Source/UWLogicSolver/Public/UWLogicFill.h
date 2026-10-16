// Copyright NALWorlds Team. All Rights Reserved.
// Adapted from Archipelago Fill.py (fill_restrictive, remaining_fill, accessibility_corrections,
// inaccessible_location_rules, distribute_items_restrictive) and BaseClasses.py fulfills_accessibility
// (MIT, LLCoolDave / Berserker66 / CaitSith2), and OoT-Randomizer Fill.py (restricted items placed first
// against a search holding every other item, fill_restrictive_fast) (MIT, OoTRandomizer) — see
// ThirdPartyLicenses/Archipelago-MIT.txt, ThirdPartyLicenses/OoT-Randomizer-MIT.txt

#pragma once

#include "CoreMinimal.h"
#include "Math/RandomStream.h"
#include "UWLogicState.h"

class FUWLogicModel;

struct FUWLogicFillOptions
{
	/** On a dead end, try swapping with already placed items (AP swap), safe swaps before unsafe ones. */
	bool bSwap = true;
	/** Leave unplaceable items in the pool instead of failing. */
	bool bAllowPartial = false;
	/**
	 * AP one_item_per_player: place one item per player against a single maximum-exploration state. In a
	 * multiworld this divides sweeps by the player count, at the cost of a slight bias toward earlier
	 * locations (each item is placed reachable without the others of its group).
	 */
	bool bOneItemPerPlayer = true;
};

/**
 * Assumed fill. Items are placed "in reverse": the maximum-exploration state assumes every item still to
 * be placed is already owned, so an item placed at a location reachable in that state can always be
 * collected before it is needed. Deterministic for a given FRandomStream.
 */
class UWLOGICSOLVER_API FUWLogicFiller
{
public:
	FUWLogicFiller(FUWLogicModel& InModel, FRandomStream& InRng, bool bInPadWithFiller, const FString& InFillerName);

	/** AP distribute_items_restrictive over every player. */
	bool DistributeItems(FString& OutError, TArray<FString>& OutWarnings);

	/** AP fill_restrictive. Locations and Pool are consumed (placed entries removed). */
	bool FillRestrictive(const FUWLogicState& Base, TArray<int32>& Locations, TArray<int32>& Pool,
	                     const FUWLogicFillOptions& Options, FString& OutError);

	/** AP remaining_fill / OoTR fill_restrictive_fast: item predicates only, no reachability, swap on dead end. */
	bool RemainingFill(TArray<int32>& Locations, TArray<int32>& Pool, FString& OutError);

	/** AP accessibility_corrections: pull progression of non-minimal players out of spots unreachable for minimal players. */
	bool AccessibilityCorrections(const FUWLogicState& Base, TArray<int32>& Locations, FString& OutError);

	/** AP inaccessible_location_rules: spots unreachable even with every item may not hold important items. */
	void InaccessibleLocationRules(const FUWLogicState& Base, const TArray<int32>& Locations);

	/** AP fulfills_accessibility: goal beatable and every location the accessibility settings demand is reachable. */
	static bool FulfillsAccessibility(const FUWLogicModel& Model, FString& OutMissing);

	/** AP sweep_from_pool: copy Base, own Pool, sweep the placed progression. */
	FUWLogicState SweepFromPool(const FUWLogicState& Base, const TArray<int32>& Pool) const;

	bool CanFill(FUWLogicState& State, int32 Location, int32 Instance, bool bCheckAccess) const;

private:
	FUWLogicModel& Model;
	FRandomStream& Rng;
	bool bPadWithFiller;
	FString FillerName;
	/** Useful/filler placements of every RemainingFill pass so far. A later pass may swap with them: an
	 *  allow-list slot can otherwise be starved by an earlier pass putting its only fitting item elsewhere. */
	TArray<int32> NonProgressionPlacements;

	template <typename T>
	void Shuffle(TArray<T>& Array)
	{
		for (int32 I = Array.Num() - 1; I > 0; --I)
		{
			const int32 J = Rng.RandRange(0, I);
			Array.Swap(I, J);
		}
	}
};
