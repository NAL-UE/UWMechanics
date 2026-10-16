// Copyright NALWorlds Team. All Rights Reserved.
// Adapted from OoT-Randomizer Entrance.py (MIT, OoTRandomizer) — see
// ThirdPartyLicenses/OoT-Randomizer-MIT.txt

#include "UWLogicEntranceShuffle.h"
#include "UWLogicModel.h"
#include "UWLogicState.h"

namespace UWLogicEntranceShufflePrivate
{
	struct FPair
	{
		int32 Forward;
		int32 Back;
	};

	static FString EntranceName(const FUWLogicEntranceDef& E)
	{
		const FString N = E.Name.TrimStartAndEnd();
		return N.IsEmpty() ? FString::Printf(TEXT("%s -> %s"), *E.From.TrimStartAndEnd(), *E.To.TrimStartAndEnd()) : N;
	}
}

bool FUWLogicEntranceShuffle::IsLayoutValid(const FUWLogicWorldDef& World, FString& OutReason)
{
	FUWLogicModel Model;
	TArray<FString> Errors, Warnings;
	if (!Model.Compile(World, Errors, Warnings))
	{
		OutReason = FString::Join(Errors, TEXT("; "));
		return false;
	}
	// Every item owned: what the fill will assume at its most generous. Events still have to be earned.
	FUWLogicState State(Model);
	for (int32 I = 0; I < Model.Instances.Num(); ++I)
	{
		if (!Model.Players[Model.Instances[I].Player].Items[Model.Instances[I].Id].bEvent)
		{
			State.Collect(I);
		}
	}
	State.Sweep();
	for (int32 P = 0; P < Model.Players.Num(); ++P)
	{
		if (Model.Players[P].Accessibility == EUWLogicAccessibility::Full)
		{
			for (int32 L : Model.Players[P].Locations)
			{
				if (!State.CanReachLocation(L))
				{
					OutReason = FString::Printf(TEXT("location '%s' unreachable"), *Model.LocationLabel(L));
					return false;
				}
			}
		}
		if (!State.HasBeaten(P))
		{
			OutReason = FString::Printf(TEXT("goal of '%s' unreachable"), *Model.Players[P].Name);
			return false;
		}
	}
	return true;
}

bool FUWLogicEntranceShuffle::Shuffle(FUWLogicWorldDef& InOutWorld, FRandomStream& Rng, int32 MaxTries,
                                      TArray<FUWLogicEntranceAssignment>& OutAssignments, FString& OutError)
{
	using namespace UWLogicEntranceShufflePrivate;

	// Collect pairs per player and group once; the permutation is what gets re-rolled.
	struct FGroup
	{
		int32 Player;
		FString Name;
		TArray<FPair> Pairs;
	};
	TArray<FGroup> Groups;
	for (int32 P = 0; P < InOutWorld.Players.Num(); ++P)
	{
		const TArray<FUWLogicEntranceDef>& Es = InOutWorld.Players[P].Entrances;
		TMap<FString, int32> ByName;
		for (int32 I = 0; I < Es.Num(); ++I) { ByName.Add(EntranceName(Es[I]), I); }
		TSet<int32> Used;
		for (int32 I = 0; I < Es.Num(); ++I)
		{
			const FString Group = Es[I].ShuffleGroup.TrimStartAndEnd();
			if (Group.IsEmpty() || Used.Contains(I)) { continue; }
			const int32* Back = ByName.Find(Es[I].Reverse.TrimStartAndEnd());
			if (!Back || *Back == I || Used.Contains(*Back))
			{
				OutError = FString::Printf(TEXT("Player %d: shuffled entrance '%s' needs a 'reverse' naming its way back"), P + 1, *EntranceName(Es[I]));
				return false;
			}
			if (!Es[*Back].ShuffleGroup.TrimStartAndEnd().Equals(Group, ESearchCase::IgnoreCase))
			{
				OutError = FString::Printf(TEXT("Player %d: entrance '%s' and its reverse '%s' are in different shuffle groups"),
					P + 1, *EntranceName(Es[I]), *EntranceName(Es[*Back]));
				return false;
			}
			Used.Add(I);
			Used.Add(*Back);
			FGroup* G = Groups.FindByPredicate([&](const FGroup& X) { return X.Player == P && X.Name.Equals(Group, ESearchCase::IgnoreCase); });
			if (!G)
			{
				G = &Groups.AddDefaulted_GetRef();
				G->Player = P;
				G->Name = Group;
			}
			G->Pairs.Add({ I, *Back });
		}
	}

	const FUWLogicWorldDef Original = InOutWorld;
	FString LastReason;
	for (int32 Try = 0; Try < FMath::Max(1, MaxTries); ++Try)
	{
		FUWLogicWorldDef Work = Original;
		// Names must survive the rewiring: an unnamed entrance is named after its target, and 'reverse'
		// fields refer to those names.
		for (int32 P = 0; P < Work.Players.Num(); ++P)
		{
			for (int32 I = 0; I < Work.Players[P].Entrances.Num(); ++I)
			{
				Work.Players[P].Entrances[I].Name = EntranceName(Original.Players[P].Entrances[I]);
			}
		}
		for (const FGroup& G : Groups)
		{
			const int32 N = G.Pairs.Num();
			if (N < 2) { continue; }
			TArray<FUWLogicEntranceDef>& Es = Work.Players[G.Player].Entrances;
			const TArray<FUWLogicEntranceDef>& Orig = Original.Players[G.Player].Entrances;

			// A door leading straight back into the room it is in is legal but useless; re-roll a few
			// times to avoid it, then let validation decide.
			TArray<int32> Perm;
			for (int32 Roll = 0; Roll < 32; ++Roll)
			{
				Perm.Reset();
				for (int32 K = 0; K < N; ++K) { Perm.Add(K); }
				for (int32 K = N - 1; K > 0; --K) { Perm.Swap(K, Rng.RandRange(0, K)); }
				bool bSelfLoop = false;
				for (int32 K = 0; K < N && !bSelfLoop; ++K)
				{
					bSelfLoop = Orig[G.Pairs[K].Forward].From.TrimStartAndEnd().Equals(
						Orig[G.Pairs[Perm[K]].Forward].To.TrimStartAndEnd(), ESearchCase::IgnoreCase);
				}
				if (!bSelfLoop) { break; }
			}
			for (int32 K = 0; K < N; ++K)
			{
				const FPair& Mine = G.Pairs[K];
				const FPair& Target = G.Pairs[Perm[K]];
				Es[Mine.Forward].To = Orig[Target.Forward].To;
				Es[Target.Back].To = Orig[Mine.Forward].From;
			}
		}

		if (IsLayoutValid(Work, LastReason))
		{
			OutAssignments.Reset();
			for (const FGroup& G : Groups)
			{
				for (const FPair& Pair : G.Pairs)
				{
					for (int32 Idx : { Pair.Forward, Pair.Back })
					{
						const FUWLogicEntranceDef& E = Work.Players[G.Player].Entrances[Idx];
						FUWLogicEntranceAssignment A;
						A.Player = Work.Players[G.Player].Name;
						A.Entrance = EntranceName(Original.Players[G.Player].Entrances[Idx]);
						A.From = E.From;
						A.To = E.To;
						OutAssignments.Add(A);
					}
				}
			}
			InOutWorld = MoveTemp(Work);
			return true;
		}
	}
	OutError = FString::Printf(TEXT("no valid entrance layout in %d tries (last: %s)"), MaxTries, *LastReason);
	return false;
}
