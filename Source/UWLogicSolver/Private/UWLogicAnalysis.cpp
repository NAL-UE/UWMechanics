// Copyright NALWorlds Team. All Rights Reserved.
// Adapted from Archipelago BaseClasses.py Spoiler.create_playthrough (MIT, LLCoolDave /
// Berserker66 / CaitSith2) — see ThirdPartyLicenses/Archipelago-MIT.txt

#include "UWLogicAnalysis.h"
#include "UWLogicModel.h"
#include "UWLogicState.h"

namespace UWLogicAnalysisPrivate
{
	static void SortByPlayerAndName(const FUWLogicModel& Model, TArray<int32>& Locations)
	{
		Locations.Sort([&Model](int32 A, int32 B)
		{
			const FUWLogicLocation& LA = Model.Locations[A];
			const FUWLogicLocation& LB = Model.Locations[B];
			if (LA.Player != LB.Player) { return LA.Player < LB.Player; }
			return LA.Name < LB.Name;
		});
	}

	struct FStartItem
	{
		int32 Player;
		int32 Id;
	};

	static FUWLogicState MakeStateWith(const FUWLogicModel& Model, const TArray<FStartItem>& Items, const TArray<bool>& Kept)
	{
		FUWLogicState S(Model, false);
		for (int32 I = 0; I < Items.Num(); ++I)
		{
			if (Kept[I]) { S.CollectId(Items[I].Player, Items[I].Id, 1); }
		}
		return S;
	}
}

FUWLogicPlacement FUWLogicAnalysis::MakePlacement(const FUWLogicModel& Model, int32 Location)
{
	FUWLogicPlacement P;
	const FUWLogicLocation& L = Model.Locations[Location];
	P.Player = Model.Players[L.Player].Name;
	P.Location = L.Name;
	if (L.Item != INDEX_NONE)
	{
		const FUWLogicItemInstance& I = Model.Instances[L.Item];
		P.ItemPlayer = Model.Players[I.Player].Name;
		P.Item = Model.Players[I.Player].Items[I.Id].Name;
		P.Classification = I.Class;
	}
	return P;
}

bool FUWLogicAnalysis::CreatePlaythrough(const FUWLogicModel& Model, TArray<FUWLogicSphere>& OutSpheres, FString& OutError)
{
	using namespace UWLogicAnalysisPrivate;
	OutSpheres.Reset();

	TArray<int32> Candidates;
	for (int32 L = 0; L < Model.Locations.Num(); ++L)
	{
		if (Model.IsAdvancement(Model.Locations[L].Item)) { Candidates.Add(L); }
	}

	// Phase 1: raw spheres. Each holds what is reachable with the items of the spheres below it; the state
	// before each sphere is cached so phase 2 can restart from it.
	FUWLogicState State(Model);
	TArray<FUWLogicState> StateCache;
	StateCache.Add(State);
	TArray<TArray<int32>> Spheres;
	while (Candidates.Num() > 0)
	{
		TArray<int32> Sphere;
		for (int32 L : Candidates)
		{
			if (State.CanReachLocation(L)) { Sphere.Add(L); }
		}
		for (int32 L : Sphere)
		{
			State.Collect(Model.Locations[L].Item, L);
			Candidates.RemoveSingle(L);
		}
		if (Sphere.Num() == 0)
		{
			break;
		}
		Spheres.Add(MoveTemp(Sphere));
		StateCache.Add(State);
	}
	if (!State.HasBeaten())
	{
		TArray<FString> Names;
		for (int32 L : Candidates) { if (Names.Num() < 10) { Names.Add(Model.LocationLabel(L)); } }
		OutError = FString::Printf(TEXT("the game is not beatable with this placement; unreachable progression at: %s"),
			Names.Num() ? *FString::Join(Names, TEXT(", ")) : TEXT("(none — the goal asks for something no location holds)"));
		return false;
	}

	// Phase 2: cull, from the last sphere down, every location the goal can do without.
	TSet<int32> Required;
	for (const TArray<int32>& S : Spheres) { Required.Append(S); }
	for (int32 Num = Spheres.Num() - 1; Num >= 0; --Num)
	{
		TArray<int32> Kept;
		for (int32 L : Spheres[Num])
		{
			Required.Remove(L);
			const TArray<int32> RequiredArray = Required.Array();
			FUWLogicState Trial = StateCache[Num];
			if (!Trial.Sweep(&RequiredArray, true))
			{
				Required.Add(L);
				Kept.Add(L);
			}
		}
		Spheres[Num] = MoveTemp(Kept);
	}

	// Sphere 0: start-inventory progression the goal actually needs.
	TArray<FStartItem> StartItems;
	for (int32 P = 0; P < Model.Players.Num(); ++P)
	{
		for (const TPair<int32, int32>& Grant : Model.Players[P].StartInventory)
		{
			if (Model.Players[P].Items[Grant.Key].Class != EUWLogicItemClass::Progression) { continue; }
			for (int32 C = 0; C < Grant.Value; ++C) { StartItems.Add({ P, Grant.Key }); }
		}
	}
	TArray<bool> KeptStart;
	KeptStart.Init(true, StartItems.Num());
	const TArray<int32> RequiredArray = Required.Array();
	for (int32 I = 0; I < StartItems.Num(); ++I)
	{
		KeptStart[I] = false;
		FUWLogicState Trial = MakeStateWith(Model, StartItems, KeptStart);
		if (!Trial.Sweep(&RequiredArray, true))
		{
			KeptStart[I] = true;
		}
	}

	// Phase 3: culling can make an item depend on another from the same or a later sphere, so re-sphere.
	FUWLogicState Final = MakeStateWith(Model, StartItems, KeptStart);
	TArray<int32> Remaining = RequiredArray;
	TArray<TArray<int32>> FinalSpheres;
	while (Remaining.Num() > 0)
	{
		TArray<int32> Sphere;
		for (int32 L : Remaining)
		{
			if (Final.CanReachLocation(L)) { Sphere.Add(L); }
		}
		if (Sphere.Num() == 0)
		{
			OutError = TEXT("internal: required locations became unreachable while re-sphering");
			return false;
		}
		for (int32 L : Sphere)
		{
			Final.Collect(Model.Locations[L].Item, L);
			Remaining.RemoveSingle(L);
		}
		FinalSpheres.Add(MoveTemp(Sphere));
	}

	FUWLogicSphere Zero;
	Zero.Index = 0;
	for (int32 I = 0; I < StartItems.Num(); ++I)
	{
		if (!KeptStart[I]) { continue; }
		FUWLogicPlacement P;
		P.Player = Model.Players[StartItems[I].Player].Name;
		P.ItemPlayer = P.Player;
		P.Item = Model.Players[StartItems[I].Player].Items[StartItems[I].Id].Name;
		P.Classification = EUWLogicItemClass::Progression;
		Zero.Entries.Add(P);
	}
	OutSpheres.Add(MoveTemp(Zero));
	for (int32 S = 0; S < FinalSpheres.Num(); ++S)
	{
		SortByPlayerAndName(Model, FinalSpheres[S]);
		FUWLogicSphere Out;
		Out.Index = S + 1;
		for (int32 L : FinalSpheres[S]) { Out.Entries.Add(MakePlacement(Model, L)); }
		OutSpheres.Add(MoveTemp(Out));
	}
	return true;
}

