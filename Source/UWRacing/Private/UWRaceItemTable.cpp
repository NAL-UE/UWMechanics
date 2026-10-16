// Copyright NALWorlds Team. All Rights Reserved.

#include "UWRaceItemTable.h"

#include "UWRacingTags.h"

int32 UUWRaceItemTable::GetBandForPosition(int32 Position, int32 NumRacers) const
{
	const int32 Bands = FMath::Max(NumBands, 1);
	if (NumRacers <= 1)
	{
		return 0;
	}
	const float Normalised = FMath::Clamp(static_cast<float>(Position - 1) / static_cast<float>(NumRacers - 1), 0.0f, 1.0f);
	return FMath::Clamp(FMath::FloorToInt(Normalised * Bands), 0, Bands - 1);
}

float UUWRaceItemTable::GetWeight(const FUWRaceItemEntry& Entry, int32 Band) const
{
	return Entry.Item.IsValid() && Entry.WeightsByBand.IsValidIndex(Band) ? FMath::Max(Entry.WeightsByBand[Band], 0.0f) : 0.0f;
}

TArray<float> UUWRaceItemTable::GetProbabilities(int32 Position, int32 NumRacers) const
{
	const int32 Band = GetBandForPosition(Position, NumRacers);
	TArray<float> Result;
	Result.Reserve(Entries.Num());
	float Total = 0.0f;
	for (const FUWRaceItemEntry& Entry : Entries)
	{
		const float W = GetWeight(Entry, Band);
		Result.Add(W);
		Total += W;
	}
	if (Total > 0.0f)
	{
		for (float& P : Result)
		{
			P /= Total;
		}
	}
	return Result;
}

FGameplayTag UUWRaceItemTable::RollItem(int32 Position, int32 NumRacers, FRandomStream& Stream, int32& OutUses) const
{
	OutUses = 0;
	const int32 Band = GetBandForPosition(Position, NumRacers);
	float Total = 0.0f;
	for (const FUWRaceItemEntry& Entry : Entries)
	{
		Total += GetWeight(Entry, Band);
	}
	if (Total <= 0.0f)
	{
		return FGameplayTag();
	}

	// Always draw exactly one number per roll, so the stream stays in step across machines
	// regardless of which item comes out.
	const float Pick = Stream.GetFraction() * Total;
	float Cumulative = 0.0f;
	const FUWRaceItemEntry* Last = nullptr;
	for (const FUWRaceItemEntry& Entry : Entries)
	{
		const float W = GetWeight(Entry, Band);
		if (W <= 0.0f)
		{
			continue;
		}
		Last = &Entry;
		Cumulative += W;
		if (Pick < Cumulative)
		{
			OutUses = FMath::Max(Entry.Uses, 1);
			return Entry.Item;
		}
	}
	// Float round-off can leave Pick a hair above the final cumulative sum.
	OutUses = FMath::Max(Last->Uses, 1);
	return Last->Item;
}

FGameplayTag UUWRaceItemTable::K2_RollItem(int32 Position, int32 NumRacers, FRandomStream& Stream, int32& OutUses) const
{
	return RollItem(Position, NumRacers, Stream, OutUses);
}

int32 UUWRaceItemTable::GetUsesFor(FGameplayTag Item) const
{
	const FUWRaceItemEntry* Found = Entries.FindByPredicate([&](const FUWRaceItemEntry& E) { return E.Item == Item; });
	return Found ? FMath::Max(Found->Uses, 1) : 1;
}

void UUWRaceItemTable::PopulateDefaults()
{
	NumBands = 4;
	Entries.Reset();

	auto Add = [this](const FGameplayTag& Tag, int32 Uses, std::initializer_list<float> Weights)
	{
		FUWRaceItemEntry& E = Entries.AddDefaulted_GetRef();
		E.Item = Tag;
		E.Uses = Uses;
		E.WeightsByBand = TArray<float>(Weights);
	};

	// Bands: front, upper middle, lower middle, back. Each band sums to 100 so the numbers
	// read as percentages.
	Add(UWRacingTags::Item_Banana, 1,      {40.0f, 25.0f, 10.0f,  2.0f});
	Add(UWRacingTags::Item_Shield, 1,      {35.0f, 25.0f, 15.0f,  5.0f});
	Add(UWRacingTags::Item_Boost, 1,       {20.0f, 30.0f, 25.0f, 15.0f});
	Add(UWRacingTags::Item_Seeker, 1,      { 0.0f, 15.0f, 20.0f, 18.0f});
	Add(UWRacingTags::Item_TripleBoost, 3, { 5.0f,  5.0f, 25.0f, 35.0f});
	Add(UWRacingTags::Item_Storm, 1,       { 0.0f,  0.0f,  5.0f, 25.0f});
}

UUWRaceItemTable* UUWRaceItemTable::CreateDefaultTable(UObject* Outer)
{
	UUWRaceItemTable* Table = NewObject<UUWRaceItemTable>(Outer ? Outer : GetTransientPackage());
	Table->PopulateDefaults();
	return Table;
}
