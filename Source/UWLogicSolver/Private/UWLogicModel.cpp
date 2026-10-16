// Copyright NALWorlds Team. All Rights Reserved.
// Adapted from Archipelago BaseClasses.py (MIT, LLCoolDave / Berserker66 / CaitSith2) and OoT-Randomizer
// RuleParser.py (MIT, OoTRandomizer) — see ThirdPartyLicenses/Archipelago-MIT.txt,
// ThirdPartyLicenses/OoT-Randomizer-MIT.txt

#include "UWLogicModel.h"
#include "UWLogicRule.h"
#include "Algo/StableSort.h"

namespace UWLogicModelPrivate
{
	static int32 ClassRank(EUWLogicItemClass C)
	{
		switch (C)
		{
		case EUWLogicItemClass::Progression: return 3;
		case EUWLogicItemClass::Useful: return 2;
		case EUWLogicItemClass::Trap: return 1;
		default: return 0;
		}
	}

	static bool IsCheapOp(EUWLogicOp Op)
	{
		return Op == EUWLogicOp::Has || Op == EUWLogicOp::Group || Op == EUWLogicOp::True || Op == EUWLogicOp::False;
	}
}

int32 FUWLogicModel::AddNode(const FUWLogicNode& Node)
{
	return Nodes.Add(Node);
}

int32 FUWLogicModel::FindPlayer(const FString& NameOrNumber) const
{
	const FString Trimmed = NameOrNumber.TrimStartAndEnd();
	for (int32 P = 0; P < Players.Num(); ++P)
	{
		if (Players[P].Name.Equals(Trimmed, ESearchCase::IgnoreCase))
		{
			return P;
		}
	}
	if (!Trimmed.IsEmpty() && Trimmed.IsNumeric())
	{
		const int32 N = FCString::Atoi(*Trimmed);
		if (N >= 1 && N <= Players.Num())
		{
			return N - 1;
		}
	}
	return INDEX_NONE;
}

int32 FUWLogicModel::FindLocation(int32 Player, const FString& Name) const
{
	if (!Players.IsValidIndex(Player)) { return INDEX_NONE; }
	const int32* L = Players[Player].LocationIndex.Find(Name);
	return L ? *L : INDEX_NONE;
}

int32 FUWLogicModel::FindRegion(int32 Player, const FString& Name) const
{
	if (!Players.IsValidIndex(Player)) { return INDEX_NONE; }
	const int32* R = Players[Player].RegionIndex.Find(Name);
	return R ? *R : INDEX_NONE;
}

int32 FUWLogicModel::GetOrAddItem(int32 Player, const FString& Name)
{
	FUWLogicPlayer& P = Players[Player];
	if (const int32* Found = P.ItemIndex.Find(Name))
	{
		return *Found;
	}
	FUWLogicItemInfo Info;
	Info.Name = Name;
	Info.Key = FName(*Name);
	const int32 Id = P.Items.Add(MoveTemp(Info));
	P.ItemIndex.Add(Name, Id);
	return Id;
}

int32 FUWLogicModel::GetOrAddGroup(int32 Player, const FString& Name)
{
	FUWLogicPlayer& P = Players[Player];
	if (const int32* Found = P.GroupIndex.Find(Name))
	{
		return *Found;
	}
	const int32 Id = P.GroupNames.Add(Name);
	P.GroupItems.AddDefaulted();
	P.GroupIndex.Add(Name, Id);
	return Id;
}

int32 FUWLogicModel::DeclareRegion(int32 Player, const FString& Name)
{
	FUWLogicPlayer& P = Players[Player];
	if (const int32* Found = P.RegionIndex.Find(Name))
	{
		return *Found;
	}
	FUWLogicRegion R;
	R.Name = Name;
	R.Player = Player;
	R.Local = P.Regions.Num();
	const int32 G = Regions.Add(MoveTemp(R));
	P.Regions.Add(G);
	P.RegionIndex.Add(Name, G);
	return G;
}

