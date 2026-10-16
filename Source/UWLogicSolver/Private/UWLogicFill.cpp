// Copyright NALWorlds Team. All Rights Reserved.
// Adapted from Archipelago Fill.py / BaseClasses.py (MIT, LLCoolDave / Berserker66 / CaitSith2) and
// OoT-Randomizer Fill.py (MIT, OoTRandomizer) — see ThirdPartyLicenses/Archipelago-MIT.txt,
// ThirdPartyLicenses/OoT-Randomizer-MIT.txt

#include "UWLogicFill.h"
#include "UWLogicModel.h"
#include "Algo/StableSort.h"

namespace UWLogicFillPrivate
{
	static uint64 SwapKey(const FUWLogicItemInstance& I, bool bUnsafe)
	{
		return (uint64(uint32(I.Player)) << 33) | (uint64(uint32(I.Id)) << 1) | (bUnsafe ? 1ull : 0ull);
	}

	static bool SameKind(const FUWLogicItemInstance& A, const FUWLogicItemInstance& B)
	{
		return A.Player == B.Player && A.Id == B.Id;
	}
}

FUWLogicFiller::FUWLogicFiller(FUWLogicModel& InModel, FRandomStream& InRng, bool bInPadWithFiller, const FString& InFillerName)
	: Model(InModel)
	, Rng(InRng)
	, bPadWithFiller(bInPadWithFiller)
	, FillerName(InFillerName.TrimStartAndEnd().IsEmpty() ? FString(TEXT("Nothing")) : InFillerName.TrimStartAndEnd())
{
}

FUWLogicState FUWLogicFiller::SweepFromPool(const FUWLogicState& Base, const TArray<int32>& Pool) const
{
	FUWLogicState NewState = Base;
	for (int32 Inst : Pool)
	{
		NewState.Collect(Inst);
	}
	NewState.Sweep();
	return NewState;
}

bool FUWLogicFiller::CanFill(FUWLogicState& State, int32 Location, int32 Instance, bool bCheckAccess) const
{
	const FUWLogicLocation& L = Model.Locations[Location];
	if (L.Item != INDEX_NONE)
	{
		return false;
	}
	const FUWLogicItemInstance& I = Model.Instances[Instance];
	if (L.Type == EUWLogicLocationType::Excluded
		&& (I.Class == EUWLogicItemClass::Progression || I.Class == EUWLogicItemClass::Useful))
	{
		return false;
	}
	if (!Model.IsItemAllowed(Location, Instance))
	{
		return false;
	}
	return !bCheckAccess || State.CanReachLocation(Location);
}