FString FUWLogicAnalysis::ExplainRule(const FUWLogicModel& Model, FUWLogicState& State, int32 Node, int32 ViewPlayer,
                                      TArray<FUWLogicMissingItem>& OutMissing)
{
	if (State.Eval(Node))
	{
		return FString();
	}
	const FUWLogicNode& N = Model.Nodes[Node];
	auto Suffix = [&](int32 P) { return P != ViewPlayer ? FString::Printf(TEXT("@%s"), *Model.Players[P].Name) : FString(); };
	switch (N.Op)
	{
	case EUWLogicOp::False:
		return TEXT("false (can never be met)");
	case EUWLogicOp::Has:
	{
		OutMissing.Add({ N.Player, N.Index, N.Count });
		const FString Name = Model.Players[N.Player].Items[N.Index].Name + Suffix(N.Player);
		return N.Count == 1 ? Name : FString::Printf(TEXT("count(%s, %d) (have %d)"), *Name, N.Count, State.Count(N.Player, N.Index));
	}
	case EUWLogicOp::Group:
	{
		int32 Have = 0;
		for (int32 Id : Model.Players[N.Player].GroupItems[N.Index])
		{
			Have += State.Count(N.Player, Id);
			OutMissing.Add({ N.Player, Id, 1 });
		}
		return FString::Printf(TEXT("group(%s%s, %d) (have %d)"), *Model.Players[N.Player].GroupNames[N.Index], *Suffix(N.Player), N.Count, Have);
	}
	case EUWLogicOp::Region:
		return FString::Printf(TEXT("can_reach(%s%s) (that region is unreachable)"), *Model.Regions[N.Index].Name, *Suffix(N.Player));
	case EUWLogicOp::Location:
		return FString::Printf(TEXT("can_reach_location(%s%s) (that location is unreachable)"), *Model.Locations[N.Index].Name, *Suffix(N.Player));
	case EUWLogicOp::Not:
		return FString::Printf(TEXT("not %s (but it holds)"), *Model.NodeToString(Model.Children[N.FirstChild], ViewPlayer));
	case EUWLogicOp::And:
	{
		TArray<FString> Parts;
		for (int32 K = 0; K < N.NumChildren; ++K)
		{
			const FString Part = ExplainRule(Model, State, Model.Children[N.FirstChild + K], ViewPlayer, OutMissing);
			if (!Part.IsEmpty()) { Parts.Add(Part); }
		}
		return Parts.Num() == 1 ? Parts[0] : FString::Printf(TEXT("(%s)"), *FString::Join(Parts, TEXT(" and ")));
	}
	case EUWLogicOp::Or:
	{
		TArray<FString> Parts;
		for (int32 K = 0; K < N.NumChildren; ++K)
		{
			Parts.Add(ExplainRule(Model, State, Model.Children[N.FirstChild + K], ViewPlayer, OutMissing));
		}
		return FString::Printf(TEXT("(%s)"), *FString::Join(Parts, TEXT(" or ")));
	}
	default:
		return FString();
	}
}