int32 FUWLogicModel::AddInstance(int32 Player, const FString& ItemName, EUWLogicItemClass Class, bool bPadding)
{
	const int32 Id = GetOrAddItem(Player, ItemName);
	FUWLogicItemInfo& Info = Players[Player].Items[Id];
	if (UWLogicModelPrivate::ClassRank(Class) > UWLogicModelPrivate::ClassRank(Info.Class))
	{
		Info.Class = Class;
	}
	++Info.Supply;
	FUWLogicItemInstance Inst;
	Inst.Player = Player;
	Inst.Id = Id;
	Inst.Class = Info.Class;
	Inst.bPadding = bPadding;
	return Instances.Add(Inst);
}

void FUWLogicModel::PlaceItem(int32 Location, int32 Instance)
{
	check(Locations[Location].Item == INDEX_NONE);
	Locations[Location].Item = Instance;
	Instances[Instance].Location = Location;
}

void FUWLogicModel::UnplaceItem(int32 Location)
{
	const int32 Inst = Locations[Location].Item;
	if (Inst != INDEX_NONE)
	{
		Instances[Inst].Location = INDEX_NONE;
		Locations[Location].Item = INDEX_NONE;
	}
}

bool FUWLogicModel::IsItemAllowed(int32 LocationIndex, int32 Instance) const
{
	const FUWLogicLocation& L = Locations[LocationIndex];
	const FUWLogicItemInstance& I = Instances[Instance];
	if ((L.bOwnItemsOnly || !bCrossWorldItems) && I.Player != L.Player)
	{
		return false;
	}
	const FUWLogicItemInfo& Info = Players[I.Player].Items[I.Id];
	if (L.bForbidImportant && (I.Class == EUWLogicItemClass::Progression || I.Class == EUWLogicItemClass::Useful)
		&& Players[I.Player].Accessibility != EUWLogicAccessibility::Minimal)
	{
		return false;
	}
	for (const FName& G : L.ForbiddenGroups)
	{
		if (Info.Groups.Contains(G)) { return false; }
	}
	if (L.AllowedItems.Num() || L.AllowedGroups.Num())
	{
		if (L.AllowedItems.Contains(Info.Key)) { return true; }
		for (const FName& G : L.AllowedGroups)
		{
			if (Info.Groups.Contains(G)) { return true; }
		}
		return false;
	}
	return true;
}

FString FUWLogicModel::LocationLabel(int32 Location) const
{
	const FUWLogicLocation& L = Locations[Location];
	return Players.Num() > 1 ? FString::Printf(TEXT("%s (%s)"), *L.Name, *Players[L.Player].Name) : L.Name;
}

FString FUWLogicModel::RegionLabel(int32 Region) const
{
	const FUWLogicRegion& R = Regions[Region];
	return Players.Num() > 1 ? FString::Printf(TEXT("%s (%s)"), *R.Name, *Players[R.Player].Name) : R.Name;
}

void FUWLogicModel::AddWatcher(int32 Referenced, int32 Owner)
{
	if (Referenced != Owner)
	{
		Players[Referenced].DirectWatchers.AddUnique(Owner);
	}
}

