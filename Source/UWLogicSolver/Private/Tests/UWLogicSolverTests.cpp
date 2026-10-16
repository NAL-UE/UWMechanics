// Copyright NALWorlds Team. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "UWLogicTestHelpers.h"
#include "HAL/PlatformTime.h"
#include "UWLogicModel.h"
#include "UWLogicSolver.h"
#include "UWLogicState.h"

using namespace UWLogicTest;

namespace UWLogicSolverTestPrivate
{
	/**
	 * A small Zelda-shaped world: dungeons behind tools, three small keys that must stay in their dungeon,
	 * boss events granting medallions, a grotto opened by reaching a region elsewhere (indirect can_reach),
	 * a gift that needs a boss location reachable (can_reach_location), and Ganon behind all medallions.
	 */
	FUWLogicWorldDef MakeZeldaWorld()
	{
		FUWLogicWorldDef W;
		FUWLogicPlayerDef& P = AddPlayer(W, TEXT("Link"), TEXT("Field"), TEXT("has(Triforce)"));
		Ent(P, TEXT("Field"), TEXT("Kakariko"));
		Ent(P, TEXT("Kakariko"), TEXT("Field"));
		Ent(P, TEXT("Field"), TEXT("Lost Woods"));
		Ent(P, TEXT("Lost Woods"), TEXT("Field"));
		Ent(P, TEXT("Lost Woods"), TEXT("Forest Temple"), TEXT("has(Slingshot)"));
		Ent(P, TEXT("Kakariko"), TEXT("Death Mountain"), TEXT("has(Bombs) or has(Hookshot)"));
		Ent(P, TEXT("Death Mountain"), TEXT("Fire Temple"));
		Ent(P, TEXT("Fire Temple"), TEXT("Fire Temple Depths"), TEXT("group(FireKeys, 3)"));
		Ent(P, TEXT("Field"), TEXT("Lake"));
		Ent(P, TEXT("Lake"), TEXT("Water Temple"), TEXT("has('Iron Boots') and has(Hookshot)"));
		Ent(P, TEXT("Field"), TEXT("Grotto"), TEXT("can_reach('Death Mountain')"));
		Ent(P, TEXT("Field"), TEXT("Castle"), TEXT("has('Forest Medallion') and has('Fire Medallion') and has('Water Medallion')"));

		Loc(P, TEXT("Field Chest"), TEXT("Field"));
		Loc(P, TEXT("Field Tree"), TEXT("Field"));
		Loc(P, TEXT("Windmill"), TEXT("Kakariko"));
		Loc(P, TEXT("Graveyard"), TEXT("Kakariko"), TEXT("has(Hookshot)"));
		Loc(P, TEXT("Impa Gift"), TEXT("Kakariko"), TEXT("can_reach_location('Forest Boss')"));
		Loc(P, TEXT("Skull Kid"), TEXT("Lost Woods"));
		Loc(P, TEXT("Deku Theatre"), TEXT("Lost Woods"), TEXT("has(Slingshot)"));
		Loc(P, TEXT("Forest Chest 1"), TEXT("Forest Temple"));
		Loc(P, TEXT("Forest Chest 2"), TEXT("Forest Temple"), TEXT("has(Bow)"));
		Event(P, TEXT("Forest Boss"), TEXT("Forest Temple"), TEXT("Forest Medallion"), TEXT("has(Bow)"));
		Loc(P, TEXT("Goron City"), TEXT("Death Mountain"));
		Loc(P, TEXT("Summit"), TEXT("Death Mountain"), TEXT("has(Hammer)"));
		for (int32 I = 1; I <= 4; ++I) { Loc(P, FString::Printf(TEXT("Fire Chest %d"), I), TEXT("Fire Temple")); }
		Loc(P, TEXT("Fire Chest 5"), TEXT("Fire Temple Depths"));
		Event(P, TEXT("Fire Boss"), TEXT("Fire Temple Depths"), TEXT("Fire Medallion"), TEXT("has(Hammer)"));
		Loc(P, TEXT("Lake Shore"), TEXT("Lake"));
		Loc(P, TEXT("Lab Dive"), TEXT("Lake"), TEXT("has('Iron Boots')"));
		Loc(P, TEXT("Water Chest 1"), TEXT("Water Temple"));
		Loc(P, TEXT("Water Chest 2"), TEXT("Water Temple"));
		Event(P, TEXT("Water Boss"), TEXT("Water Temple"), TEXT("Water Medallion"), TEXT("has(Bow)"));
		Loc(P, TEXT("Grotto Chest"), TEXT("Grotto"));
		Event(P, TEXT("Ganon"), TEXT("Castle"), TEXT("Triforce"), TEXT("has('Master Sword') and has(Bow)"));

		// Keys never leave the Fire Temple (OoTR "dungeon-only" small keys).
		for (FUWLogicLocationDef& L : P.Locations)
		{
			if (!L.Region.StartsWith(TEXT("Fire Temple")) && !L.bEvent) { L.ForbiddenGroups.Add(TEXT("FireKeys")); }
		}

		for (const TCHAR* Tool : { TEXT("Slingshot"), TEXT("Bombs"), TEXT("Hookshot"), TEXT("Hammer"), TEXT("Iron Boots"), TEXT("Bow"), TEXT("Master Sword") })
		{
			Item(P, Tool, EUWLogicItemClass::Progression);
		}
		Item(P, TEXT("Fire Key"), EUWLogicItemClass::Progression, 3, { TEXT("FireKeys") });
		Item(P, TEXT("Heart Container"), EUWLogicItemClass::Useful, 3);
		Item(P, TEXT("Ice Trap"), EUWLogicItemClass::Trap, 2);
		Item(P, TEXT("Rupee"), EUWLogicItemClass::Filler, 4);
		return W;
	}

	FString PlacementsKey(const TArray<FUWLogicPlacement>& Ps)
	{
		TArray<FString> Parts;
		for (const FUWLogicPlacement& P : Ps) { Parts.Add(FString::Printf(TEXT("%s/%s=%s/%s"), *P.Player, *P.Location, *P.ItemPlayer, *P.Item)); }
		return FString::Join(Parts, TEXT("|"));
	}

	/** Unplaced (pool) instances of an item, in creation order. */
	TArray<int32> PoolInstances(const FUWLogicModel& M, int32 Player, const FString& Item)
	{
		TArray<int32> Out;
		for (int32 I = 0; I < M.Instances.Num(); ++I)
		{
			if (M.Instances[I].Player == Player && M.ItemName(I) == Item && M.Instances[I].Location == INDEX_NONE) { Out.Add(I); }
		}
		return Out;
	}
}