bool FUWLogicFiller::FillRestrictive(const FUWLogicState& Base, TArray<int32>& Locations, TArray<int32>& Pool,
                                     const FUWLogicFillOptions& Options, FString& OutError)
{
	using namespace UWLogicFillPrivate;

	TArray<int32> Unplaced;
	TArray<int32> Placements;
	bool bCleanupRequired = false;
	TMap<uint64, int32> SwapCounts;
	const int32 NP = Model.Players.Num();

	while (Locations.Num() > 0 && Pool.Num() > 0)
	{
		// Items are popped from the end of the pool; with one-item-per-player, the last item of each player.
		TArray<int32> ToPlace;
		if (Options.bOneItemPerPlayer && NP > 1)
		{
			TBitArray<> Taken(false, NP);
			for (int32 I = Pool.Num() - 1; I >= 0; --I)
			{
				const int32 P = Model.Instances[Pool[I]].Player;
				if (!Taken[P])
				{
					Taken[P] = true;
					ToPlace.Add(Pool[I]);
					Pool.RemoveAt(I, EAllowShrinking::No);
				}
			}
		}
		else
		{
			ToPlace.Add(Pool.Pop(EAllowShrinking::No));
		}

		// Everything not yet placed (still pooled, or found unplaceable) counts as owned.
		TArray<int32> Assumed = Pool;
		Assumed.Append(Unplaced);
		FUWLogicState MaxState = SweepFromPool(Base, Assumed);
		const bool bHasBeaten = MaxState.HasBeaten();

		for (int32 K = 0; K < ToPlace.Num(); ++K)
		{
			const int32 Item = ToPlace[K];
			if (Locations.Num() == 0)
			{
				for (int32 R = K; R < ToPlace.Num(); ++R) { Unplaced.Add(ToPlace[R]); }
				break;
			}
			const FUWLogicItemInstance& ItemInst = Model.Instances[Item];

			// Minimal accessibility only cares whether the goal is still reachable without this item.
			const bool bPerformAccessCheck =
				Model.Players[ItemInst.Player].Accessibility == EUWLogicAccessibility::Minimal ? !bHasBeaten : true;

			int32 Spot = INDEX_NONE;
			for (int32 I = 0; I < Locations.Num(); ++I)
			{
				if (CanFill(MaxState, Locations[I], Item, bPerformAccessCheck))
				{
					Spot = Locations[I];
					Locations.RemoveAt(I, EAllowShrinking::No);
					break;
				}
			}

			if (Spot == INDEX_NONE && Options.bSwap)
			{
				// Try swapping with an earlier placement: first assuming nothing extra (safe), then assuming
				// the displaced item can still be had first (unsafe — repaired by the cleanup pass below).
				for (int32 Unsafe = 0; Unsafe < 2 && Spot == INDEX_NONE; ++Unsafe)
				{
					for (int32 I = 0; I < Placements.Num(); ++I)
					{
						const int32 SwapLoc = Placements[I];
						const int32 Placed = Model.Locations[SwapLoc].Item;
						const FUWLogicItemInstance& PlacedInst = Model.Instances[Placed];
						if (SameKind(PlacedInst, ItemInst))
						{
							continue;
						}
						// Unplaceable items can otherwise be swapped back and forth for ever.
						const uint64 Key = SwapKey(PlacedInst, Unsafe != 0);
						const int32 SwapCount = SwapCounts.FindRef(Key);
						if (SwapCount > 1)
						{
							continue;
						}

						Model.UnplaceItem(SwapLoc);
						TArray<int32> SwapPool = Pool;
						SwapPool.Append(Unplaced);
						if (Unsafe)
						{
							SwapPool.Add(Placed);
						}
						FUWLogicState SwapState = SweepFromPool(Base, SwapPool);
						if (CanFill(SwapState, SwapLoc, Item, bPerformAccessCheck))
						{
							Spot = SwapLoc;
							Placements.RemoveAt(I);
							SwapCounts.Add(Key, SwapCount + 1);
							bCleanupRequired = true;
							// The displaced item goes back on top of the pool and is placed next.
							Pool.Add(Placed);
							break;
						}
						Model.PlaceItem(SwapLoc, Placed);
					}
				}
			}

			if (Spot == INDEX_NONE)
			{
				Unplaced.Add(Item);
				continue;
			}
			Model.PlaceItem(Spot, Item);
			Placements.Add(Spot);
		}
	}

	if (bCleanupRequired)
	{
		// Unsafe swaps assumed an order of collection; verify every placement against the real fill.
		FUWLogicState Check = SweepFromPool(Base, TArray<int32>());
		for (int32 Loc : Placements)
		{
			const int32 Inst = Model.Locations[Loc].Item;
			if (Model.Players[Model.Instances[Inst].Player].Accessibility != EUWLogicAccessibility::Minimal
				&& !Check.CanReachLocation(Loc))
			{
				Model.UnplaceItem(Loc);
				Unplaced.Add(Inst);
				Locations.Add(Loc);
			}
		}
	}

	Pool.Append(Unplaced);
	if (!Options.bAllowPartial && Unplaced.Num() > 0)
	{
		TArray<FString> Names;
		for (int32 Inst : Unplaced)
		{
			Names.Add(FString::Printf(TEXT("%s (%s)"), *Model.ItemName(Inst), *Model.Players[Model.Instances[Inst].Player].Name));
		}
		OutError = FString::Printf(TEXT("no reachable location accepts %d item(s): %s; %d location(s) left unfilled"),
			Unplaced.Num(), *FString::Join(Names, TEXT(", ")), Locations.Num());
		return false;
	}
	return true;
}