int32 FUWLogicModel::CompileAst(const FUWLogicAst& Ast, int32 Owner, FString& OutError)
{
	using namespace UWLogicModelPrivate;

	auto ResolvePlayer = [&](int32& OutPlayer) -> bool
	{
		if (Ast.Player.IsEmpty())
		{
			OutPlayer = Owner;
			return true;
		}
		OutPlayer = FindPlayer(Ast.Player);
		if (OutPlayer == INDEX_NONE)
		{
			OutError = FString::Printf(TEXT("column %d: unknown player '%s'"), Ast.Position + 1, *Ast.Player);
			return false;
		}
		return true;
	};

	switch (Ast.Kind)
	{
	case EUWLogicAstKind::True: return TrueNode;
	case EUWLogicAstKind::False: return FalseNode;
	case EUWLogicAstKind::Has:
	{
		int32 P;
		if (!ResolvePlayer(P)) { return INDEX_NONE; }
		if (Ast.Count <= 0) { return TrueNode; }
		const int32 Id = GetOrAddItem(P, Ast.Name);
		Players[P].Items[Id].bReferenced = true;
		AddWatcher(P, Owner);
		FUWLogicNode N;
		N.Op = EUWLogicOp::Has;
		N.Player = P;
		N.Index = Id;
		N.Count = Ast.Count;
		return AddNode(N);
	}
	case EUWLogicAstKind::Group:
	{
		int32 P;
		if (!ResolvePlayer(P)) { return INDEX_NONE; }
		if (Ast.Count <= 0) { return TrueNode; }
		const bool bKnown = Players[P].GroupIndex.Contains(Ast.Name);
		const int32 Gid = GetOrAddGroup(P, Ast.Name);
		if (!bKnown && Warnings)
		{
			Warnings->Add(FString::Printf(TEXT("Player '%s': group '%s' is used by a rule but no item belongs to it"),
				*Players[P].Name, *Ast.Name));
		}
		for (int32 Id : Players[P].GroupItems[Gid])
		{
			Players[P].Items[Id].bReferenced = true;
		}
		AddWatcher(P, Owner);
		FUWLogicNode N;
		N.Op = EUWLogicOp::Group;
		N.Player = P;
		N.Index = Gid;
		N.Count = Ast.Count;
		return AddNode(N);
	}
	case EUWLogicAstKind::CanReachRegion:
	{
		int32 P;
		if (!ResolvePlayer(P)) { return INDEX_NONE; }
		const int32 R = FindRegion(P, Ast.Name);
		if (R == INDEX_NONE)
		{
			OutError = FString::Printf(TEXT("column %d: unknown region '%s'"), Ast.Position + 1, *Ast.Name);
			return INDEX_NONE;
		}
		AddWatcher(P, Owner);
		FUWLogicNode N;
		N.Op = EUWLogicOp::Region;
		N.Player = P;
		N.Index = R;
		return AddNode(N);
	}
	case EUWLogicAstKind::CanReachLocation:
	{
		int32 P;
		if (!ResolvePlayer(P)) { return INDEX_NONE; }
		const int32 L = FindLocation(P, Ast.Name);
		if (L == INDEX_NONE)
		{
			OutError = FString::Printf(TEXT("column %d: unknown location '%s'"), Ast.Position + 1, *Ast.Name);
			return INDEX_NONE;
		}
		AddWatcher(P, Owner);
		FUWLogicNode N;
		N.Op = EUWLogicOp::Location;
		N.Player = P;
		N.Index = L;
		return AddNode(N);
	}
	case EUWLogicAstKind::Not:
	{
		if (Ast.Children.Num() != 1) { OutError = TEXT("malformed 'not'"); return INDEX_NONE; }
		const int32 C = CompileAst(Ast.Children[0], Owner, OutError);
		if (C == INDEX_NONE) { return INDEX_NONE; }
		if (C == TrueNode) { return FalseNode; }
		if (C == FalseNode) { return TrueNode; }
		if (Nodes[C].Op == EUWLogicOp::Not) { return Children[Nodes[C].FirstChild]; }
		FUWLogicNode N;
		N.Op = EUWLogicOp::Not;
		N.FirstChild = Children.Add(C);
		N.NumChildren = 1;
		return AddNode(N);
	}
	case EUWLogicAstKind::And:
	case EUWLogicAstKind::Or:
	{
		// OoTR visit_BoolOp: drop identity constants, short-circuit on the absorbing one, and splice
		// nested same-operator nodes into this one.
		const bool bIsAnd = Ast.Kind == EUWLogicAstKind::And;
		const EUWLogicOp Op = bIsAnd ? EUWLogicOp::And : EUWLogicOp::Or;
		const int32 Identity = bIsAnd ? TrueNode : FalseNode;
		const int32 Absorb = bIsAnd ? FalseNode : TrueNode;
		TArray<int32> Kids;
		for (const FUWLogicAst& Child : Ast.Children)
		{
			const int32 C = CompileAst(Child, Owner, OutError);
			if (C == INDEX_NONE) { return INDEX_NONE; }
			if (C == Absorb) { return Absorb; }
			if (C == Identity) { continue; }
			if (Nodes[C].Op == Op)
			{
				for (int32 K = 0; K < Nodes[C].NumChildren; ++K)
				{
					Kids.Add(Children[Nodes[C].FirstChild + K]);
				}
			}
			else
			{
				Kids.Add(C);
			}
		}
		if (Kids.Num() == 0) { return Identity; }
		if (Kids.Num() == 1) { return Kids[0]; }
		// Inventory checks are array lookups; reachability checks may trigger a region update. Test the
		// cheap ones first so short-circuiting skips the expensive ones as often as possible.
		Algo::StableSortBy(Kids, [this](int32 K) { return IsCheapOp(Nodes[K].Op) ? 0 : 1; });
		FUWLogicNode N;
		N.Op = Op;
		N.FirstChild = Children.Num();
		N.NumChildren = Kids.Num();
		Children.Append(Kids);
		return AddNode(N);
	}
	}
	OutError = TEXT("unknown rule node");
	return INDEX_NONE;
}

