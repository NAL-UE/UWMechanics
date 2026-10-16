// Copyright NALWorlds Team. All Rights Reserved.
// Adapted from Archipelago BaseClasses.py CollectionState (MIT, LLCoolDave / Berserker66 / CaitSith2) and
// OoT-Randomizer Search.py (MIT, OoTRandomizer) — see ThirdPartyLicenses/Archipelago-MIT.txt,
// ThirdPartyLicenses/OoT-Randomizer-MIT.txt

#include "UWLogicState.h"
#include "UWLogicModel.h"

FUWLogicState::FUWLogicState(const FUWLogicModel& InModel, bool bWithStartInventory)
	: Model(&InModel)
{
	Checked.Init(false, InModel.Locations.Num());
	Players.SetNum(InModel.Players.Num());
	for (int32 P = 0; P < Players.Num(); ++P)
	{
		Players[P].Items.Init(0, InModel.Players[P].Items.Num());
	}
	if (bWithStartInventory)
	{
		for (int32 P = 0; P < Players.Num(); ++P)
		{
			for (const TPair<int32, int32>& Grant : InModel.Players[P].StartInventory)
			{
				if (InModel.Players[P].Items[Grant.Key].Class == EUWLogicItemClass::Progression)
				{
					CollectId(P, Grant.Key, Grant.Value);
				}
			}
		}
	}
}

void FUWLogicState::MarkStale(int32 Player)
{
	Players[Player].bStale = true;
	for (int32 W : Model->Players[Player].StaleClosure)
	{
		Players[W].bStale = true;
	}
}

void FUWLogicState::CollectId(int32 Player, int32 ItemId, int32 InCount)
{
	TArray<int32>& Items = Players[Player].Items;
	if (!Items.IsValidIndex(ItemId))
	{
		Items.SetNumZeroed(ItemId + 1);
	}
	Items[ItemId] += InCount;
	MarkStale(Player);
}

bool FUWLogicState::Collect(int32 Instance, int32 FromLocation)
{
	if (FromLocation != INDEX_NONE)
	{
		Checked[FromLocation] = true;
	}
	const FUWLogicItemInstance& I = Model->Instances[Instance];
	if (I.Class != EUWLogicItemClass::Progression)
	{
		return false;
	}
	CollectId(I.Player, I.Id, 1);
	return true;
}

void FUWLogicState::ResetPlayer(int32 Player)
{
	FUWLogicPlayerState& PS = Players[Player];
	PS.Reachable.Reset();
	PS.Blocked.Reset();
	PS.BlockedList.Reset();
	PS.bInitialized = false;
	PS.bStale = true;
}

bool FUWLogicState::Remove(int32 Instance)
{
	const FUWLogicItemInstance& I = Model->Instances[Instance];
	if (I.Class != EUWLogicItemClass::Progression)
	{
		return false;
	}
	TArray<int32>& Items = Players[I.Player].Items;
	if (!Items.IsValidIndex(I.Id) || Items[I.Id] <= 0)
	{
		return false;
	}
	--Items[I.Id];
	// Reachability only grows incrementally; losing an item can shrink it, so nothing cached for this
	// player, or for anyone whose rules read this player, can be trusted (AP CollectionState.remove).
	ResetPlayer(I.Player);
	for (int32 W : Model->Players[I.Player].StaleClosure)
	{
		ResetPlayer(W);
	}
	return true;
}