bool FUWLogicFiller::RemainingFill(TArray<int32>& Locations, TArray<int32>& Pool, FString& OutError)
{
	using namespace UWLogicFillPrivate;

	TArray<int32> Unplaced;
	TArray<int32>& Placements = NonProgressionPlacements;
	TMap<uint64, int32> SwapCounts;
	FUWLogicState Unused(Model, false);

	while (Locations.Num() > 0 && Pool.Num() > 0)
	{
		const int32 Item = Pool.Pop(EAllowShrinking::No);
		int32 Spot = INDEX_NONE;
		for (int32 I = 0; I < Locations.Num(); ++I)
		{
			if (CanFill(Unused, Locations[I], Item, false))
			{
				Spot = Locations[I];
				Locations.RemoveAt(I, EAllowShrinking::No);
				break;
			}
		}
		if (Spot == INDEX_NONE)
		{
			for (int32 I = 0; I < Placements.Num(); ++I)
			{
				const int32 SwapLoc = Placements[I];
				const int32 Placed = Model.Locations[SwapLoc].Item;
				// Excluded locations were filled by the filler pass; never move something better into one.
				if (Model.Locations[SwapLoc].Type == EUWLogicLocationType::Excluded
					&& (Model.Instances[Item].Class == EUWLogicItemClass::Progression || Model.Instances[Item].Class == EUWLogicItemClass::Useful))
				{
					continue;
				}
				const uint64 Key = SwapKey(Model.Instances[Placed], false);
				const int32 SwapCount = SwapCounts.FindRef(Key);
				if (SwapCount > 1)
				{
					continue;
				}
				Model.UnplaceItem(SwapLoc);
				if (CanFill(Unused, SwapLoc, Item, false))
				{
					Spot = SwapLoc;
					Placements.RemoveAt(I);
					SwapCounts.Add(Key, SwapCount + 1);
					Pool.Add(Placed);
					break;
				}
				Model.PlaceItem(SwapLoc, Placed);
			}
		}
		if (Spot == INDEX_NONE)
		{
			Unplaced.Add(Item);
			continue;
		}
		Model.PlaceItem(Spot, Item);
		Placements.Add(Spot);
	}

	if (Unplaced.Num() > 0 && Locations.Num() > 0)
	{
		TArray<FString> Names;
		for (int32 Inst : Unplaced) { Names.Add(Model.ItemName(Inst)); }
		TArray<FString> Locs;
		for (int32 L : Locations) { Locs.Add(Model.LocationLabel(L)); }
		OutError = FString::Printf(TEXT("item predicates leave %d item(s) [%s] with no allowed location among [%s]"),
			Unplaced.Num(), *FString::Join(Names, TEXT(", ")), *FString::Join(Locs, TEXT(", ")));
		Pool.Append(Unplaced);
		return false;
	}
	Pool.Append(Unplaced);
	return true;
}

bool FUWLogicFiller::AccessibilityCorrections(const FUWLogicState& Base, TArray<int32>& Locations, FString& OutError)
{
	TArray<int32> Pool;
	FUWLogicState MaxState = SweepFromPool(Base, Pool);
	TArray<int32> Unreachable;
	for (int32 L = 0; L < Model.Locations.Num(); ++L)
	{
		const FUWLogicLocation& Loc = Model.Locations[L];
		if (Model.Players[Loc.Player].Accessibility == EUWLogicAccessibility::Minimal && !MaxState.CanReachLocation(L))
		{
			Unreachable.Add(L);
		}
	}
	for (int32 L : Unreachable)
	{
		const FUWLogicLocation& Loc = Model.Locations[L];
		if (Loc.Item != INDEX_NONE && Model.IsAdvancement(Loc.Item) && !Loc.bLocked && !Loc.bEvent
			&& Model.Players[Model.Instances[Loc.Item].Player].Accessibility != EUWLogicAccessibility::Minimal)
		{
			Pool.Add(Loc.Item);
			Model.UnplaceItem(L);
			Locations.Add(L);
		}
	}
	if (Pool.Num() > 0 && Locations.Num() > 0)
	{
		Algo::StableSortBy(Locations, [this](int32 L) { return Model.Locations[L].Type == EUWLogicLocationType::Priority ? 0 : 1; });
		FUWLogicFillOptions Options;
		return FillRestrictive(Base, Locations, Pool, Options, OutError);
	}
	return true;
}

void FUWLogicFiller::InaccessibleLocationRules(const FUWLogicState& Base, const TArray<int32>& Locations)
{
	FUWLogicState MaxState = SweepFromPool(Base, TArray<int32>());
	for (int32 L : Locations)
	{
		if (!MaxState.CanReachLocation(L))
		{
			Model.Locations[L].bForbidImportant = true;
		}
	}
}