FString FUWLogicAnalysis::DescribeItemWhereabouts(const FUWLogicModel& Model, FUWLogicState& State, int32 Player, int32 ItemId,
                                                  int32 Needed, int32 ViewPlayer)
{
	const FUWLogicItemInfo& Info = Model.Players[Player].Items[ItemId];
	FString Out = Info.Name;
	if (Player != ViewPlayer)
	{
		Out += TEXT("@") + Model.Players[Player].Name;
	}
	Out += FString::Printf(TEXT(": have %d/%d"), State.Count(Player, ItemId), Needed);
	if (Info.Supply == 0)
	{
		return Out + TEXT("; exists nowhere in the world");
	}
	if (Info.Supply < Needed)
	{
		Out += FString::Printf(TEXT("; only %d exist in the world"), Info.Supply);
	}
	TArray<FString> Where;
	int32 More = 0;
	for (const TPair<int32, int32>& Grant : Model.Players[Player].StartInventory)
	{
		if (Grant.Key == ItemId) { Where.Add(FString::Printf(TEXT("%d in start inventory"), Grant.Value)); }
	}
	for (const FUWLogicItemInstance& I : Model.Instances)
	{
		if (I.Player != Player || I.Id != ItemId) { continue; }
		if (Where.Num() >= 6) { ++More; continue; }
		if (I.Location == INDEX_NONE)
		{
			Where.Add(TEXT("unplaced (in the item pool)"));
		}
		else
		{
			Where.Add(FString::Printf(TEXT("at '%s' (%s)"), *Model.LocationLabel(I.Location),
				State.CanReachLocation(I.Location) ? TEXT("reachable") : TEXT("unreachable")));
		}
	}
	if (More > 0) { Where.Add(FString::Printf(TEXT("and %d more"), More)); }
	if (Where.Num() > 0) { Out += TEXT("; ") + FString::Join(Where, TEXT(", ")); }
	return Out;
}