int32 FUWLogicModel::CompileRuleText(int32 Player, const FString& Text, const FString& Context, FString& OutError)
{
	FUWLogicAst Ast;
	FUWLogicParseError ParseError;
	if (!FUWLogicRuleParser::Parse(Text, Ast, ParseError))
	{
		OutError = FString::Printf(TEXT("%s: rule \"%s\": %s"), *Context, *Text, *ParseError.ToString());
		return INDEX_NONE;
	}
	FString CompileError;
	const int32 Node = CompileAst(Ast, Player, CompileError);
	if (Node == INDEX_NONE)
	{
		OutError = FString::Printf(TEXT("%s: rule \"%s\": %s"), *Context, *Text, *CompileError);
	}
	return Node;
}

void FUWLogicModel::CollectRegionDeps(int32 Node, TArray<int32>& OutRegions, TSet<int32>& VisitedLocations) const
{
	const FUWLogicNode& N = Nodes[Node];
	switch (N.Op)
	{
	case EUWLogicOp::Region:
		OutRegions.AddUnique(N.Index);
		break;
	case EUWLogicOp::Location:
		OutRegions.AddUnique(Locations[N.Index].Region);
		if (!VisitedLocations.Contains(N.Index))
		{
			VisitedLocations.Add(N.Index);
			CollectRegionDeps(Locations[N.Index].Rule, OutRegions, VisitedLocations);
		}
		break;
	case EUWLogicOp::Not:
	case EUWLogicOp::And:
	case EUWLogicOp::Or:
		for (int32 K = 0; K < N.NumChildren; ++K)
		{
			CollectRegionDeps(Children[N.FirstChild + K], OutRegions, VisitedLocations);
		}
		break;
	default:
		break;
	}
}