using namespace UWLogicSolverTestPrivate;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWLogicReachabilityTest, "UWMechanics.Logic.State.Reachability", UWLogicTest::Flags)
bool FUWLogicReachabilityTest::RunTest(const FString& Parameters)
{
	FUWLogicWorldDef W;
	FUWLogicPlayerDef& P = AddPlayer(W, TEXT("Hero"), TEXT("Start"), TEXT("has(Victory)"));
	Ent(P, TEXT("Start"), TEXT("Hall"), TEXT("count(Key, 2)"));
	Ent(P, TEXT("Start"), TEXT("Tower"), TEXT("has(Ladder)"));
	// Start->Secret is examined before Tower is reachable and never again by a naive single pass: the
	// indirect-condition case Archipelago needs register_indirect_condition for.
	Ent(P, TEXT("Start"), TEXT("Secret"), TEXT("can_reach(Tower)"));
	Ent(P, TEXT("Hall"), TEXT("Lab"), TEXT("has('Power On')"));
	Loc(P, TEXT("Generator"), TEXT("Hall"));
	Event(P, TEXT("Switch"), TEXT("Hall"), TEXT("Power On"), TEXT("can_reach_location(Generator)"));
	Event(P, TEXT("Throne"), TEXT("Lab"), TEXT("Victory"));
	Loc(P, TEXT("Secret Chest"), TEXT("Secret"));
	Loc(P, TEXT("Lookout"), TEXT("Start"), TEXT("can_reach(Secret)"));
	Item(P, TEXT("Key"), EUWLogicItemClass::Progression, 2);
	Item(P, TEXT("Ladder"), EUWLogicItemClass::Progression);
	Item(P, TEXT("Rupee"), EUWLogicItemClass::Filler, 2);

	FUWLogicModel M;
	TArray<FString> Errors, Warnings;
	if (!TestTrue(FString::Printf(TEXT("compiles: %s"), *FString::Join(Errors, TEXT("; "))), M.Compile(W, Errors, Warnings))) { return false; }

	const int32 Hall = M.FindRegion(0, TEXT("Hall"));
	const int32 Lab = M.FindRegion(0, TEXT("Lab"));
	const int32 Tower = M.FindRegion(0, TEXT("Tower"));
	const int32 Secret = M.FindRegion(0, TEXT("Secret"));
	const int32 Lookout = M.FindLocation(0, TEXT("Lookout"));
	const TArray<int32> Keys = PoolInstances(M, 0, TEXT("Key"));
	const TArray<int32> Ladders = PoolInstances(M, 0, TEXT("Ladder"));
	if (!TestEqual(TEXT("two key instances"), Keys.Num(), 2) || !TestEqual(TEXT("one ladder"), Ladders.Num(), 1)) { return false; }

	FUWLogicState S(M);
	TestTrue(TEXT("start region reachable"), S.CanReachRegion(M.FindRegion(0, TEXT("Start"))));
	TestFalse(TEXT("Hall locked with no keys"), S.CanReachRegion(Hall));
	TestFalse(TEXT("Secret locked before Tower"), S.CanReachRegion(Secret));
	TestFalse(TEXT("Lookout (location rule reading a region) locked"), S.CanReachLocation(Lookout));

	S.Collect(Keys[0]);
	TestFalse(TEXT("one key is not two"), S.CanReachRegion(Hall));
	S.Collect(Keys[1]);
	TestTrue(TEXT("two keys open the Hall"), S.CanReachRegion(Hall));
	TestFalse(TEXT("Lab needs the Power On event, not yet swept"), S.CanReachRegion(Lab));
	TestFalse(TEXT("goal not met before sweeping events"), S.HasBeaten(0));
	TestTrue(TEXT("sweep collects the event chain (Switch -> Power On -> Lab -> Victory)"), S.Sweep());
	TestTrue(TEXT("Lab open after the event"), S.CanReachRegion(Lab));
	TestFalse(TEXT("Secret still locked: Tower not reached"), S.CanReachRegion(Secret));

	S.Collect(Ladders[0]);
	TestTrue(TEXT("Ladder opens Tower"), S.CanReachRegion(Tower));
	TestTrue(TEXT("indirect: reaching Tower re-examines Start->Secret"), S.CanReachRegion(Secret));
	TestTrue(TEXT("Lookout follows Secret"), S.CanReachLocation(Lookout));

	// Uncollecting must invalidate the cache, including the indirect door.
	S.Remove(Ladders[0]);
	TestFalse(TEXT("Ladder removed: Tower closed"), S.CanReachRegion(Tower));
	TestFalse(TEXT("Ladder removed: Secret closed again"), S.CanReachRegion(Secret));
	TestFalse(TEXT("Ladder removed: Lookout closed again"), S.CanReachLocation(Lookout));
	S.Remove(Keys[1]);
	TestFalse(TEXT("one key removed: Hall closed"), S.CanReachRegion(Hall));

	// Same through counts on a fresh state, ladder first this time.
	FUWLogicState Fresh(M);
	Fresh.CollectId(0, M.Players[0].ItemIndex.FindChecked(TEXT("Ladder")), 1);
	TestTrue(TEXT("fresh state, ladder only: Secret"), Fresh.CanReachRegion(Secret));
	TestFalse(TEXT("fresh state, ladder only: no Hall"), Fresh.CanReachRegion(Hall));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWLogicZeldaSeedsTest, "UWMechanics.Logic.Fill.ZeldaAlwaysBeatable", UWLogicTest::Flags)