void FUWLogicState::UpdateReachable(int32 Player)
{
	FUWLogicPlayerState& PS = Players[Player];
	if (PS.bUpdating)
	{
		return;
	}
	PS.bUpdating = true;
	const FUWLogicPlayer& MP = Model->Players[Player];

	TArray<int32> Queue;
	while (Players[Player].bStale)
	{
		FUWLogicPlayerState& S = Players[Player];
		S.bStale = false;
		bool bGrew = false;

		if (!S.bInitialized)
		{
			S.Reachable.Init(false, MP.Regions.Num());
			S.Blocked.Init(false, MP.Entrances.Num());
			S.BlockedList.Reset();
			S.bInitialized = true;
			const FUWLogicRegion& Start = Model->Regions[MP.StartRegion];
			S.Reachable[Start.Local] = true;
			bGrew = true;
			for (int32 Ex : Start.Exits)
			{
				const int32 Local = Model->Entrances[Ex].Local;
				if (!S.Blocked[Local])
				{
					S.Blocked[Local] = true;
					S.BlockedList.Add(Local);
				}
			}
		}

		// Compact the blocked list and retry all of it: a stale state means an item arrived, and any of
		// these rules may pass now.
		{
			int32 W = 0;
			for (int32 K = 0; K < S.BlockedList.Num(); ++K)
			{
				const int32 Local = S.BlockedList[K];
				if (S.Blocked[Local])
				{
					S.BlockedList[W++] = Local;
				}
			}
			S.BlockedList.SetNum(W, EAllowShrinking::No);
		}
		Queue = S.BlockedList;

		for (int32 Head = 0; Head < Queue.Num(); ++Head)
		{
			const int32 Local = Queue[Head];
			// Players[] may not reallocate during evaluation (fixed size), but re-fetch for clarity after Eval.
			if (!Players[Player].Blocked[Local])
			{
				continue;
			}
			const int32 G = MP.Entrances[Local];
			const FUWLogicEntrance& E = Model->Entrances[G];
			const FUWLogicRegion& To = Model->Regions[E.To];
			if (Players[Player].Reachable[To.Local])
			{
				Players[Player].Blocked[Local] = false;
				continue;
			}
			if (!Eval(E.Rule))
			{
				continue;
			}
			FUWLogicPlayerState& S2 = Players[Player];
			S2.Reachable[To.Local] = true;
			S2.Blocked[Local] = false;
			bGrew = true;
			for (int32 Ex : To.Exits)
			{
				const int32 ExLocal = Model->Entrances[Ex].Local;
				if (!S2.Blocked[ExLocal])
				{
					S2.Blocked[ExLocal] = true;
					S2.BlockedList.Add(ExLocal);
				}
				Queue.Add(ExLocal);
			}
			// AP indirect conditions: entrances that asked "can I reach this region?" and were told no.
			for (int32 Ind : To.IndirectEntrances)
			{
				const int32 IndLocal = Model->Entrances[Ind].Local;
				if (S2.Blocked[IndLocal])
				{
					Queue.Add(IndLocal);
				}
			}
		}

		if (bGrew)
		{
			for (int32 W : MP.StaleClosure)
			{
				Players[W].bStale = true;
			}
		}
	}
	Players[Player].bUpdating = false;
}

bool FUWLogicState::CanReachRegion(int32 Region)
{
	const FUWLogicRegion& R = Model->Regions[Region];
	FUWLogicPlayerState& PS = Players[R.Player];
	if (PS.bStale && !PS.bUpdating)
	{
		UpdateReachable(R.Player);
	}
	const FUWLogicPlayerState& After = Players[R.Player];
	return After.bInitialized && After.Reachable[R.Local];
}

bool FUWLogicState::CanReachLocation(int32 Location)
{
	const FUWLogicLocation& L = Model->Locations[Location];
	return CanReachRegion(L.Region) && Eval(L.Rule);
}

bool FUWLogicState::CanReachEntrance(int32 Entrance)
{
	const FUWLogicEntrance& E = Model->Entrances[Entrance];
	return CanReachRegion(E.From) && Eval(E.Rule);
}