bool FUWLogicFiller::FulfillsAccessibility(const FUWLogicModel& Model, FString& OutMissing)
{
	FUWLogicState State(Model);
	auto IsFull = [&](int32 P) { return Model.Players[P].Accessibility == EUWLogicAccessibility::Full; };
	auto IsMinimal = [&](int32 P) { return Model.Players[P].Accessibility == EUWLogicAccessibility::Minimal; };

	// Which locations must be reachable: every location of a full player, and any location holding an
	// item that belongs to a non-minimal player.
	auto Required = [&](int32 L)
	{
		const FUWLogicLocation& Loc = Model.Locations[L];
		return IsFull(Loc.Player) || (Loc.Item != INDEX_NONE && !IsMinimal(Model.Instances[Loc.Item].Player));
	};
	auto Relevant = [&](int32 L)
	{
		return IsFull(Model.Locations[L].Player) || Model.IsAdvancement(Model.Locations[L].Item);
	};

	TArray<int32> Remaining;
	for (int32 L = 0; L < Model.Locations.Num(); ++L)
	{
		if (Relevant(L)) { Remaining.Add(L); }
	}

	bool bBeatable = State.HasBeaten();
	auto AllDone = [&]()
	{
		if (!bBeatable) { return false; }
		for (int32 L : Remaining) { if (Required(L)) { return false; } }
		return true;
	};
	if (AllDone()) { return true; }

	TArray<int32> Sphere;
	while (Remaining.Num() > 0)
	{
		Sphere.Reset();
		for (int32 N = Remaining.Num() - 1; N >= 0; --N)
		{
			if (State.CanReachLocation(Remaining[N]))
			{
				Sphere.Add(Remaining[N]);
				Remaining.RemoveAt(N, EAllowShrinking::No);
			}
		}
		if (Sphere.Num() == 0)
		{
			TArray<FString> Names;
			for (int32 L : Remaining)
			{
				if (Required(L) && Names.Num() < 10) { Names.Add(Model.LocationLabel(L)); }
			}
			OutMissing = bBeatable
				? FString::Printf(TEXT("unreachable required locations: %s"), *FString::Join(Names, TEXT(", ")))
				: FString::Printf(TEXT("goal not reachable; stuck with %d location(s) left (e.g. %s)"), Remaining.Num(), *FString::Join(Names, TEXT(", ")));
			return false;
		}
		for (int32 L : Sphere)
		{
			if (Model.Locations[L].Item != INDEX_NONE)
			{
				State.Collect(Model.Locations[L].Item, L);
			}
		}
		if (State.HasBeaten()) { bBeatable = true; }
		if (AllDone()) { return true; }
	}
	if (!bBeatable)
	{
		OutMissing = TEXT("every location collected but the goal still does not hold");
	}
	return bBeatable;
}