bool FUWLogicModel::Compile(const FUWLogicWorldDef& Def, TArray<FString>& OutErrors, TArray<FString>& OutWarnings)
{
	using namespace UWLogicModelPrivate;

	*this = FUWLogicModel();
	Warnings = &OutWarnings;
	bCrossWorldItems = Def.bCrossWorldItems;
	const int32 ErrorsBefore = OutErrors.Num();

	{
		FUWLogicNode T;
		T.Op = EUWLogicOp::True;
		AddNode(T);
		FUWLogicNode F;
		F.Op = EUWLogicOp::False;
		AddNode(F);
	}

	if (Def.Players.Num() == 0)
	{
		OutErrors.Add(TEXT("the world has no players"));
		Warnings = nullptr;
		return false;
	}

	// ── Players ──
	for (int32 P = 0; P < Def.Players.Num(); ++P)
	{
		FUWLogicPlayer& Player = Players.AddDefaulted_GetRef();
		Player.Name = Def.Players[P].Name.TrimStartAndEnd();
		if (Player.Name.IsEmpty())
		{
			Player.Name = FString::Printf(TEXT("Player%d"), P + 1);
		}
		Player.Accessibility = Def.Players[P].Accessibility;
		for (int32 Q = 0; Q < P; ++Q)
		{
			if (Players[Q].Name.Equals(Player.Name, ESearchCase::IgnoreCase))
			{
				OutErrors.Add(FString::Printf(TEXT("duplicate player name '%s'"), *Player.Name));
			}
		}
	}

	// ── Regions (explicit first, then implicitly by reference) ──
	for (int32 P = 0; P < Def.Players.Num(); ++P)
	{
		const FUWLogicPlayerDef& PD = Def.Players[P];
		for (const FUWLogicRegionDef& R : PD.Regions)
		{
			const FString Name = R.Name.TrimStartAndEnd();
			if (Name.IsEmpty())
			{
				OutErrors.Add(FString::Printf(TEXT("Player '%s': a region has no name"), *Players[P].Name));
				continue;
			}
			DeclareRegion(P, Name);
		}
		const FString Start = PD.StartRegion.TrimStartAndEnd().IsEmpty() ? FString(TEXT("Start")) : PD.StartRegion.TrimStartAndEnd();
		Players[P].StartRegion = DeclareRegion(P, Start);
		for (const FUWLogicEntranceDef& E : PD.Entrances)
		{
			if (!E.From.TrimStartAndEnd().IsEmpty()) { DeclareRegion(P, E.From.TrimStartAndEnd()); }
			if (!E.To.TrimStartAndEnd().IsEmpty()) { DeclareRegion(P, E.To.TrimStartAndEnd()); }
		}
		for (const FUWLogicLocationDef& L : PD.Locations)
		{
			if (!L.Region.TrimStartAndEnd().IsEmpty()) { DeclareRegion(P, L.Region.TrimStartAndEnd()); }
		}
	}

	// ── Pool items, start inventory ──
	for (int32 P = 0; P < Def.Players.Num(); ++P)
	{
		for (const FUWLogicItemDef& I : Def.Players[P].Items)
		{
			const FString Name = I.Name.TrimStartAndEnd();
			if (Name.IsEmpty())
			{
				OutErrors.Add(FString::Printf(TEXT("Player '%s': a pool item has no name"), *Players[P].Name));
				continue;
			}
			if (I.Count < 0)
			{
				OutErrors.Add(FString::Printf(TEXT("Player '%s': item '%s' has a negative count"), *Players[P].Name, *Name));
				continue;
			}
			const int32 Id = GetOrAddItem(P, Name);
			FUWLogicItemInfo& Info = Players[P].Items[Id];
			if (ClassRank(I.Classification) > ClassRank(Info.Class)) { Info.Class = I.Classification; }
			for (const FString& G : I.Groups)
			{
				const FString GT = G.TrimStartAndEnd();
				if (!GT.IsEmpty()) { Info.Groups.AddUnique(FName(*GT)); }
			}
			for (int32 C = 0; C < I.Count; ++C)
			{
				AddInstance(P, Name, I.Classification, false);
			}
		}
		for (const FUWLogicItemDef& I : Def.Players[P].StartInventory)
		{
			const FString Name = I.Name.TrimStartAndEnd();
			if (Name.IsEmpty() || I.Count <= 0) { continue; }
			const int32 Id = GetOrAddItem(P, Name);
			FUWLogicItemInfo& Info = Players[P].Items[Id];
			if (ClassRank(I.Classification) > ClassRank(Info.Class)) { Info.Class = I.Classification; }
			for (const FString& G : I.Groups)
			{
				const FString GT = G.TrimStartAndEnd();
				if (!GT.IsEmpty()) { Info.Groups.AddUnique(FName(*GT)); }
			}
			Info.Supply += I.Count;
			Players[P].StartInventory.Add(TPair<int32, int32>(Id, I.Count));
		}
	}

	// ── Locations (declared before any rule compiles, so can_reach_location resolves forward) ──
	for (int32 P = 0; P < Def.Players.Num(); ++P)
	{
		const FUWLogicPlayerDef& PD = Def.Players[P];
		for (int32 Li = 0; Li < PD.Locations.Num(); ++Li)
		{
			const FUWLogicLocationDef& LD = PD.Locations[Li];
			const FString Name = LD.Name.TrimStartAndEnd();
			const FString RegionName = LD.Region.TrimStartAndEnd();
			if (Name.IsEmpty())
			{
				OutErrors.Add(FString::Printf(TEXT("Player '%s': location #%d has no name"), *Players[P].Name, Li));
				continue;
			}
			if (RegionName.IsEmpty())
			{
				OutErrors.Add(FString::Printf(TEXT("Player '%s': location '%s' has no region"), *Players[P].Name, *Name));
				continue;
			}
			if (Players[P].LocationIndex.Contains(Name))
			{
				OutErrors.Add(FString::Printf(TEXT("Player '%s': duplicate location '%s'"), *Players[P].Name, *Name));
				continue;
			}
			FUWLogicLocation L;
			L.Name = Name;
			L.Player = P;
			L.Region = FindRegion(P, RegionName);
			L.RuleText = LD.Rule;
			L.bEvent = LD.bEvent;
			L.Type = LD.Type;
			L.bOwnItemsOnly = LD.bOwnItemsOnly;
			L.DefIndex = Li;
			for (const FString& S : LD.AllowedItems) { if (!S.TrimStartAndEnd().IsEmpty()) { L.AllowedItems.AddUnique(FName(*S.TrimStartAndEnd())); } }
			for (const FString& S : LD.AllowedGroups) { if (!S.TrimStartAndEnd().IsEmpty()) { L.AllowedGroups.AddUnique(FName(*S.TrimStartAndEnd())); } }
			for (const FString& S : LD.ForbiddenGroups) { if (!S.TrimStartAndEnd().IsEmpty()) { L.ForbiddenGroups.AddUnique(FName(*S.TrimStartAndEnd())); } }
			const int32 G = Locations.Add(MoveTemp(L));
			Players[P].Locations.Add(G);
			Players[P].LocationIndex.Add(Name, G);
			Regions[Locations[G].Region].Locations.Add(G);

			// Fixed and event items become locked instances right away (AP place_locked_item).
			FString ItemName = LD.Item.TrimStartAndEnd();
			if (LD.bEvent && ItemName.IsEmpty())
			{
				ItemName = Name;
			}
			if (!ItemName.IsEmpty())
			{
				int32 ItemOwner = P;
				if (!LD.ItemPlayer.TrimStartAndEnd().IsEmpty())
				{
					ItemOwner = FindPlayer(LD.ItemPlayer);
					if (ItemOwner == INDEX_NONE)
					{
						OutErrors.Add(FString::Printf(TEXT("Player '%s': location '%s' names unknown item player '%s'"),
							*Players[P].Name, *Name, *LD.ItemPlayer));
						continue;
					}
				}
				const int32 Id = GetOrAddItem(ItemOwner, ItemName);
				if (LD.bEvent)
				{
					Players[ItemOwner].Items[Id].bEvent = true;
					Players[ItemOwner].Items[Id].Class = EUWLogicItemClass::Progression;
				}
				const int32 Inst = AddInstance(ItemOwner, ItemName, Players[ItemOwner].Items[Id].Class, false);
				Instances[Inst].bLocked = true;
				Locations[G].bLocked = true;
				PlaceItem(G, Inst);
			}
		}
	}

	// ── Group tables (before rules, so group() sees every member) ──
	for (int32 P = 0; P < Players.Num(); ++P)
	{
		FUWLogicPlayer& Player = Players[P];
		for (int32 Id = 0; Id < Player.Items.Num(); ++Id)
		{
			for (const FName& G : Player.Items[Id].Groups)
			{
				const int32 Gid = GetOrAddGroup(P, G.ToString());
				Player.GroupItems[Gid].AddUnique(Id);
				Player.Items[Id].GroupIds.AddUnique(Gid);
			}
		}
	}

	// ── Entrances ──
	for (int32 P = 0; P < Def.Players.Num(); ++P)
	{
		const FUWLogicPlayerDef& PD = Def.Players[P];
		for (int32 Ei = 0; Ei < PD.Entrances.Num(); ++Ei)
		{
			const FUWLogicEntranceDef& ED = PD.Entrances[Ei];
			const FString From = ED.From.TrimStartAndEnd();
			const FString To = ED.To.TrimStartAndEnd();
			if (From.IsEmpty() || To.IsEmpty())
			{
				OutErrors.Add(FString::Printf(TEXT("Player '%s': entrance #%d needs both 'from' and 'to'"), *Players[P].Name, Ei));
				continue;
			}
			FString Name = ED.Name.TrimStartAndEnd();
			if (Name.IsEmpty())
			{
				Name = FString::Printf(TEXT("%s -> %s"), *From, *To);
				const FString Base = Name;
				for (int32 Suffix = 2; Players[P].EntranceIndex.Contains(Name); ++Suffix)
				{
					Name = FString::Printf(TEXT("%s (%d)"), *Base, Suffix);
				}
			}
			if (Players[P].EntranceIndex.Contains(Name))
			{
				OutErrors.Add(FString::Printf(TEXT("Player '%s': duplicate entrance '%s'"), *Players[P].Name, *Name));
				continue;
			}
			FUWLogicEntrance E;
			E.Name = Name;
			E.Player = P;
			E.Local = Players[P].Entrances.Num();
			E.From = FindRegion(P, From);
			E.To = FindRegion(P, To);
			E.RuleText = ED.Rule;
			E.ShuffleGroup = ED.ShuffleGroup.TrimStartAndEnd();
			E.DefIndex = Ei;
			const int32 G = Entrances.Add(MoveTemp(E));
			Players[P].Entrances.Add(G);
			Players[P].EntranceIndex.Add(Name, G);
			Regions[Entrances[G].From].Exits.Add(G);
		}
		for (int32 G : Players[P].Entrances)
		{
			const FString ReverseName = PD.Entrances[Entrances[G].DefIndex].Reverse.TrimStartAndEnd();
			if (ReverseName.IsEmpty()) { continue; }
			const int32* R = Players[P].EntranceIndex.Find(ReverseName);
			if (!R)
			{
				OutErrors.Add(FString::Printf(TEXT("Player '%s': entrance '%s' names unknown reverse '%s'"),
					*Players[P].Name, *Entrances[G].Name, *ReverseName));
				continue;
			}
			Entrances[G].Reverse = *R;
		}
	}

	// ── Rules ──
	for (int32 G = 0; G < Entrances.Num(); ++G)
	{
		FUWLogicEntrance& E = Entrances[G];
		FString Err;
		const int32 Node = CompileRuleText(E.Player, E.RuleText,
			FString::Printf(TEXT("Player '%s' entrance '%s'"), *Players[E.Player].Name, *E.Name), Err);
		if (Node == INDEX_NONE) { OutErrors.Add(Err); }
		Entrances[G].Rule = Node == INDEX_NONE ? FalseNode : Node;
	}
	for (int32 G = 0; G < Locations.Num(); ++G)
	{
		FString Err;
		const int32 Node = CompileRuleText(Locations[G].Player, Locations[G].RuleText,
			FString::Printf(TEXT("Player '%s' location '%s'"), *Players[Locations[G].Player].Name, *Locations[G].Name), Err);
		if (Node == INDEX_NONE) { OutErrors.Add(Err); }
		Locations[G].Rule = Node == INDEX_NONE ? FalseNode : Node;
	}
	for (int32 P = 0; P < Players.Num(); ++P)
	{
		Players[P].GoalText = Def.Players[P].Goal;
		FString Err;
		const int32 Node = CompileRuleText(P, Def.Players[P].Goal, FString::Printf(TEXT("Player '%s' goal"), *Players[P].Name), Err);
		if (Node == INDEX_NONE) { OutErrors.Add(Err); }
		Players[P].GoalRule = Node == INDEX_NONE ? FalseNode : Node;
	}

	// ── Promotion: an item a rule reads is progression, whatever it was declared as ──
	for (FUWLogicPlayer& Player : Players)
	{
		for (FUWLogicItemInfo& Info : Player.Items)
		{
			if (Info.bReferenced || Info.bEvent)
			{
				Info.Class = EUWLogicItemClass::Progression;
			}
		}
	}
	for (FUWLogicItemInstance& Inst : Instances)
	{
		Inst.Class = Players[Inst.Player].Items[Inst.Id].Class;
	}
	for (const FUWLogicPlayer& Player : Players)
	{
		for (const FUWLogicItemInfo& Info : Player.Items)
		{
			if (Info.bReferenced && Info.Supply == 0)
			{
				OutWarnings.Add(FString::Printf(TEXT("Player '%s': item '%s' is required by a rule but exists nowhere (not in the pool, fixed at a location, or in the start inventory)"),
					*Player.Name, *Info.Name));
			}
		}
	}

	// ── Indirect conditions + cross-player staleness ──
	for (int32 G = 0; G < Entrances.Num(); ++G)
	{
		TArray<int32> Deps;
		TSet<int32> Visited;
		CollectRegionDeps(Entrances[G].Rule, Deps, Visited);
		for (int32 R : Deps)
		{
			if (Regions[R].Player == Entrances[G].Player)
			{
				Regions[R].IndirectEntrances.AddUnique(G);
			}
			else
			{
				AddWatcher(Regions[R].Player, Entrances[G].Player);
			}
		}
	}
	for (int32 P = 0; P < Players.Num(); ++P)
	{
		TArray<int32> Queue = Players[P].DirectWatchers;
		TSet<int32> Seen;
		Seen.Add(P);
		for (int32 Qi = 0; Qi < Queue.Num(); ++Qi)
		{
			const int32 W = Queue[Qi];
			if (Seen.Contains(W)) { continue; }
			Seen.Add(W);
			Players[P].StaleClosure.Add(W);
			Queue.Append(Players[W].DirectWatchers);
		}
	}

	Warnings = nullptr;
	return OutErrors.Num() == ErrorsBefore;
}