bool FUWLogicState::Eval(int32 NodeIndex)
{
	const FUWLogicNode& N = Model->Nodes[NodeIndex];
	switch (N.Op)
	{
	case EUWLogicOp::True: return true;
	case EUWLogicOp::False: return false;
	case EUWLogicOp::Has: return Count(N.Player, N.Index) >= N.Count;
	case EUWLogicOp::Group:
	{
		int32 Found = 0;
		for (int32 Id : Model->Players[N.Player].GroupItems[N.Index])
		{
			Found += Count(N.Player, Id);
			if (Found >= N.Count) { return true; }
		}
		return false;
	}
	case EUWLogicOp::Region: return CanReachRegion(N.Index);
	case EUWLogicOp::Location: return CanReachLocation(N.Index);
	case EUWLogicOp::Not: return !Eval(Model->Children[N.FirstChild]);
	case EUWLogicOp::And:
		for (int32 K = 0; K < N.NumChildren; ++K)
		{
			if (!Eval(Model->Children[N.FirstChild + K])) { return false; }
		}
		return true;
	case EUWLogicOp::Or:
		for (int32 K = 0; K < N.NumChildren; ++K)
		{
			if (Eval(Model->Children[N.FirstChild + K])) { return true; }
		}
		return false;
	}
	return false;
}

bool FUWLogicState::HasBeaten(int32 Player)
{
	if (Player != INDEX_NONE)
	{
		return Eval(Model->Players[Player].GoalRule);
	}
	for (int32 P = 0; P < Players.Num(); ++P)
	{
		if (!Eval(Model->Players[P].GoalRule))
		{
			return false;
		}
	}
	return true;
}

bool FUWLogicState::Sweep(const TArray<int32>* Locations, bool bStopWhenBeaten)
{
	const int32 NP = Players.Num();
	if (bStopWhenBeaten && HasBeaten())
	{
		return true;
	}

	TArray<TArray<int32>> Pending;
	Pending.SetNum(NP);
	auto Consider = [&](int32 L)
	{
		if (!Checked[L] && Model->IsAdvancement(Model->Locations[L].Item))
		{
			Pending[Model->Locations[L].Player].Add(L);
		}
	};
	if (Locations)
	{
		for (int32 L : *Locations) { Consider(L); }
	}
	else
	{
		for (int32 L = 0; L < Model->Locations.Num(); ++L) { Consider(L); }
	}

	// AP _sweep_for_advancements_impl: assume a player's locations only open up when that player (or a
	// player their rules read) receives an item, and confirm with one extra all-player pass at the end.
	TBitArray<> ToCheck(false, NP);
	for (int32 P = 0; P < NP; ++P) { ToCheck[P] = Pending[P].Num() > 0; }
	bool bCheckingIfFinished = false;
	TArray<int32> Reached;

	while (ToCheck.Contains(true))
	{
		TBitArray<> Next(false, NP);
		for (int32 P = 0; P < NP; ++P)
		{
			if (!ToCheck[P]) { continue; }
			Reached.Reset();
			TArray<int32>& List = Pending[P];
			int32 W = 0;
			for (int32 K = 0; K < List.Num(); ++K)
			{
				const int32 L = List[K];
				if (CanReachLocation(L)) { Reached.Add(L); }
				else { List[W++] = L; }
			}
			List.SetNum(W, EAllowShrinking::No);
			Next[P] = false;
			for (int32 L : Reached)
			{
				if (Checked[L]) { continue; }
				const int32 Inst = Model->Locations[L].Item;
				if (Collect(Inst, L))
				{
					const int32 Owner = Model->Instances[Inst].Player;
					Next[Owner] = Pending[Owner].Num() > 0;
					for (int32 Wt : Model->Players[Owner].StaleClosure)
					{
						if (Pending[Wt].Num() > 0) { Next[Wt] = true; }
					}
				}
			}
		}

		if (bStopWhenBeaten && HasBeaten())
		{
			return true;
		}

		if (!Next.Contains(true))
		{
			if (!bCheckingIfFinished)
			{
				bCheckingIfFinished = true;
				for (int32 P = 0; P < NP; ++P) { Next[P] = Pending[P].Num() > 0; }
			}
		}
		else
		{
			bCheckingIfFinished = false;
		}
		ToCheck = Next;
	}
	return HasBeaten();
}