bool FUWLogicZeldaSeedsTest::RunTest(const FString& Parameters)
{
	const FUWLogicWorldDef W = MakeZeldaWorld();
	const FUWLogicValidationReport Before = FUWLogicSolver::Validate(W);
	TestTrue(TEXT("valid"), Before.bValid);
	TestFalse(TEXT("not beatable before items are placed"), Before.bBeatable);
	TestTrue(TEXT("but beatable with the pool"), Before.bBeatableWithPool);

	constexpr int32 Seeds = 200;
	int32 Successes = 0, OracleBeaten = 0, OracleAll = 0, KeysHome = 0;
	TSet<FString> BowSpots;
	double TotalMs = 0, WorstMs = 0;
	for (int32 Seed = 1; Seed <= Seeds; ++Seed)
	{
		const FUWLogicGenerateResult R = FUWLogicSolver::Generate(W, Seed);
		TotalMs += R.ElapsedMs;
		WorstMs = FMath::Max(WorstMs, R.ElapsedMs);
		if (!R.bSuccess)
		{
			AddError(FString::Printf(TEXT("seed %d failed: %s"), Seed, *R.Error));
			continue;
		}
		++Successes;

		FNaiveOracle Oracle(R.World.Players[0], W.Players[0]);
		Oracle.Run();
		const bool bBeaten = Oracle.EvalRule(W.Players[0].Goal);
		OracleBeaten += bBeaten ? 1 : 0;
		const bool bAll = Oracle.Checked.Num() == W.Players[0].Locations.Num();
		OracleAll += bAll ? 1 : 0;
		if (!bBeaten || !bAll)
		{
			AddError(FString::Printf(TEXT("seed %d: oracle beaten=%d all=%d (%d/%d)"), Seed, bBeaten, bAll, Oracle.Checked.Num(), W.Players[0].Locations.Num()));
		}

		bool bKeysOk = true;
		int32 NumKeys = 0;
		for (const FUWLogicPlacement& P : R.Placements)
		{
			if (P.Item == TEXT("Fire Key")) { ++NumKeys; bKeysOk &= P.Location.StartsWith(TEXT("Fire Chest")); }
			if (P.Item == TEXT("Bow")) { BowSpots.Add(P.Location); }
		}
		KeysHome += (bKeysOk && NumKeys == 3) ? 1 : 0;

		if (Seed <= 20)
		{
			const FUWLogicValidationReport After = FUWLogicSolver::Validate(R.World);
			TestTrue(FString::Printf(TEXT("seed %d validates beatable"), Seed), After.bBeatable && After.bAllLocationsReachable);
			TestTrue(FString::Printf(TEXT("seed %d: last sphere is Ganon"), Seed),
				R.Spheres.Num() > 1 && R.Spheres.Last().Entries.ContainsByPredicate([](const FUWLogicPlacement& E) { return E.Item == TEXT("Triforce"); }));
		}
	}
	AddInfo(FString::Printf(TEXT("%d seeds: %d generated, oracle beaten %d, all locations %d, keys at home %d, %d distinct Bow spots, avg %.2f ms, worst %.2f ms"),
		Seeds, Successes, OracleBeaten, OracleAll, KeysHome, BowSpots.Num(), TotalMs / Seeds, WorstMs));
	TestEqual(TEXT("every seed generated"), Successes, Seeds);
	TestEqual(TEXT("independent oracle: every seed beatable"), OracleBeaten, Seeds);
	TestEqual(TEXT("independent oracle: every location reachable (Full)"), OracleAll, Seeds);
	TestEqual(TEXT("small keys always in the Fire Temple"), KeysHome, Seeds);
	TestTrue(TEXT("the Bow moves around between seeds"), BowSpots.Num() >= 8);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWLogicPredicatesTest, "UWMechanics.Logic.Fill.Predicates", UWLogicTest::Flags)
bool FUWLogicPredicatesTest::RunTest(const FString& Parameters)
{
	FUWLogicWorldDef W;
	FUWLogicPlayerDef& P = AddPlayer(W, TEXT("Thief"), TEXT("Vault"), TEXT("group(Gem, 3) and has(Key)"));
	Ent(P, TEXT("Vault"), TEXT("Inner"), TEXT("has(Key)"));
	for (int32 I = 1; I <= 3; ++I) { Loc(P, FString::Printf(TEXT("Pedestal %d"), I), TEXT("Vault")).AllowedGroups.Add(TEXT("Gem")); }
	for (int32 I = 1; I <= 6; ++I) { Loc(P, FString::Printf(TEXT("Shelf %d"), I), TEXT("Vault")).ForbiddenGroups.Add(TEXT("Gem")); }
	Loc(P, TEXT("Crown Stand"), TEXT("Vault")).AllowedItems.Add(TEXT("Crown"));
	FUWLogicLocationDef& Bin = Loc(P, TEXT("Rubbish Bin"), TEXT("Vault"));
	Bin.Type = EUWLogicLocationType::Excluded;
	Bin.ForbiddenGroups.Add(TEXT("Gem"));
	FUWLogicLocationDef& Prio = Loc(P, TEXT("Spotlight"), TEXT("Inner"));
	Prio.Type = EUWLogicLocationType::Priority;
	Prio.ForbiddenGroups.Add(TEXT("Gem"));
	Loc(P, TEXT("Inner Shelf"), TEXT("Inner")).ForbiddenGroups.Add(TEXT("Gem"));
	Loc(P, TEXT("Display Case"), TEXT("Vault"), TEXT(""), TEXT("Map"));
	Loc(P, TEXT("Locked Drawer"), TEXT("Vault"), TEXT("has(Lockpick)")).ForbiddenGroups.Add(TEXT("Gem"));
	Item(P, TEXT("Ruby"), EUWLogicItemClass::Progression, 1, { TEXT("Gem") });
	Item(P, TEXT("Sapphire"), EUWLogicItemClass::Progression, 1, { TEXT("Gem") });
	Item(P, TEXT("Emerald"), EUWLogicItemClass::Progression, 1, { TEXT("Gem") });
	Item(P, TEXT("Key"), EUWLogicItemClass::Progression);
	Item(P, TEXT("Lockpick"), EUWLogicItemClass::Progression);
	Item(P, TEXT("Crown"), EUWLogicItemClass::Useful);
	Item(P, TEXT("Cape"), EUWLogicItemClass::Useful, 2);
	Item(P, TEXT("Coin"), EUWLogicItemClass::Filler, 5);

	int32 Ok = 0;
	constexpr int32 Seeds = 60;
	for (int32 Seed = 100; Seed < 100 + Seeds; ++Seed)
	{
		const FUWLogicGenerateResult R = FUWLogicSolver::Generate(W, Seed);
		if (!R.bSuccess) { AddError(FString::Printf(TEXT("seed %d: %s"), Seed, *R.Error)); continue; }
		bool bGood = true;
		auto Fail = [&](const FString& Why) { AddError(FString::Printf(TEXT("seed %d: %s"), Seed, *Why)); bGood = false; };
		for (const FUWLogicPlacement& Pl : R.Placements)
		{
			const bool bGem = Pl.Item == TEXT("Ruby") || Pl.Item == TEXT("Sapphire") || Pl.Item == TEXT("Emerald");
			if (Pl.Location.StartsWith(TEXT("Pedestal")) && !bGem) { Fail(Pl.Location + TEXT(" holds non-gem ") + Pl.Item); }
			if (!Pl.Location.StartsWith(TEXT("Pedestal")) && bGem) { Fail(TEXT("gem outside a pedestal at ") + Pl.Location); }
			if (Pl.Location == TEXT("Crown Stand") && Pl.Item != TEXT("Crown")) { Fail(TEXT("Crown Stand holds ") + Pl.Item); }
			if (Pl.Location == TEXT("Rubbish Bin") && (Pl.Classification == EUWLogicItemClass::Progression || Pl.Classification == EUWLogicItemClass::Useful))
			{
				Fail(TEXT("excluded location got ") + Pl.Item);
			}
			if (Pl.Location == TEXT("Spotlight") && Pl.Classification != EUWLogicItemClass::Progression) { Fail(TEXT("priority location got ") + Pl.Item); }
			if (Pl.Location == TEXT("Display Case") && Pl.Item != TEXT("Map")) { Fail(TEXT("locked item replaced by ") + Pl.Item); }
			if (Pl.Item == TEXT("Key") && Pl.Location.Contains(TEXT("Inner")) ) { Fail(TEXT("Key locked behind itself")); }
			if (Pl.Item == TEXT("Lockpick") && Pl.Location == TEXT("Locked Drawer")) { Fail(TEXT("Lockpick locked behind itself")); }
		}
		Ok += bGood ? 1 : 0;
	}
	TestEqual(TEXT("every seed honoured groups, allow-lists, excluded, priority and locked items"), Ok, Seeds);

	// Negative control: a pedestal nothing may occupy leaves three gems for two pedestals; that is a reported
	// failure, never a silent misplacement.
	FUWLogicWorldDef Bad = W;
	Bad.Players[0].Locations[0].AllowedGroups = { TEXT("Fossil") };
	const FUWLogicGenerateResult R = FUWLogicSolver::Generate(Bad, 1);
	TestFalse(TEXT("unfillable pedestal is reported"), R.bSuccess);
	TestFalse(TEXT("with a reason"), R.Error.IsEmpty());
	AddInfo(TEXT("unfillable pedestal: ") + R.Error);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWLogicMultiworldTest, "UWMechanics.Logic.Fill.Multiworld", UWLogicTest::Flags)
