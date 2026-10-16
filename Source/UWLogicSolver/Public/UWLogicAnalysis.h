// Copyright NALWorlds Team. All Rights Reserved.
// Adapted from Archipelago BaseClasses.py Spoiler.create_playthrough (MIT, LLCoolDave /
// Berserker66 / CaitSith2) — see ThirdPartyLicenses/Archipelago-MIT.txt

#pragma once

#include "CoreMinimal.h"
#include "UWLogicTypes.h"

class FUWLogicModel;
class FUWLogicState;

/** An item a failing rule asks for. */
struct FUWLogicMissingItem
{
	int32 Player = INDEX_NONE;
	int32 Id = INDEX_NONE;
	int32 Needed = 1;
};

class UWLOGICSOLVER_API FUWLogicAnalysis
{
public:
	/**
	 * AP create_playthrough: collection spheres of the progression placed in the model, culled to what is
	 * actually required to beat every goal, then re-sphered (culling can move a requirement to a later
	 * sphere). Sphere 0 lists the start-inventory items the goal needs.
	 * @return false if the world is not beatable with its current placement.
	 */
	static bool CreatePlaythrough(const FUWLogicModel& Model, TArray<FUWLogicSphere>& OutSpheres, FString& OutError);

	/** Reachability report with explanations, using only placed items (+ start inventory). */
	static void Validate(const FUWLogicModel& Model, FUWLogicValidationReport& OutReport);

	/**
	 * Reduce a failing rule to what is missing in State ("Hookshot and (Bow or count(Key, 3) (have 1))").
	 * Appends each missing item to OutMissing. Returns empty if the rule holds.
	 */
	static FString ExplainRule(const FUWLogicModel& Model, FUWLogicState& State, int32 Node, int32 ViewPlayer,
	                           TArray<FUWLogicMissingItem>& OutMissing);

	/** "Hookshot: have 0/1; at Boss Chest (unreachable)" — where the copies of an item are. */
	static FString DescribeItemWhereabouts(const FUWLogicModel& Model, FUWLogicState& State, int32 Player, int32 ItemId,
	                                       int32 Needed, int32 ViewPlayer);

	static FUWLogicPlacement MakePlacement(const FUWLogicModel& Model, int32 Location);
};
