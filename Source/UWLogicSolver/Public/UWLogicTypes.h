// Copyright NALWorlds Team. All Rights Reserved.
// Data model adapted from Archipelago BaseClasses.py (Region/Entrance/Location/Item/ItemClassification)
// (MIT, LLCoolDave / Berserker66 / CaitSith2) and OoT-Randomizer Region.py/Location.py/Entrance.py
// (MIT, OoTRandomizer) — see ThirdPartyLicenses/Archipelago-MIT.txt, ThirdPartyLicenses/OoT-Randomizer-MIT.txt

#pragma once

#include "CoreMinimal.h"
#include "UWLogicTypes.generated.h"

/**
 * What an item does for logic. Mirrors Archipelago's ItemClassification, minus the flags that only
 * matter to its server (skip_balancing, deprioritized).
 *
 * Any item named by a rule is promoted to Progression at compile time, whatever it was declared as:
 * an author who forgets the classification of a key must not get a seed where that key sits behind
 * the door it opens.
 */
UENUM(BlueprintType)
enum class EUWLogicItemClass : uint8
{
	/** Logically relevant: placed with reachability checks, never on excluded or unreachable spots. */
	Progression,
	/** Especially useful but not required: kept off excluded spots. */
	Useful,
	/** Ammo, currency, junk. Placed last with no reachability check. */
	Filler,
	/** Harmful to the finder. Treated as filler by the fill. */
	Trap
};

/** Archipelago accessibility: "full" demands every location be reachable, "minimal" only that the goal is. */
UENUM(BlueprintType)
enum class EUWLogicAccessibility : uint8
{
	Full,
	Minimal
};

/** Archipelago LocationProgressType. */
UENUM(BlueprintType)
enum class EUWLogicLocationType : uint8
{
	Default,
	/** Gets progression first if any fits. */
	Priority,
	/** Never holds progression or useful items (a spot the author considers too tedious to require). */
	Excluded
};

/** One item kind in a player's pool (Count copies), or one start-inventory grant. */
USTRUCT(BlueprintType)
struct UWLOGICSOLVER_API FUWLogicItemDef
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	FString Name;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	EUWLogicItemClass Classification = EUWLogicItemClass::Filler;

	/** Group names for group(Name, n) rules and for location allow/forbid predicates. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	TArray<FString> Groups;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver", meta = (ClampMin = "0"))
	int32 Count = 1;
};

USTRUCT(BlueprintType)
struct UWLOGICSOLVER_API FUWLogicRegionDef
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	FString Name;
};

/**
 * A directed connection From -> To, passable when Rule holds. Two entrances that name each other in
 * Reverse form a two-way pair; pairs sharing a non-empty ShuffleGroup are shuffled together.
 */
USTRUCT(BlueprintType)
struct UWLOGICSOLVER_API FUWLogicEntranceDef
{
	GENERATED_BODY()

	/** Defaults to "From -> To" when empty. Must be unique per player. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	FString Name;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	FString From;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	FString To;

	/** Rule language expression; empty means always passable. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	FString Rule;

	/** Name of the entrance that walks back the other way, for two-way pairs. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	FString Reverse;

	/** Non-empty: this pair takes part in entrance shuffle with the other pairs of the same group. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	FString ShuffleGroup;
};

/**
 * A spot that holds one item. Item set = fixed (hand-authored, or plando); empty = filled by generate().
 * An event location holds an event item that exists only for logic (a boss defeated, a switch thrown);
 * its item defaults to the location's own name.
 */
USTRUCT(BlueprintType)
struct UWLOGICSOLVER_API FUWLogicLocationDef
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	FString Name;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	FString Region;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	FString Rule;

	/** Fixed item name; empty = to be filled. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	FString Item;

	/** Owner of the fixed item, by player name; empty = this location's player. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	FString ItemPlayer;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	bool bEvent = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	EUWLogicLocationType Type = EUWLogicLocationType::Default;

	/** If this or AllowedGroups is non-empty, only items named here or in an allowed group may go here. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	TArray<FString> AllowedItems;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	TArray<FString> AllowedGroups;

	/** Items in any of these groups may never go here. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	TArray<FString> ForbiddenGroups;

	/** Only items owned by this location's player (OoTR's "own dungeon" keys in multiworld). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	bool bOwnItemsOnly = false;
};

/** One player's world. In a multiworld every player has their own regions, items and goal. */
USTRUCT(BlueprintType)
struct UWLOGICSOLVER_API FUWLogicPlayerDef
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	FString Name;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	FString StartRegion = TEXT("Start");

