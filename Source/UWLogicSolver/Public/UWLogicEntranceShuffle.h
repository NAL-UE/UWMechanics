// Copyright NALWorlds Team. All Rights Reserved.
// Adapted from OoT-Randomizer Entrance.py (bind_two_way / reverse entrances) (MIT,
// OoTRandomizer) — see ThirdPartyLicenses/OoT-Randomizer-MIT.txt

#pragma once

#include "CoreMinimal.h"
#include "UWLogicTypes.h"
#include "Math/RandomStream.h"

/**
 * Entrance shuffle for two-way pairs.
 *
 * A pair is an entrance A->B and its Reverse B->A. Within one ShuffleGroup the B sides are permuted:
 * entrance i now leads to B[p(i)], and the reverse of pair p(i) now leads back to A[i], so every door
 * still walks back the way it came. Rules stay on the door they were written for.
 *
 * A layout is accepted only if, with every item owned, each Full player can reach every location and
 * each Minimal player can reach their goal; otherwise it is re-rolled, up to MaxTries.
 */
class UWLOGICSOLVER_API FUWLogicEntranceShuffle
{
public:
	static bool Shuffle(FUWLogicWorldDef& InOutWorld, FRandomStream& Rng, int32 MaxTries,
	                    TArray<FUWLogicEntranceAssignment>& OutAssignments, FString& OutError);

	/** The acceptance test above, on an already wired world. */
	static bool IsLayoutValid(const FUWLogicWorldDef& World, FString& OutReason);
};