void FUWLogicAnalysis::Validate(const FUWLogicModel& Model, FUWLogicValidationReport& Report)
{
	Report.bValid = true;
	FUWLogicState State(Model);
	State.Sweep();
	Report.bBeatable = State.HasBeaten();

	TArray<TArray<int32>> Incoming;
	Incoming.SetNum(Model.Regions.Num());
	for (int32 E = 0; E < Model.Entrances.Num(); ++E)
	{
		Incoming[Model.Entrances[E].To].Add(E);
	}

	// The doors that cut a region off: entrances out of reachable regions that lead, possibly through
	// other unreachable regions, to it.
	auto FindGates = [&](int32 Region)
	{
		TArray<int32> Gates;
		TSet<int32> Visited;
		TArray<int32> Queue;
		Queue.Add(Region);
		Visited.Add(Region);
		for (int32 Q = 0; Q < Queue.Num(); ++Q)
		{
			for (int32 E : Incoming[Queue[Q]])
			{
				const int32 From = Model.Entrances[E].From;
				if (State.CanReachRegion(From)) { Gates.AddUnique(E); }
				else if (!Visited.Contains(From))
				{
					Visited.Add(From);
					Queue.Add(From);
				}
			}
		}
		return Gates;
	};

	for (int32 L = 0; L < Model.Locations.Num(); ++L)
	{
		const FUWLogicLocation& Loc = Model.Locations[L];
		const bool bReach = State.CanReachLocation(L);
		if (!Loc.bEvent)
		{
			++Report.NumLocations;
			if (bReach) { ++Report.NumReachable; }
		}
		if (bReach) { continue; }

		FUWLogicUnreachable U;
		U.Player = Model.Players[Loc.Player].Name;
		U.Location = Loc.bEvent ? Loc.Name + TEXT(" (event)") : Loc.Name;
		U.Region = Model.Regions[Loc.Region].Name;
		U.bRegionReachable = State.CanReachRegion(Loc.Region);
		TArray<FUWLogicMissingItem> Missing;
		if (U.bRegionReachable)
		{
			U.Reason = TEXT("its rule fails; missing: ") + ExplainRule(Model, State, Loc.Rule, Loc.Player, Missing);
		}
		else
		{
			const TArray<int32> Gates = FindGates(Loc.Region);
			if (Gates.Num() == 0)
			{
				U.Reason = FString::Printf(TEXT("region '%s' is cut off: no entrance leads to it from anywhere reachable from '%s'"),
					*U.Region, *Model.Regions[Model.Players[Loc.Player].StartRegion].Name);
			}
			else
			{
				TArray<FString> Parts;
				for (int32 G = 0; G < Gates.Num() && G < 4; ++G)
				{
					const FUWLogicEntrance& E = Model.Entrances[Gates[G]];
					Parts.Add(FString::Printf(TEXT("'%s' needs %s"), *E.Name, *ExplainRule(Model, State, E.Rule, E.Player, Missing)));
				}
				if (Gates.Num() > 4) { Parts.Add(FString::Printf(TEXT("and %d more entrance(s)"), Gates.Num() - 4)); }
				U.Reason = FString::Printf(TEXT("region '%s' is unreachable; blocked at %s"), *U.Region, *FString::Join(Parts, TEXT("; ")));
			}
		}
		// One line per distinct item, with the largest count any blocking rule asked for.
		TArray<FUWLogicMissingItem> Distinct;
		for (const FUWLogicMissingItem& M : Missing)
		{
			FUWLogicMissingItem* Found = Distinct.FindByPredicate([&M](const FUWLogicMissingItem& D) { return D.Player == M.Player && D.Id == M.Id; });
			if (Found) { Found->Needed = FMath::Max(Found->Needed, M.Needed); }
			else { Distinct.Add(M); }
		}
		for (const FUWLogicMissingItem& M : Distinct)
		{
			U.MissingItems.Add(DescribeItemWhereabouts(Model, State, M.Player, M.Id, M.Needed, Loc.Player));
		}
		Report.Unreachable.Add(MoveTemp(U));
	}
	Report.bAllLocationsReachable = Report.NumReachable == Report.NumLocations;

	for (int32 R = 0; R < Model.Regions.Num(); ++R)
	{
		if (!State.CanReachRegion(R))
		{
			Report.UnreachableRegions.Add(FString::Printf(TEXT("%s: %s"), *Model.Players[Model.Regions[R].Player].Name, *Model.Regions[R].Name));
		}
	}

	for (int32 P = 0; P < Model.Players.Num(); ++P)
	{
		if (!State.HasBeaten(P))
		{
			TArray<FUWLogicMissingItem> Missing;
			FString Line = FString::Printf(TEXT("%s: goal needs %s"), *Model.Players[P].Name,
				*ExplainRule(Model, State, Model.Players[P].GoalRule, P, Missing));
			TArray<FString> Where;
			for (const FUWLogicMissingItem& M : Missing)
			{
				const FString W = DescribeItemWhereabouts(Model, State, M.Player, M.Id, M.Needed, P);
				if (!Where.Contains(W)) { Where.Add(W); }
			}
			if (Where.Num()) { Line += TEXT(" [") + FString::Join(Where, TEXT(" | ")) + TEXT("]"); }
			Report.UnmetGoals.Add(Line);
		}
	}

	TArray<int32> Unplaced;
	for (int32 I = 0; I < Model.Instances.Num(); ++I)
	{
		if (Model.Instances[I].Location == INDEX_NONE) { Unplaced.Add(I); }
	}
	Report.bHasUnplacedPool = Unplaced.Num() > 0;
	if (Report.bHasUnplacedPool)
	{
		FUWLogicState WithPool = State;
		for (int32 I : Unplaced) { WithPool.Collect(I); }
		Report.bBeatableWithPool = WithPool.Sweep();
		if (!Report.bBeatableWithPool)
		{
			for (int32 P = 0; P < Model.Players.Num(); ++P)
			{
				if (WithPool.HasBeaten(P)) { continue; }
				TArray<FUWLogicMissingItem> Missing;
				Report.Warnings.Add(FString::Printf(TEXT("%s: not beatable even if every pool item is found; goal needs %s"),
					*Model.Players[P].Name, *ExplainRule(Model, WithPool, Model.Players[P].GoalRule, P, Missing)));
			}
		}
	}
	else
	{
		Report.bBeatableWithPool = Report.bBeatable;
	}

	if (Report.bBeatable)
	{
		FString Error;
		if (!CreatePlaythrough(Model, Report.Spheres, Error))
		{
			Report.Warnings.Add(TEXT("playthrough: ") + Error);
		}
	}
}
