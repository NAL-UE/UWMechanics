// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "UWLogicRule.h"
#include "UWLogicTypes.h"

namespace UWLogicTest
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter;

	inline FUWLogicPlayerDef& AddPlayer(FUWLogicWorldDef& W, const FString& Name, const FString& Start, const FString& Goal)
	{
		FUWLogicPlayerDef& P = W.Players.AddDefaulted_GetRef();
		P.Name = Name;
		P.StartRegion = Start;
		P.Goal = Goal;
		return P;
	}

	inline FUWLogicEntranceDef& Ent(FUWLogicPlayerDef& P, const FString& From, const FString& To, const FString& Rule = FString())
	{
		FUWLogicEntranceDef& E = P.Entrances.AddDefaulted_GetRef();
		E.From = From;
		E.To = To;
		E.Rule = Rule;
		return E;
	}

	/** A door and its way back, both in a shuffle group. */
	inline void TwoWay(FUWLogicPlayerDef& P, const FString& Name, const FString& From, const FString& To, const FString& Group, const FString& Rule = FString())
	{
		FUWLogicEntranceDef& A = Ent(P, From, To, Rule);
		A.Name = Name;
		A.Reverse = Name + TEXT(" Back");
		A.ShuffleGroup = Group;
		FUWLogicEntranceDef& B = Ent(P, To, From);
		B.Name = Name + TEXT(" Back");
		B.Reverse = Name;
		B.ShuffleGroup = Group;
	}

	inline FUWLogicLocationDef& Loc(FUWLogicPlayerDef& P, const FString& Name, const FString& Region, const FString& Rule = FString(), const FString& Item = FString())
	{
		FUWLogicLocationDef& L = P.Locations.AddDefaulted_GetRef();
		L.Name = Name;
		L.Region = Region;
		L.Rule = Rule;
		L.Item = Item;
		return L;
	}

	inline FUWLogicLocationDef& Event(FUWLogicPlayerDef& P, const FString& Name, const FString& Region, const FString& Item, const FString& Rule = FString())
	{
		FUWLogicLocationDef& L = Loc(P, Name, Region, Rule, Item);
		L.bEvent = true;
		return L;
	}

	inline FUWLogicItemDef& Item(FUWLogicPlayerDef& P, const FString& Name, EUWLogicItemClass Class, int32 Count = 1, const TArray<FString>& Groups = {})
	{
		FUWLogicItemDef& I = P.Items.AddDefaulted_GetRef();
		I.Name = Name;
		I.Classification = Class;
		I.Count = Count;
		I.Groups = Groups;
		return I;
	}

	inline const FUWLogicPlacement* FindPlacement(const TArray<FUWLogicPlacement>& Ps, const FString& Player, const FString& Location)
	{
		return Ps.FindByPredicate([&](const FUWLogicPlacement& X) { return X.Player == Player && X.Location == Location; });
	}

	/**
	 * Independent oracle for single-player worlds: a naive fixed point straight over the definition and the
	 * parser's AST, sharing nothing with FUWLogicModel/FUWLogicState. Locations' Item fields must be filled.
	 */
	struct FNaiveOracle
	{
		const FUWLogicPlayerDef& P;
		TMap<FString, int32> Inventory;
		TSet<FString> Regions;
		TSet<FString> Checked;
		TMap<FString, TArray<FString>> GroupMembers;
		TMap<FString, FUWLogicAst> Rules;

		/** GroupSource: the player definition that still has its item pool (a generated world has none). */
		FNaiveOracle(const FUWLogicPlayerDef& InP, const FUWLogicPlayerDef& GroupSource) : P(InP)
		{
			for (const FUWLogicItemDef& I : GroupSource.Items) { for (const FString& G : I.Groups) { GroupMembers.FindOrAdd(G).AddUnique(I.Name); } }
			for (const FUWLogicItemDef& I : P.StartInventory) { Inventory.FindOrAdd(I.Name) += I.Count; }
		}

		const FUWLogicAst& Parsed(const FString& Rule)
		{
			if (FUWLogicAst* Found = Rules.Find(Rule)) { return *Found; }
			FUWLogicAst Ast;
			FUWLogicParseError Err;
			FUWLogicRuleParser::Parse(Rule, Ast, Err);
			return Rules.Add(Rule, MoveTemp(Ast));
		}

		bool Eval(const FUWLogicAst& A) const
		{
			switch (A.Kind)
			{
			case EUWLogicAstKind::True: return true;
			case EUWLogicAstKind::False: return false;
			case EUWLogicAstKind::Has: { const int32* N = Inventory.Find(A.Name); return (N ? *N : 0) >= A.Count; }
			case EUWLogicAstKind::Group:
			{
				int32 Sum = 0;
				if (const TArray<FString>* Ms = GroupMembers.Find(A.Name)) { for (const FString& M : *Ms) { const int32* N = Inventory.Find(M); Sum += N ? *N : 0; } }
				return Sum >= A.Count;
			}
			case EUWLogicAstKind::CanReachRegion: return Regions.Contains(A.Name);
			case EUWLogicAstKind::CanReachLocation:
			{
				const FUWLogicLocationDef* L = P.Locations.FindByPredicate([&](const FUWLogicLocationDef& X) { return X.Name == A.Name; });
				return L && Regions.Contains(L->Region) && const_cast<FNaiveOracle*>(this)->EvalRule(L->Rule);
			}
			case EUWLogicAstKind::Not: return !Eval(A.Children[0]);
			case EUWLogicAstKind::And: for (const FUWLogicAst& C : A.Children) { if (!Eval(C)) { return false; } } return true;
			case EUWLogicAstKind::Or: for (const FUWLogicAst& C : A.Children) { if (Eval(C)) { return true; } } return false;
			}
			return false;
		}

		bool EvalRule(const FString& Rule) { return Eval(Parsed(Rule)); }

		void Run()
		{
			Regions.Add(P.StartRegion);
			for (bool bChanged = true; bChanged;)
			{
				bChanged = false;
				for (const FUWLogicEntranceDef& E : P.Entrances)
				{
					if (Regions.Contains(E.From) && !Regions.Contains(E.To) && EvalRule(E.Rule)) { Regions.Add(E.To); bChanged = true; }
				}
				for (const FUWLogicLocationDef& L : P.Locations)
				{
					if (!Checked.Contains(L.Name) && Regions.Contains(L.Region) && EvalRule(L.Rule))
					{
						Checked.Add(L.Name);
						if (!L.Item.IsEmpty() && (L.ItemPlayer.IsEmpty() || L.ItemPlayer == P.Name)) { Inventory.FindOrAdd(L.Item) += 1; }
						bChanged = true;
					}
				}
			}
		}
	};
}

#endif
