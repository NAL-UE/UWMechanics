// Copyright NALWorlds Team. All Rights Reserved.
// Adapted from Archipelago BaseClasses.py CollectionState (MIT, LLCoolDave / Berserker66 / CaitSith2) and
// OoT-Randomizer State.py / Search.py (MIT, OoTRandomizer) — see ThirdPartyLicenses/Archipelago-MIT.txt,
// ThirdPartyLicenses/OoT-Randomizer-MIT.txt

#pragma once

#include "CoreMinimal.h"

class FUWLogicModel;

struct FUWLogicPlayerState
{
	/** Count per item id (OoTR solv_items). Only progression items are counted. */
	TArray<int32> Items;
	/** Per local region index. */
	TBitArray<> Reachable;
	/** Per local entrance index: exits of reachable regions whose rule has not passed yet. */
	TBitArray<> Blocked;
	/** Local entrance ids that may be blocked (entries whose bit is clear are skipped and compacted). */
	TArray<int32> BlockedList;
	bool bStale = true;
	bool bInitialized = false;
	bool bUpdating = false;
};

/**
 * What a player could have and reach (Archipelago CollectionState).
 *
 * Region reachability is a cached fixed point, recomputed lazily when the state is stale: only the
 * entrances still blocked are retried (AP blocked_connections / OoTR's failed-exit queue), so collecting
 * one item never re-walks the whole graph. An entrance whose rule reads can_reach(Region) or
 * can_reach_location(...) is re-queued the moment the region it depends on becomes reachable (AP
 * indirect conditions, derived automatically from the compiled rules instead of declared by hand).
 *
 * Copyable by value; copies share the model.
 */
class UWLOGICSOLVER_API FUWLogicState
{
public:
	explicit FUWLogicState(const FUWLogicModel& InModel, bool bWithStartInventory = true);

	/** Collect an item instance; returns true if it changed logic (progression). */
	bool Collect(int32 Instance, int32 FromLocation = INDEX_NONE);
	void CollectId(int32 Player, int32 ItemId, int32 Count = 1);
	/** Uncollect; invalidates the owner's (and dependents') reachability caches. */
	bool Remove(int32 Instance);

	bool CanReachRegion(int32 Region);
	bool CanReachLocation(int32 Location);
	bool CanReachEntrance(int32 Entrance);
	bool Eval(int32 Node);

	int32 Count(int32 Player, int32 ItemId) const
	{
		const TArray<int32>& Items = Players[Player].Items;
		return Items.IsValidIndex(ItemId) ? Items[ItemId] : 0;
	}

	/** Goal of one player, or of every player when INDEX_NONE (AP has_beaten_game). */
	bool HasBeaten(int32 Player = INDEX_NONE);

	/**
	 * AP sweep_for_advancements: collect every reachable, not yet collected progression item at the given
	 * locations (all locations when null) until nothing new is reachable.
	 * @param bStopWhenBeaten  AP can_beat_game: return as soon as every goal holds.
	 * @return HasBeaten() at the end.
	 */
	bool Sweep(const TArray<int32>* Locations = nullptr, bool bStopWhenBeaten = false);

	/** Mark a player (and everyone whose rules read them) for recomputation. */
	void MarkStale(int32 Player);

	const FUWLogicModel& GetModel() const { return *Model; }

	/** Locations whose item this state has collected (AP advancements / locations_checked). */
	TBitArray<> Checked;
	TArray<FUWLogicPlayerState> Players;

private:
	void UpdateReachable(int32 Player);
	void ResetPlayer(int32 Player);

	const FUWLogicModel* Model;
};