bool FUWLogicFiller::DistributeItems(FString& OutError, TArray<FString>& OutWarnings)
{
	const int32 NP = Model.Players.Num();

	TArray<int32> FillLocations;
	for (int32 L = 0; L < Model.Locations.Num(); ++L)
	{
		if (!Model.Locations[L].bEvent && Model.Locations[L].Item == INDEX_NONE)
		{
			FillLocations.Add(L);
		}
	}
	TArray<int32> ItemPool;
	for (int32 I = 0; I < Model.Instances.Num(); ++I)
	{
		if (Model.Instances[I].Location == INDEX_NONE)
		{
			ItemPool.Add(I);
		}
	}

	// Balance counts per player before shuffling (AP reports per-player surpluses; here filler pads).
	if (bPadWithFiller)
	{
		TArray<int32> LocCount, ItemCount;
		LocCount.Init(0, NP);
		ItemCount.Init(0, NP);
		for (int32 L : FillLocations) { ++LocCount[Model.Locations[L].Player]; }
		for (int32 I : ItemPool) { ++ItemCount[Model.Instances[I].Player]; }
		int32 Total = ItemPool.Num();
		for (int32 P = 0; P < NP; ++P)
		{
			const int32 Deficit = LocCount[P] - ItemCount[P];
			for (int32 K = 0; K < Deficit && Total < FillLocations.Num(); ++K, ++Total)
			{
				ItemPool.Add(Model.AddInstance(P, FillerName, EUWLogicItemClass::Filler, true));
			}
		}
	}

	Shuffle(FillLocations);
	Shuffle(ItemPool);

	// More items than spots: drop filler (then traps) with a warning; never drop anything that matters.
	if (ItemPool.Num() > FillLocations.Num())
	{
		const int32 Before = ItemPool.Num();
		int32 Surplus = Before - FillLocations.Num();
		for (EUWLogicItemClass Drop : { EUWLogicItemClass::Filler, EUWLogicItemClass::Trap })
		{
			for (int32 I = ItemPool.Num() - 1; I >= 0 && Surplus > 0; --I)
			{
				if (Model.Instances[ItemPool[I]].Class == Drop)
				{
					ItemPool.RemoveAt(I);
					--Surplus;
				}
			}
		}
		const int32 Dropped = Before - ItemPool.Num();
		if (Dropped > 0)
		{
			OutWarnings.Add(FString::Printf(TEXT("more items than locations: dropped %d filler/trap item(s)"), Dropped));
		}
		if (Surplus > 0)
		{
			OutError = FString::Printf(TEXT("%d more progression/useful items than empty locations"), Surplus);
			return false;
		}
	}

	TArray<int32> ProgPool, UsefulPool, FillerPool;
	for (int32 I : ItemPool)
	{
		switch (Model.Instances[I].Class)
		{
		case EUWLogicItemClass::Progression: ProgPool.Add(I); break;
		case EUWLogicItemClass::Useful: UsefulPool.Add(I); break;
		default: FillerPool.Add(I); break;
		}
	}

	// OoTR fill_dungeons_restrictive: items with few legal spots (dungeon keys, own-world items) go first,
	// against a state that already holds every other item. Within one fill_restrictive call that is the
	// same as putting them at the end of the pool, which is popped first. Stable, so ties stay shuffled.
	{
		TMap<int32, int32> Candidates;
		for (int32 I : ProgPool)
		{
			int32 N = 0;
			for (int32 L : FillLocations)
			{
				if (Model.Locations[L].Type != EUWLogicLocationType::Excluded && Model.IsItemAllowed(L, I)) { ++N; }
			}
			Candidates.Add(I, N);
		}
		Algo::StableSortBy(ProgPool, [&Candidates](int32 I) { return -Candidates[I]; });
		for (int32 I : ProgPool)
		{
			if (Candidates[I] == 0)
			{
				OutError = FString::Printf(TEXT("no location's item predicate accepts progression item '%s' (%s)"),
					*Model.ItemName(I), *Model.Players[Model.Instances[I].Player].Name);
				return false;
			}
		}
	}

	TArray<int32> PriorityLocations, DefaultLocations, ExcludedLocations;
	for (int32 L : FillLocations)
	{
		switch (Model.Locations[L].Type)
		{
		case EUWLogicLocationType::Priority: PriorityLocations.Add(L); break;
		case EUWLogicLocationType::Excluded: ExcludedLocations.Add(L); break;
		default: DefaultLocations.Add(L); break;
		}
	}

	FUWLogicState BaseState(Model);
	BaseState.Sweep();

	if (PriorityLocations.Num() > 0 && ProgPool.Num() > 0)
	{
		// AP "priority fill": progression into priority spots where it fits, no swaps, partial allowed.
		FUWLogicFillOptions Options;
		Options.bSwap = false;
		Options.bAllowPartial = true;
		FString Ignored;
		FillRestrictive(BaseState, PriorityLocations, ProgPool, Options, Ignored);
	}
	PriorityLocations.Append(DefaultLocations);
	DefaultLocations = MoveTemp(PriorityLocations);

	if (ProgPool.Num() > 0)
	{
		FUWLogicFillOptions Options;
		if (!FillRestrictive(BaseState, DefaultLocations, ProgPool, Options, OutError))
		{
			OutError = TEXT("progression fill failed: ") + OutError;
			return false;
		}
		if (!AccessibilityCorrections(BaseState, DefaultLocations, OutError))
		{
			OutError = TEXT("accessibility corrections failed: ") + OutError;
			return false;
		}
	}

	InaccessibleLocationRules(BaseState, DefaultLocations);

	if (!RemainingFill(ExcludedLocations, FillerPool, OutError))
	{
		OutError = TEXT("excluded-location fill failed: ") + OutError;
		return false;
	}
	if (ExcludedLocations.Num() > 0)
	{
		OutError = FString::Printf(TEXT("%d excluded location(s) left but no filler item to put there"), ExcludedLocations.Num());
		return false;
	}
	if (!RemainingFill(DefaultLocations, UsefulPool, OutError))
	{
		OutError = TEXT("useful fill failed: ") + OutError;
		return false;
	}
	if (!RemainingFill(DefaultLocations, FillerPool, OutError))
	{
		OutError = TEXT("filler fill failed: ") + OutError;
		return false;
	}
	if (DefaultLocations.Num() > 0)
	{
		OutError = FString::Printf(TEXT("%d location(s) left unfilled (pool too small; enable padding)"), DefaultLocations.Num());
		return false;
	}
	const int32 LeftOver = UsefulPool.Num() + FillerPool.Num();
	if (LeftOver > 0)
	{
		OutWarnings.Add(FString::Printf(TEXT("%d useful/filler item(s) could not be placed"), LeftOver));
	}

	FString Missing;
	if (!FulfillsAccessibility(Model, Missing))
	{
		OutError = TEXT("final accessibility check failed: ") + Missing;
		return false;
	}
	return true;
}