	/** The player's win condition, in the rule language. Empty = always won. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	FString Goal;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	EUWLogicAccessibility Accessibility = EUWLogicAccessibility::Full;

	/** Optional: regions named by an entrance, location or StartRegion are declared implicitly. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	TArray<FUWLogicRegionDef> Regions;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	TArray<FUWLogicEntranceDef> Entrances;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	TArray<FUWLogicLocationDef> Locations;

	/** The item pool generate() distributes over the empty locations of all players. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	TArray<FUWLogicItemDef> Items;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	TArray<FUWLogicItemDef> StartInventory;
};

/** A whole (multi)world: everything the solver needs. */
USTRUCT(BlueprintType)
struct UWLOGICSOLVER_API FUWLogicWorldDef
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	TArray<FUWLogicPlayerDef> Players;

	/** Shuffle two-way entrance pairs that carry a ShuffleGroup before filling. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	bool bShuffleEntrances = false;

	/** Multiworld: may one player's items land in another player's world? */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	bool bCrossWorldItems = true;

	/** Top up a player's pool with FillerItemName when they have more empty locations than items. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	bool bPadWithFiller = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	FString FillerItemName = TEXT("Nothing");

	/** Whole-generation retries (entrance shuffle + fill) before generate() gives up. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver", meta = (ClampMin = "1"))
	int32 MaxAttempts = 10;
};

/** Item at a location. Player/ItemPlayer are player names. */
USTRUCT(BlueprintType)
struct UWLOGICSOLVER_API FUWLogicPlacement
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	FString Player;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	FString Location;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	FString ItemPlayer;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	FString Item;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	EUWLogicItemClass Classification = EUWLogicItemClass::Filler;
};

/** Where a shuffled entrance now leads. */
USTRUCT(BlueprintType)
struct UWLOGICSOLVER_API FUWLogicEntranceAssignment
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	FString Player;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	FString Entrance;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	FString From;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	FString To;
};

/** One playthrough sphere: everything collectable with the items of the lower spheres. */
USTRUCT(BlueprintType)
struct UWLOGICSOLVER_API FUWLogicSphere
{
	GENERATED_BODY()

	/** 0 = required start inventory (Location empty), 1.. = collection spheres. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	int32 Index = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	TArray<FUWLogicPlacement> Entries;
};

/** Why one location cannot be reached. */
USTRUCT(BlueprintType)
struct UWLOGICSOLVER_API FUWLogicUnreachable
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	FString Player;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	FString Location;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	FString Region;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	bool bRegionReachable = false;

	/** Human-readable: the failing rule(s), reduced to what is missing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	FString Reason;

	/** Items the blocking rules ask for that the final state lacks, with where those items are. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	TArray<FString> MissingItems;
};

/** validate(): is this world completable, and if not, why. */
USTRUCT(BlueprintType)
struct UWLOGICSOLVER_API FUWLogicValidationReport
{
	GENERATED_BODY()

	/** No compile errors (rules parse, names resolve). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	bool bValid = false;

	/** Every goal holds using only the items already placed (+ start inventory). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	bool bBeatable = false;

	/** Every location reachable using only placed items. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	bool bAllLocationsReachable = false;

	/** Unplaced pool items exist; bBeatableWithPool assumes they will all be found (what generate() needs). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	bool bHasUnplacedPool = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	bool bBeatableWithPool = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	int32 NumLocations = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	int32 NumReachable = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	TArray<FUWLogicUnreachable> Unreachable;

	/** "Player: Region" for every region no path leads to. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	TArray<FString> UnreachableRegions;

	/** Per unmet goal: "Player: <what is missing>". */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	TArray<FString> UnmetGoals;

	/** Minimal playthrough, when beatable. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	TArray<FUWLogicSphere> Spheres;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	TArray<FString> Errors;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	TArray<FString> Warnings;
};

/** generate(): a seeded placement. */
USTRUCT(BlueprintType)
struct UWLOGICSOLVER_API FUWLogicGenerateResult
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	bool bSuccess = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	int32 Seed = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	int32 Attempts = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	FString Error;

	/** Every non-event location and what it now holds, fixed items included. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	TArray<FUWLogicPlacement> Placements;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	TArray<FUWLogicEntranceAssignment> Entrances;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	TArray<FUWLogicSphere> Spheres;

	/** The input world with every location's Item filled and entrances rewired: feed it to validate(). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	FUWLogicWorldDef World;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	TArray<FString> Warnings;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|LogicSolver")
	double ElapsedMs = 0.0;
};
