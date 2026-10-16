// Copyright NALWorlds Team. All Rights Reserved.
// Adapted from Archipelago BaseClasses.py (MultiWorld/Region/Entrance/Location/Item, indirect connections)
// (MIT, LLCoolDave / Berserker66 / CaitSith2) and OoT-Randomizer RuleParser.py (constant folding, BoolOp
// flattening, solver ids) (MIT, OoTRandomizer) — see ThirdPartyLicenses/Archipelago-MIT.txt,
// ThirdPartyLicenses/OoT-Randomizer-MIT.txt

#pragma once

#include "CoreMinimal.h"
#include "UWLogicTypes.h"

struct FUWLogicAst;

/** Compiled rule opcode. Rules are a flat node array; nothing is evaluated from text at runtime. */
enum class EUWLogicOp : uint8
{
	True,
	False,
	Has,      // Player, Index = item id, Count
	Group,    // Player, Index = group id, Count
	Region,   // Index = global region
	Location, // Index = global location
	Not,      // one child
	And,
	Or
};

struct FUWLogicNode
{
	EUWLogicOp Op = EUWLogicOp::True;
	int32 Player = INDEX_NONE;
	int32 Index = INDEX_NONE;
	int32 Count = 1;
	int32 FirstChild = 0;
	int32 NumChildren = 0;
};

/** Per-player item kind (OoTR "solver id"): rules and states index items by this, never by name. */
struct FUWLogicItemInfo
{
	FString Name;
	FName Key;
	EUWLogicItemClass Class = EUWLogicItemClass::Filler;
	TArray<FName> Groups;
	TArray<int32> GroupIds;
	bool bEvent = false;
	bool bReferenced = false;
	/** Copies that exist anywhere: pool + fixed + events + start inventory. */
	int32 Supply = 0;
};

/** One concrete item (a pool copy, a fixed item or an event item). */
struct FUWLogicItemInstance
{
	int32 Player = INDEX_NONE;
	int32 Id = INDEX_NONE;
	EUWLogicItemClass Class = EUWLogicItemClass::Filler;
	int32 Location = INDEX_NONE;
	bool bLocked = false;
	/** Created by padding, not by the author. */
	bool bPadding = false;
};

struct FUWLogicRegion
{
	FString Name;
	int32 Player = INDEX_NONE;
	int32 Local = INDEX_NONE;
	TArray<int32> Exits;
	TArray<int32> Locations;
	/** Same-player entrances whose rule depends on this region being reachable (AP indirect conditions). */
	TArray<int32> IndirectEntrances;
};

struct FUWLogicEntrance
{
	FString Name;
	int32 Player = INDEX_NONE;
	int32 Local = INDEX_NONE;
	int32 From = INDEX_NONE;
	int32 To = INDEX_NONE;
	int32 Rule = 0;
	FString RuleText;
	int32 Reverse = INDEX_NONE;
	FString ShuffleGroup;
	int32 DefIndex = INDEX_NONE;
};

struct FUWLogicLocation
{
	FString Name;
	int32 Player = INDEX_NONE;
	int32 Region = INDEX_NONE;
	int32 Rule = 0;
	FString RuleText;
	int32 Item = INDEX_NONE;
	bool bLocked = false;
	bool bEvent = false;
	EUWLogicLocationType Type = EUWLogicLocationType::Default;
	TArray<FName> AllowedItems;
	TArray<FName> AllowedGroups;
	TArray<FName> ForbiddenGroups;
	bool bOwnItemsOnly = false;
	/** Set by the fill (AP inaccessible_location_rules): unreachable even with every item. */
	bool bForbidImportant = false;
	int32 DefIndex = INDEX_NONE;
};

struct FUWLogicPlayer
{
	FString Name;
	int32 StartRegion = INDEX_NONE;
	EUWLogicAccessibility Accessibility = EUWLogicAccessibility::Full;
	int32 GoalRule = 0;
	FString GoalText;

	TArray<FUWLogicItemInfo> Items;
	TMap<FString, int32> ItemIndex;
	TArray<FString> GroupNames;
	TMap<FString, int32> GroupIndex;
	TArray<TArray<int32>> GroupItems;

	TArray<int32> Regions;
	TArray<int32> Locations;
	TArray<int32> Entrances;
	TMap<FString, int32> RegionIndex;
	TMap<FString, int32> LocationIndex;
	TMap<FString, int32> EntranceIndex;

	/** (item id, count) granted before play. */
	TArray<TPair<int32, int32>> StartInventory;

	/** Players whose rules read this player's items or regions. */
	TArray<int32> DirectWatchers;
	/** Transitive closure of DirectWatchers, without this player: who goes stale when we change. */
	TArray<int32> StaleClosure;
};

/**
 * A compiled (multi)world: Archipelago's MultiWorld in flat arrays. Placements live here (like AP's
 * location.item), so a fill mutates the model and states read it.
 */
class UWLOGICSOLVER_API FUWLogicModel
{
public:
	/** Build from a definition. Errors make the model unusable; warnings do not. */
	bool Compile(const FUWLogicWorldDef& Def, TArray<FString>& OutErrors, TArray<FString>& OutWarnings);

	/** Compile one rule string for Player outside of a world definition (used by the rule checker). */
	int32 CompileRuleText(int32 Player, const FString& Text, const FString& Context, FString& OutError);

	int32 FindPlayer(const FString& NameOrNumber) const;
	int32 FindLocation(int32 Player, const FString& Name) const;
	int32 FindRegion(int32 Player, const FString& Name) const;

	/** Static fill predicate: allow/forbid lists, own-items-only, cross-world flag, forbid-important. */
	bool IsItemAllowed(int32 Location, int32 Instance) const;

	void PlaceItem(int32 Location, int32 Instance);
	void UnplaceItem(int32 Location);

	/** A fresh unplaced instance (padding filler). */
	int32 AddInstance(int32 Player, const FString& ItemName, EUWLogicItemClass Class, bool bPadding);

	bool IsAdvancement(int32 Instance) const
	{
		return Instance != INDEX_NONE && Instances[Instance].Class == EUWLogicItemClass::Progression;
	}

	const FString& ItemName(int32 Instance) const { return Players[Instances[Instance].Player].Items[Instances[Instance].Id].Name; }
	FString LocationLabel(int32 Location) const;
	FString RegionLabel(int32 Region) const;

	/** Rule node to readable text (for reports). */
	FString NodeToString(int32 Node, int32 ViewPlayer) const;

	TArray<FUWLogicPlayer> Players;
	TArray<FUWLogicRegion> Regions;
	TArray<FUWLogicEntrance> Entrances;
	TArray<FUWLogicLocation> Locations;
	TArray<FUWLogicItemInstance> Instances;

	TArray<FUWLogicNode> Nodes;
	TArray<int32> Children;

	bool bCrossWorldItems = true;

	static constexpr int32 TrueNode = 0;
	static constexpr int32 FalseNode = 1;

private:
	int32 GetOrAddItem(int32 Player, const FString& Name);
	int32 GetOrAddGroup(int32 Player, const FString& Name);
	int32 DeclareRegion(int32 Player, const FString& Name);
	int32 CompileAst(const FUWLogicAst& Ast, int32 Owner, FString& OutError);
	int32 AddNode(const FUWLogicNode& Node);
	void CollectRegionDeps(int32 Node, TArray<int32>& OutRegions, TSet<int32>& VisitedLocations) const;
	void AddWatcher(int32 Referenced, int32 Owner);

	TArray<FString>* Warnings = nullptr;
};