bool FUWLogicMultiworldTest::RunTest(const FString& Parameters)
{
	FUWLogicWorldDef W;
	FUWLogicPlayerDef& A = AddPlayer(W, TEXT("Alice"), TEXT("Home"), TEXT("has('Alice Trophy') and can_reach(Vault@Bob)"));
	Ent(A, TEXT("Home"), TEXT("Attic"), TEXT("has('Alice Key')"));
	Loc(A, TEXT("Alice Porch"), TEXT("Home")).AllowedItems.Add(TEXT("Bob Key"));
	Loc(A, TEXT("Alice Attic Chest"), TEXT("Attic"));
	Event(A, TEXT("Alice Throne"), TEXT("Attic"), TEXT("Alice Trophy"));
	Item(A, TEXT("Alice Key"), EUWLogicItemClass::Progression);
	Item(A, TEXT("Alice Gem"), EUWLogicItemClass::Useful);

	FUWLogicPlayerDef& B = AddPlayer(W, TEXT("Bob"), TEXT("Yard"), TEXT("can_reach_location('Alice Attic Chest'@Alice) and can_reach(Vault)"));
	Ent(B, TEXT("Yard"), TEXT("Vault"), TEXT("has('Bob Key')"));
	Loc(B, TEXT("Bob Porch"), TEXT("Yard")).AllowedItems.Add(TEXT("Alice Key"));
	Loc(B, TEXT("Bob Vault Chest"), TEXT("Vault"));
	Item(B, TEXT("Bob Key"), EUWLogicItemClass::Progression);
	Item(B, TEXT("Bob Coin"), EUWLogicItemClass::Filler);

	TSet<FString> ChestLayouts;
	for (int32 Seed = 1; Seed <= 20; ++Seed)
	{
		const FUWLogicGenerateResult R = FUWLogicSolver::Generate(W, Seed);
		if (!TestTrue(FString::Printf(TEXT("seed %d generated: %s"), Seed, *R.Error), R.bSuccess)) { continue; }
		const FUWLogicPlacement* AP = FindPlacement(R.Placements, TEXT("Alice"), TEXT("Alice Porch"));
		const FUWLogicPlacement* BP = FindPlacement(R.Placements, TEXT("Bob"), TEXT("Bob Porch"));
		TestTrue(TEXT("Alice's porch holds Bob's key"), AP && AP->Item == TEXT("Bob Key") && AP->ItemPlayer == TEXT("Bob"));
		TestTrue(TEXT("Bob's porch holds Alice's key"), BP && BP->Item == TEXT("Alice Key") && BP->ItemPlayer == TEXT("Alice"));
		if (const FUWLogicPlacement* AC = FindPlacement(R.Placements, TEXT("Alice"), TEXT("Alice Attic Chest")))
		{
			ChestLayouts.Add(AC->ItemPlayer + TEXT(":") + AC->Item);
		}

		// Spheres: both porches first (each unlocks the other world), then the throne event.
		if (TestEqual(TEXT("sphere count (0 + 2)"), R.Spheres.Num(), 3))
		{
			TestEqual(TEXT("sphere 1 has both porches"), R.Spheres[1].Entries.Num(), 2);
			TestTrue(TEXT("sphere 2 is Alice's throne"), R.Spheres[2].Entries.Num() == 1 && R.Spheres[2].Entries[0].Item == TEXT("Alice Trophy"));
		}
		const FUWLogicValidationReport V = FUWLogicSolver::Validate(R.World);
		TestTrue(TEXT("generated multiworld validates"), V.bBeatable && V.bAllLocationsReachable);
	}
	TestTrue(TEXT("the free items move between worlds across seeds"), ChestLayouts.Num() >= 2);

	// Negative control: forbid cross-world items and the mutual dependency becomes impossible.
	FUWLogicWorldDef Local = W;
	Local.bCrossWorldItems = false;
	const FUWLogicGenerateResult R = FUWLogicSolver::Generate(Local, 1);
	TestFalse(TEXT("cross-world items off -> no valid fill"), R.bSuccess);
	AddInfo(TEXT("local-only multiworld: ") + R.Error);

	// Cross-player rules on a fixed placement: Bob's key behind Bob's own door blocks both goals, because
	// Alice's goal reads Bob's Vault.
	FUWLogicWorldDef Fixed = W;
	Fixed.Players[0].Locations[0].Item = TEXT("Bob Coin");
	Fixed.Players[0].Locations[0].ItemPlayer = TEXT("Bob");
	Fixed.Players[0].Locations[0].AllowedItems.Reset();
	Fixed.Players[1].Locations[0].Item = TEXT("Alice Key");
	Fixed.Players[1].Locations[0].ItemPlayer = TEXT("Alice");
	Fixed.Players[1].Locations[0].AllowedItems.Reset();
	Fixed.Players[0].Locations[1].Item = TEXT("Alice Gem");
	Fixed.Players[1].Locations[1].Item = TEXT("Bob Key");
	Fixed.Players[0].Items.Reset();
	Fixed.Players[1].Items.Reset();
	const FUWLogicValidationReport V = FUWLogicSolver::Validate(Fixed);
	TestTrue(FString::Printf(TEXT("fixed multiworld valid: %s"), *FString::Join(V.Errors, TEXT("; "))), V.bValid);
	TestFalse(TEXT("Bob's key behind Bob's own door: unbeatable"), V.bBeatable);
	TestEqual(TEXT("both goals reported unmet"), V.UnmetGoals.Num(), 2);
	TestEqual(TEXT("Alice's attic is reachable via Bob's porch, so only Bob's vault chest is unreachable"), V.Unreachable.Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWLogicImpossibleTest, "UWMechanics.Logic.Analysis.ImpossibleWorld", UWLogicTest::Flags)
bool FUWLogicImpossibleTest::RunTest(const FString& Parameters)
{
	FUWLogicWorldDef W;
	FUWLogicPlayerDef& P = AddPlayer(W, TEXT("Hero"), TEXT("Start"), TEXT("has(Sword)"));
	Ent(P, TEXT("Start"), TEXT("Castle"), TEXT("has(Sword)"));
	Loc(P, TEXT("Castle Chest"), TEXT("Castle"));
	Loc(P, TEXT("Start Chest"), TEXT("Start"), TEXT("has(Shovel)"));
	Item(P, TEXT("Sword"), EUWLogicItemClass::Progression);
	Item(P, TEXT("Rupee"), EUWLogicItemClass::Filler);

	const FUWLogicValidationReport Pool = FUWLogicSolver::Validate(W);
	TestTrue(TEXT("structurally valid"), Pool.bValid);
	// The pool check is the optimistic one (every pool item owned, AP's maximum state); only the fill can tell
	// that the single Sword has nowhere to go but behind its own door.
	TestTrue(TEXT("optimistic pool check passes"), Pool.bBeatableWithPool);
	TestTrue(TEXT("Shovel flagged as required but nonexistent"), Pool.Warnings.ContainsByPredicate([](const FString& S) { return S.Contains(TEXT("Shovel")); }));
	const FUWLogicGenerateResult G = FUWLogicSolver::Generate(W, 3);
	TestFalse(TEXT("generation refuses the impossible world"), G.bSuccess);
	TestFalse(TEXT("failure explains itself"), G.Error.IsEmpty());
	AddInfo(TEXT("impossible world: ") + G.Error);

	// Without any Sword at all even the optimistic check fails, and says so.
	FUWLogicWorldDef NoSword = W;
	NoSword.Players[0].Items.RemoveAt(0);
	const FUWLogicValidationReport None = FUWLogicSolver::Validate(NoSword);
	TestFalse(TEXT("no Sword anywhere: not beatable even with the pool"), None.bBeatableWithPool);
	TestTrue(TEXT("Sword flagged as required but nonexistent"), None.Warnings.ContainsByPredicate([](const FString& S) { return S.Contains(TEXT("Sword")); }));
	TestFalse(TEXT("no Sword anywhere: generation fails"), FUWLogicSolver::Generate(NoSword, 3).bSuccess);

	// Fixed placement: the sword is behind its own door; the report must say what is missing and where it is.
	FUWLogicWorldDef Fixed = W;
	Fixed.Players[0].Locations[0].Item = TEXT("Sword");
	Fixed.Players[0].Locations[1].Item = TEXT("Rupee");
	Fixed.Players[0].Items.Reset();
	const FUWLogicValidationReport V = FUWLogicSolver::Validate(Fixed);
	TestFalse(TEXT("not beatable"), V.bBeatable);
	TestEqual(TEXT("both locations unreachable"), V.Unreachable.Num(), 2);
	const FUWLogicUnreachable* Castle = V.Unreachable.FindByPredicate([](const FUWLogicUnreachable& U) { return U.Location == TEXT("Castle Chest"); });
	if (TestNotNull(TEXT("Castle Chest listed"), Castle))
	{
		TestFalse(TEXT("its region is unreachable"), Castle->bRegionReachable);
		TestTrue(FString::Printf(TEXT("reason names the gate: %s"), *Castle->Reason), Castle->Reason.Contains(TEXT("Sword")));
		const FString Missing = FString::Join(Castle->MissingItems, TEXT(" | "));
		AddInfo(TEXT("Castle Chest: ") + Castle->Reason + TEXT(" -- ") + Missing);
		TestTrue(FString::Printf(TEXT("missing item says where the Sword is: %s"), *Missing),
			Missing.Contains(TEXT("Sword")) && Missing.Contains(TEXT("Castle Chest")) && Missing.Contains(TEXT("unreachable")));
	}
	const FUWLogicUnreachable* Start = V.Unreachable.FindByPredicate([](const FUWLogicUnreachable& U) { return U.Location == TEXT("Start Chest"); });
	if (TestNotNull(TEXT("Start Chest listed"), Start))
	{
		TestTrue(TEXT("its region is reachable"), Start->bRegionReachable);
		const FString Missing = FString::Join(Start->MissingItems, TEXT(" | "));
		AddInfo(TEXT("Start Chest: ") + Start->Reason + TEXT(" -- ") + Missing);
		TestTrue(FString::Printf(TEXT("Shovel exists nowhere: %s"), *Missing), Missing.Contains(TEXT("Shovel")) && Missing.Contains(TEXT("nowhere")));
	}
	TestEqual(TEXT("goal unmet"), V.UnmetGoals.Num(), 1);
	TestTrue(TEXT("Castle listed as an unreachable region"), V.UnreachableRegions.ContainsByPredicate([](const FString& S) { return S.Contains(TEXT("Castle")); }));

	// Positive control: the same world with the sword outside is fine.
	Fixed.Players[0].Locations[0].Item = TEXT("Rupee");
	Fixed.Players[0].Locations[1].Item = TEXT("Sword");
	Fixed.Players[0].Locations[1].Rule.Empty();
	const FUWLogicValidationReport Good = FUWLogicSolver::Validate(Fixed);
	TestTrue(TEXT("sword outside: beatable, everything reachable"), Good.bBeatable && Good.bAllLocationsReachable && Good.Unreachable.Num() == 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWLogicDeterminismTest, "UWMechanics.Logic.Fill.Determinism", UWLogicTest::Flags)
bool FUWLogicDeterminismTest::RunTest(const FString& Parameters)
{
	const FUWLogicWorldDef W = MakeZeldaWorld();
	FUWLogicGenerateResult A = FUWLogicSolver::Generate(W, 1234);
	FUWLogicGenerateResult B = FUWLogicSolver::Generate(W, 1234);
	TestTrue(TEXT("both succeed"), A.bSuccess && B.bSuccess);
	TestEqual(TEXT("same seed -> identical placements"), PlacementsKey(A.Placements), PlacementsKey(B.Placements));
	A.ElapsedMs = B.ElapsedMs = 0;
	TestEqual(TEXT("same seed -> identical result JSON (spheres, filled world)"), FUWLogicSolver::GenerateResultToJson(A), FUWLogicSolver::GenerateResultToJson(B));

	int32 Different = 0;
	for (int32 Seed = 1; Seed <= 10; ++Seed)
	{
		const FUWLogicGenerateResult C = FUWLogicSolver::Generate(W, 1234 + Seed);
		Different += PlacementsKey(C.Placements) != PlacementsKey(A.Placements) ? 1 : 0;
	}
	TestEqual(TEXT("10 other seeds -> 10 different placements"), Different, 10);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWLogicSpheresTest, "UWMechanics.Logic.Analysis.Spheres", UWLogicTest::Flags)
bool FUWLogicSpheresTest::RunTest(const FString& Parameters)
{
	FUWLogicWorldDef W;
	FUWLogicPlayerDef& P = AddPlayer(W, TEXT("Hero"), TEXT("Start"), TEXT("has(Victory)"));
	Ent(P, TEXT("Start"), TEXT("Cave"), TEXT("has(Lamp) and has(Boots)"));
	Ent(P, TEXT("Cave"), TEXT("Lair"), TEXT("has(Sword)"));
	Loc(P, TEXT("A Lamp Chest"), TEXT("Start"), TEXT(""), TEXT("Lamp"));
	Loc(P, TEXT("B Sword Chest"), TEXT("Cave"), TEXT(""), TEXT("Sword"));
	Event(P, TEXT("C Boss"), TEXT("Lair"), TEXT("Victory"));
	Loc(P, TEXT("D Junk"), TEXT("Start"), TEXT(""), TEXT("Rupee"));
	Loc(P, TEXT("E Ledge"), TEXT("Start"), TEXT("has(Feather)"), TEXT("Hookshot"));
	Loc(P, TEXT("F Pillar"), TEXT("Cave"), TEXT("has(Hookshot)"), TEXT("Rupee"));
	// A second, redundant Lamp: the playthrough keeps exactly one of the two.
	Loc(P, TEXT("G Spare Lamp"), TEXT("Start"), TEXT(""), TEXT("Lamp"));
	P.StartInventory.AddDefaulted_GetRef().Name = TEXT("Boots");
	P.StartInventory.AddDefaulted_GetRef().Name = TEXT("Feather");

	TArray<FUWLogicSphere> Spheres;
	FString Error;
	if (!TestTrue(FString::Printf(TEXT("playthrough: %s"), *Error), FUWLogicSolver::Playthrough(W, Spheres, Error))) { return false; }
	TArray<FString> Lines;
	for (const FUWLogicSphere& S : Spheres)
	{
		TArray<FString> Es;
		for (const FUWLogicPlacement& E : S.Entries) { Es.Add(E.Location.IsEmpty() ? TEXT("start:") + E.Item : E.Location + TEXT(":") + E.Item); }
		Lines.Add(FString::Printf(TEXT("%d[%s]"), S.Index, *FString::Join(Es, TEXT(","))));
	}
	const FString Got = FString::Join(Lines, TEXT(" "));
	AddInfo(Got);
	if (TestEqual(TEXT("4 spheres (start + 3)"), Spheres.Num(), 4))
	{
		TestEqual(TEXT("sphere 0: only the needed start item"), Lines[0], FString(TEXT("0[start:Boots]")));
		TestTrue(TEXT("sphere 1: one Lamp"), Lines[1] == TEXT("1[A Lamp Chest:Lamp]") || Lines[1] == TEXT("1[G Spare Lamp:Lamp]"));
		TestEqual(TEXT("sphere 2: Sword"), Lines[2], FString(TEXT("2[B Sword Chest:Sword]")));
		TestEqual(TEXT("sphere 3: boss event"), Lines[3], FString(TEXT("3[C Boss:Victory]")));
	}
	TestFalse(TEXT("unneeded Hookshot culled"), Got.Contains(TEXT("Hookshot")));
	TestFalse(TEXT("unneeded start Feather culled"), Got.Contains(TEXT("Feather")));
	TestFalse(TEXT("filler never appears"), Got.Contains(TEXT("Rupee")));

	// Negative control: without the Boots the playthrough must fail.
	W.Players[0].StartInventory.RemoveAt(0);
	TestFalse(TEXT("unbeatable world has no playthrough"), FUWLogicSolver::Playthrough(W, Spheres, Error));
	TestTrue(FString::Printf(TEXT("error explains it: %s"), *Error), Error.Contains(TEXT("not beatable")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWLogicJsonTest, "UWMechanics.Logic.Json.RoundTrip", UWLogicTest::Flags)
bool FUWLogicJsonTest::RunTest(const FString& Parameters)
{
	FUWLogicWorldDef W = MakeZeldaWorld();
	W.Players[0].Accessibility = EUWLogicAccessibility::Minimal;
	W.Players[0].Locations[0].Type = EUWLogicLocationType::Priority;
	W.Players[0].Locations[1].AllowedItems = { TEXT("Bow"), TEXT("Rupee") };
	W.Players[0].Locations[1].bOwnItemsOnly = true;
	FUWLogicItemDef& Start = W.Players[0].StartInventory.AddDefaulted_GetRef();
	Start.Name = TEXT("Rupee");
	Start.Count = 5;
	W.bShuffleEntrances = true;
	W.Players[0].Entrances[0].Reverse = TEXT("Kakariko -> Field");
	W.Players[0].Entrances[0].ShuffleGroup = TEXT("overworld");
	W.MaxAttempts = 3;

	const FString Json = FUWLogicSolver::WorldToJson(W);
	FUWLogicWorldDef Back;
	FString Error;
	if (!TestTrue(FString::Printf(TEXT("parses back: %s"), *Error), FUWLogicSolver::WorldFromJson(Json, Back, Error))) { return false; }
	TestEqual(TEXT("second serialisation identical"), FUWLogicSolver::WorldToJson(Back), Json);
	TestEqual(TEXT("locations preserved"), Back.Players[0].Locations.Num(), W.Players[0].Locations.Num());
	TestEqual(TEXT("entrances preserved"), Back.Players[0].Entrances.Num(), W.Players[0].Entrances.Num());
	TestTrue(TEXT("priority preserved"), Back.Players[0].Locations[0].Type == EUWLogicLocationType::Priority);
	TestTrue(TEXT("event preserved"), Back.Players[0].Locations.ContainsByPredicate([](const FUWLogicLocationDef& L) { return L.bEvent && L.Item == TEXT("Triforce"); }));
	TestTrue(TEXT("forbidden groups preserved"), Back.Players[0].Locations[2].ForbiddenGroups.Num() == 1);
	TestTrue(TEXT("allow-list + own-only preserved"), Back.Players[0].Locations[1].AllowedItems.Num() == 2 && Back.Players[0].Locations[1].bOwnItemsOnly);
	TestTrue(TEXT("item group/count/class preserved"), Back.Players[0].Items.ContainsByPredicate([](const FUWLogicItemDef& I)
	{
		return I.Name == TEXT("Fire Key") && I.Count == 3 && I.Groups.Num() == 1 && I.Classification == EUWLogicItemClass::Progression;
	}));
	TestTrue(TEXT("trap class preserved"), Back.Players[0].Items.ContainsByPredicate([](const FUWLogicItemDef& I) { return I.Classification == EUWLogicItemClass::Trap && I.Count == 2; }));
	TestTrue(TEXT("start inventory preserved"), Back.Players[0].StartInventory.Num() == 1 && Back.Players[0].StartInventory[0].Count == 5);
	TestTrue(TEXT("accessibility + flags preserved"), Back.Players[0].Accessibility == EUWLogicAccessibility::Minimal && Back.bShuffleEntrances && Back.MaxAttempts == 3);
	TestEqual(TEXT("shuffle group preserved"), Back.Players[0].Entrances[0].ShuffleGroup, FString(TEXT("overworld")));
	TestEqual(TEXT("rule text preserved"), Back.Players[0].Entrances[9].Rule, W.Players[0].Entrances[9].Rule);

	// Hand-written input: strings for items, events, defaults left out.
	const FString Hand = TEXT("{\"players\":[{\"name\":\"Hero\",\"startRegion\":\"Village\",\"goal\":\"has(Victory)\",")
		TEXT("\"entrances\":[{\"from\":\"Village\",\"to\":\"Cave\",\"rule\":\"has(Lamp)\"}],")
		TEXT("\"locations\":[{\"name\":\"Chest\",\"region\":\"Village\"},{\"name\":\"Boss\",\"region\":\"Cave\",\"item\":\"Victory\",\"event\":true}],")
		TEXT("\"items\":[\"Lamp\"]}]}");
	FString Out;
	TestTrue(TEXT("generate from hand-written JSON"), FUWLogicSolver::GenerateJson(Hand, 9, Out));
	TestTrue(FString::Printf(TEXT("result names the placement: %s"), *Out.Left(300)), Out.Contains(TEXT("\"location\":\"Chest\"")) && Out.Contains(TEXT("\"item\":\"Lamp\"")));
	FString Spheres;
	TestTrue(TEXT("playthrough accepts a generate result"), FUWLogicSolver::PlaythroughJson(Out, Spheres));
	TestTrue(FString::Printf(TEXT("spheres JSON has the boss: %s"), *Spheres), Spheres.Contains(TEXT("Victory")) && Spheres.Contains(TEXT("Lamp")));
	FString Report;
	TestTrue(TEXT("validate hand-written JSON"), FUWLogicSolver::ValidateJson(Hand, Report));
	TestTrue(FString::Printf(TEXT("report explains the Lamp: %s"), *Report.Left(600)), Report.Contains(TEXT("\"beatable\":false")) && Report.Contains(TEXT("Lamp")));

	// Negative controls: malformed JSON and wrong types name their path.
	TestFalse(TEXT("broken JSON refused"), FUWLogicSolver::ValidateJson(TEXT("{\"players\":["), Out));
	TestTrue(FString::Printf(TEXT("broken JSON message: %s"), *Out), Out.StartsWith(TEXT("invalid JSON")));
	TestFalse(TEXT("wrong type refused"), FUWLogicSolver::WorldFromJson(TEXT("{\"players\":[{\"name\":\"A\",\"locations\":[{\"name\":\"X\",\"event\":\"yes\"}]}]}"), Back, Error));
	TestEqual(TEXT("error path"), Error, FString(TEXT("players[0].locations[0].event: expected true or false")));
	TestFalse(TEXT("bad enum refused"), FUWLogicSolver::WorldFromJson(TEXT("{\"players\":[{\"items\":[{\"name\":\"I\",\"classification\":\"epic\"}]}]}"), Back, Error));
	TestTrue(FString::Printf(TEXT("enum error lists choices: %s"), *Error), Error.Contains(TEXT("players[0].items[0].classification")) && Error.Contains(TEXT("progression")));
	TestFalse(TEXT("missing players refused"), FUWLogicSolver::WorldFromJson(TEXT("{}"), Back, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWLogicEntranceShuffleTest, "UWMechanics.Logic.EntranceShuffle", UWLogicTest::Flags)
bool FUWLogicEntranceShuffleTest::RunTest(const FString& Parameters)
{
	FUWLogicWorldDef W;
	W.bShuffleEntrances = true;
	FUWLogicPlayerDef& P = AddPlayer(W, TEXT("Hero"), TEXT("Hub"), TEXT("can_reach(Secret)"));
	TwoWay(P, TEXT("D1"), TEXT("Hub"), TEXT("R1"), TEXT("doors"));
	TwoWay(P, TEXT("D2"), TEXT("Hub"), TEXT("R2"), TEXT("doors"));
	TwoWay(P, TEXT("D3"), TEXT("R1"), TEXT("R3"), TEXT("doors"));
	TwoWay(P, TEXT("D4"), TEXT("R2"), TEXT("R4"), TEXT("doors"), TEXT("has(Key)"));
	TwoWay(P, TEXT("D5"), TEXT("R3"), TEXT("R5"), TEXT("doors"));
	Ent(P, TEXT("R5"), TEXT("Secret"), TEXT("has(Key)"));
	for (int32 I = 1; I <= 5; ++I) { Loc(P, FString::Printf(TEXT("R%d Chest"), I), FString::Printf(TEXT("R%d"), I)); }
	Loc(P, TEXT("Hub Chest"), TEXT("Hub"));
	Loc(P, TEXT("Secret Chest"), TEXT("Secret"));
	Item(P, TEXT("Key"), EUWLogicItemClass::Progression);
	Item(P, TEXT("Gold"), EUWLogicItemClass::Filler, 6);

	TSet<FString> Layouts;
	constexpr int32 Seeds = 40;
	int32 Valid = 0;
	for (int32 Seed = 1; Seed <= Seeds; ++Seed)
	{
		const FUWLogicGenerateResult R = FUWLogicSolver::Generate(W, Seed);
		if (!R.bSuccess) { AddError(FString::Printf(TEXT("seed %d: %s"), Seed, *R.Error)); continue; }
		bool bOk = R.Entrances.Num() == 10;
		const TArray<FUWLogicEntranceDef>& Es = R.World.Players[0].Entrances;
		TSet<FString> Targets;
		FString Layout;
		for (const FUWLogicEntranceDef& E : Es)
		{
			if (E.ShuffleGroup.IsEmpty() || E.Name.EndsWith(TEXT(" Back"))) { continue; }
			Targets.Add(E.To);
			Layout += E.Name + TEXT(">") + E.To + TEXT(" ");
			// Two-way invariant: some way back leaves this door's new destination and returns to where the door is.
			bOk &= Es.ContainsByPredicate([&](const FUWLogicEntranceDef& X)
			{
				return X.Name.EndsWith(TEXT(" Back")) && X.From == E.To && X.To == E.From;
			});
		}
		bOk &= Targets.Num() == 5;
		FNaiveOracle Oracle(R.World.Players[0], W.Players[0]);
		Oracle.Run();
		bOk &= Oracle.Checked.Num() == 7 && Oracle.Regions.Contains(TEXT("Secret"));
		if (!bOk) { AddError(FString::Printf(TEXT("seed %d: invalid layout %s (oracle reached %d/7)"), Seed, *Layout, Oracle.Checked.Num())); }
		Valid += bOk ? 1 : 0;
		Layouts.Add(Layout);
	}
	AddInfo(FString::Printf(TEXT("%d seeds, %d valid, %d distinct layouts"), Seeds, Valid, Layouts.Num()));
	TestEqual(TEXT("every shuffled layout is two-way consistent and fully reachable"), Valid, Seeds);
	TestTrue(TEXT("layouts vary"), Layouts.Num() >= 5);

	// Negative control: a shuffled door without its way back is refused up front.
	FUWLogicWorldDef Bad = W;
	Bad.Players[0].Entrances[0].Reverse = TEXT("Nope");
	const FUWLogicGenerateResult R = FUWLogicSolver::Generate(Bad, 1);
	TestFalse(TEXT("missing reverse refused"), R.bSuccess);
	TestTrue(FString::Printf(TEXT("message names the problem: %s"), *R.Error), R.Error.Contains(TEXT("reverse")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWLogicPerformanceTest, "UWMechanics.Logic.Performance", UWLogicTest::Flags)
bool FUWLogicPerformanceTest::RunTest(const FString& Parameters)
{
	// Two players x 50 regions in a key chain x 20 locations = 2000 locations, with coin counts, look-ahead
	// location rules, a cross-player gate and cross-world items.
	FUWLogicWorldDef W;
	constexpr int32 Regions = 50, PerRegion = 20;
	for (int32 Pi = 0; Pi < 2; ++Pi)
	{
		FUWLogicPlayerDef& P = AddPlayer(W, Pi == 0 ? TEXT("P1") : TEXT("P2"), TEXT("R0"), TEXT("can_reach(R49) and count(Coin, 10)"));
		for (int32 R = 0; R + 1 < Regions; ++R)
		{
			FString Rule = FString::Printf(TEXT("has(Key%d) and count(Coin, %d)"), R + 1, (R + 1) / 6);
			if (Pi == 1 && R == 24) { Rule += TEXT(" and can_reach(R20@P1)"); }
			Ent(P, FString::Printf(TEXT("R%d"), R), FString::Printf(TEXT("R%d"), R + 1), Rule);
		}
		for (int32 R = 0; R < Regions; ++R)
		{
			for (int32 L = 0; L < PerRegion; ++L)
			{
				Loc(P, FString::Printf(TEXT("R%d L%d"), R, L), FString::Printf(TEXT("R%d"), R),
					L == PerRegion - 1 ? FString::Printf(TEXT("has(Key%d)"), FMath::Min(R + 2, Regions - 1)) : FString());
			}
		}
		for (int32 K = 1; K < Regions; ++K) { Item(P, FString::Printf(TEXT("Key%d"), K), EUWLogicItemClass::Progression); }
		Item(P, TEXT("Coin"), EUWLogicItemClass::Progression, 10);
		Item(P, TEXT("Potion"), EUWLogicItemClass::Useful, 200);
		Item(P, TEXT("Bee Trap"), EUWLogicItemClass::Trap, 100);
		Item(P, TEXT("Rupee"), EUWLogicItemClass::Filler, 1000 - 49 - 10 - 200 - 100);
	}

	double Best = TNumericLimits<double>::Max();
	for (int32 Seed = 1; Seed <= 3; ++Seed)
	{
		const double T0 = FPlatformTime::Seconds();
		const FUWLogicGenerateResult R = FUWLogicSolver::Generate(W, Seed);
		const double Ms = (FPlatformTime::Seconds() - T0) * 1000.0;
		if (!TestTrue(FString::Printf(TEXT("seed %d generated: %s"), Seed, *R.Error), R.bSuccess)) { return false; }
		TestEqual(TEXT("2000 placements"), R.Placements.Num(), 2000);
		int32 Cross = 0;
		for (const FUWLogicPlacement& Pl : R.Placements) { Cross += Pl.Player != Pl.ItemPlayer ? 1 : 0; }
		AddInfo(FString::Printf(TEXT("seed %d: generate %.1f ms (%d attempt(s), %d spheres, %d cross-world items)"), Seed, Ms, R.Attempts, R.Spheres.Num(), Cross));
		Best = FMath::Min(Best, Ms);

		const double V0 = FPlatformTime::Seconds();
		const FUWLogicValidationReport V = FUWLogicSolver::Validate(R.World);
		const double VMs = (FPlatformTime::Seconds() - V0) * 1000.0;
		AddInfo(FString::Printf(TEXT("seed %d: validate (incl. playthrough) %.1f ms"), Seed, VMs));
		TestTrue(TEXT("validates beatable with all 2000 reachable"), V.bBeatable && V.NumReachable == 2000);
		TestTrue(TEXT("validate well under a second"), VMs < 1000.0);
	}
	TestTrue(FString::Printf(TEXT("generate 2x1000 locations under 1 s (best %.1f ms)"), Best), Best < 1000.0);
	return true;
}

#endif