FString FUWLogicModel::NodeToString(int32 Node, int32 ViewPlayer) const
{
	const FUWLogicNode& N = Nodes[Node];
	auto Suffix = [&](int32 P) { return P != ViewPlayer ? FString::Printf(TEXT("@%s"), *Players[P].Name) : FString(); };
	switch (N.Op)
	{
	case EUWLogicOp::True: return TEXT("true");
	case EUWLogicOp::False: return TEXT("false");
	case EUWLogicOp::Has:
		return N.Count == 1 ? Players[N.Player].Items[N.Index].Name + Suffix(N.Player)
			: FString::Printf(TEXT("count(%s%s, %d)"), *Players[N.Player].Items[N.Index].Name, *Suffix(N.Player), N.Count);
	case EUWLogicOp::Group:
		return FString::Printf(TEXT("group(%s%s, %d)"), *Players[N.Player].GroupNames[N.Index], *Suffix(N.Player), N.Count);
	case EUWLogicOp::Region:
		return FString::Printf(TEXT("can_reach(%s%s)"), *Regions[N.Index].Name, *Suffix(N.Player));
	case EUWLogicOp::Location:
		return FString::Printf(TEXT("can_reach_location(%s%s)"), *Locations[N.Index].Name, *Suffix(N.Player));
	case EUWLogicOp::Not:
		return FString::Printf(TEXT("not %s"), *NodeToString(Children[N.FirstChild], ViewPlayer));
	case EUWLogicOp::And:
	case EUWLogicOp::Or:
	{
		TArray<FString> Parts;
		for (int32 K = 0; K < N.NumChildren; ++K)
		{
			Parts.Add(NodeToString(Children[N.FirstChild + K], ViewPlayer));
		}
		return FString::Printf(TEXT("(%s)"), *FString::Join(Parts, N.Op == EUWLogicOp::And ? TEXT(" and ") : TEXT(" or ")));
	}
	}
	return TEXT("?");
}
