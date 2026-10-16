// Copyright NALWorlds Team. All Rights Reserved.

#include "UWWorldFlags.h"

void FUWWorldFlags::SetInt(FName Flag, int32 Value, EUWFlagScope Scope)
{
	if (Flag.IsNone())
	{
		return;
	}
	FUWWorldFlagValue* Existing = Values.Find(Flag);
	const int32 OldValue = Existing ? Existing->Value : 0;
	if (Existing)
	{
		Existing->Value = Value;
		Existing->Scope = Scope;
	}
	else
	{
		FUWWorldFlagValue& Added = Values.Add(Flag);
		Added.Value = Value;
		Added.Scope = Scope;
	}
	if (OldValue != Value)
	{
		OnChanged.Broadcast(Flag, OldValue, Value, Scope);
	}
}

int32 FUWWorldFlags::AddInt(FName Flag, int32 Delta, EUWFlagScope Scope)
{
	const int32 NewValue = GetInt(Flag) + Delta;
	SetInt(Flag, NewValue, Scope);
	return NewValue;
}

int32 FUWWorldFlags::GetInt(FName Flag) const
{
	const FUWWorldFlagValue* Found = Values.Find(Flag);
	return Found ? Found->Value : 0;
}

bool FUWWorldFlags::GetScope(FName Flag, EUWFlagScope& OutScope) const
{
	if (const FUWWorldFlagValue* Found = Values.Find(Flag))
	{
		OutScope = Found->Scope;
		return true;
	}
	return false;
}

bool FUWWorldFlags::Clear(FName Flag)
{
	FUWWorldFlagValue Removed;
	if (!Values.RemoveAndCopyValue(Flag, Removed))
	{
		return false;
	}
	if (Removed.Value != 0)
	{
		OnChanged.Broadcast(Flag, Removed.Value, 0, Removed.Scope);
	}
	return true;
}

int32 FUWWorldFlags::ResetScope(EUWFlagScope Scope)
{
	// Collect first: listeners may read the store while being notified, and they should see
	// it already reset, not half-way through.
	TArray<TPair<FName, int32>> Removed;
	for (auto It = Values.CreateIterator(); It; ++It)
	{
		if (It->Value.Scope == Scope)
		{
			Removed.Emplace(It->Key, It->Value.Value);
			It.RemoveCurrent();
		}
	}
	for (const TPair<FName, int32>& Entry : Removed)
	{
		if (Entry.Value != 0)
		{
			OnChanged.Broadcast(Entry.Key, Entry.Value, 0, Scope);
		}
	}
	return Removed.Num();
}

bool FUWWorldFlags::Evaluate(const FUWFlagCondition& Condition) const
{
	const int32 V = GetInt(Condition.Flag);
	switch (Condition.Compare)
	{
	case EUWFlagCompare::IsSet:          return V != 0;
	case EUWFlagCompare::IsNotSet:       return V == 0;
	case EUWFlagCompare::Equal:          return V == Condition.Value;
	case EUWFlagCompare::NotEqual:       return V != Condition.Value;
	case EUWFlagCompare::Greater:        return V > Condition.Value;
	case EUWFlagCompare::GreaterOrEqual: return V >= Condition.Value;
	case EUWFlagCompare::Less:           return V < Condition.Value;
	case EUWFlagCompare::LessOrEqual:    return V <= Condition.Value;
	default:                             return false;
	}
}

bool FUWWorldFlags::EvaluateAll(const TArray<FName>& Required, const TArray<FName>& Forbidden,
                                const TArray<FUWFlagCondition>& Conditions) const
{
	for (const FName& Flag : Required)
	{
		if (GetInt(Flag) == 0)
		{
			return false;
		}
	}
	for (const FName& Flag : Forbidden)
	{
		if (GetInt(Flag) != 0)
		{
			return false;
		}
	}
	for (const FUWFlagCondition& Condition : Conditions)
	{
		if (!Evaluate(Condition))
		{
			return false;
		}
	}
	return true;
}

TArray<FUWWorldFlagRecord> FUWWorldFlags::ToRecords() const
{
	TArray<FUWWorldFlagRecord> Records;
	Records.Reserve(Values.Num());
	for (const TPair<FName, FUWWorldFlagValue>& Pair : Values)
	{
		FUWWorldFlagRecord& Record = Records.AddDefaulted_GetRef();
		Record.Name = Pair.Key;
		Record.Value = Pair.Value.Value;
		Record.Scope = Pair.Value.Scope;
	}
	Records.Sort([](const FUWWorldFlagRecord& A, const FUWWorldFlagRecord& B)
	{
		return A.Name.LexicalLess(B.Name);
	});
	return Records;
}

void FUWWorldFlags::ApplyRecords(const TArray<FUWWorldFlagRecord>& Records)
{
	TMap<FName, FUWWorldFlagValue> Old = MoveTemp(Values);
	Values.Reset();
	for (const FUWWorldFlagRecord& Record : Records)
	{
		if (Record.Name.IsNone())
		{
			continue;
		}
		FUWWorldFlagValue& Added = Values.Add(Record.Name);
		Added.Value = Record.Value;
		Added.Scope = Record.Scope;
	}

	for (const TPair<FName, FUWWorldFlagValue>& Pair : Values)
	{
		const FUWWorldFlagValue* Before = Old.Find(Pair.Key);
		const int32 OldValue = Before ? Before->Value : 0;
		if (OldValue != Pair.Value.Value)
		{
			OnChanged.Broadcast(Pair.Key, OldValue, Pair.Value.Value, Pair.Value.Scope);
		}
	}
	for (const TPair<FName, FUWWorldFlagValue>& Pair : Old)
	{
		if (!Values.Contains(Pair.Key) && Pair.Value.Value != 0)
		{
			OnChanged.Broadcast(Pair.Key, Pair.Value.Value, 0, Pair.Value.Scope);
		}
	}
}
