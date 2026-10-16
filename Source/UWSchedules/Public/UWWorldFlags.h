// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UWWorldFlags.generated.h"

/** How long a world flag lives. */
UENUM(BlueprintType)
enum class EUWFlagScope : uint8
{
	/** Wiped when the loop resets: who you met, which door you opened this time round. */
	Cycle,
	/** Survives the loop: songs learned, masks owned, the things the player keeps. */
	Permanent
};

/** Comparison used by FUWFlagCondition. */
UENUM(BlueprintType)
enum class EUWFlagCompare : uint8
{
	/** Value != 0. A missing flag reads 0. */
	IsSet,
	/** Value == 0. */
	IsNotSet,
	Equal,
	NotEqual,
	Greater,
	GreaterOrEqual,
	Less,
	LessOrEqual
};

USTRUCT(BlueprintType)
struct UWSCHEDULES_API FUWWorldFlagValue
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules")
	int32 Value = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules")
	EUWFlagScope Scope = EUWFlagScope::Cycle;
};

/** One named flag with its value, the flattened form used by saves and replication. */
USTRUCT(BlueprintType)
struct UWSCHEDULES_API FUWWorldFlagRecord
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules")
	FName Name;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules")
	int32 Value = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules")
	EUWFlagScope Scope = EUWFlagScope::Cycle;

	bool operator==(const FUWWorldFlagRecord& Other) const
	{
		return Name == Other.Name && Value == Other.Value && Scope == Other.Scope;
	}
};

/** A single test against a flag, used by schedule entries and timed events. */
USTRUCT(BlueprintType)
struct UWSCHEDULES_API FUWFlagCondition
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules")
	FName Flag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules")
	EUWFlagCompare Compare = EUWFlagCompare::IsSet;

	/** Right-hand side for the numeric comparisons; ignored by IsSet / IsNotSet. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules")
	int32 Value = 0;
};

/**
 * The world's memory: named int flags (a bool is 0/1), each Cycle- or Permanent-scoped.
 *
 * Plain data so the evaluator and tests can use it without a world; the subsystem owns the
 * live instance and forwards OnChanged to Blueprint. A missing flag reads as 0, which is what
 * lets a schedule say "forbidden: MetTheCarpenter" before anyone has ever set it.
 */
USTRUCT(BlueprintType)
struct UWSCHEDULES_API FUWWorldFlags
{
	GENERATED_BODY()

	DECLARE_MULTICAST_DELEGATE_FourParams(FOnFlagChanged, FName /*Flag*/, int32 /*OldValue*/, int32 /*NewValue*/, EUWFlagScope /*Scope*/);

	/** Fired only when a value actually changes (setting 1 over 1 is silent). Not copied
	 *  meaningfully - bind on the instance you keep. */
	FOnFlagChanged OnChanged;

	/** Set an int flag. A flag that already exists takes the new scope as well. */
	void SetInt(FName Flag, int32 Value, EUWFlagScope Scope);
	void SetBool(FName Flag, bool bValue, EUWFlagScope Scope) { SetInt(Flag, bValue ? 1 : 0, Scope); }
	/** Adds Delta (creating the flag at 0) and returns the new value. */
	int32 AddInt(FName Flag, int32 Delta, EUWFlagScope Scope);

	int32 GetInt(FName Flag) const;
	bool GetBool(FName Flag) const { return GetInt(Flag) != 0; }
	bool Has(FName Flag) const { return Values.Contains(Flag); }
	bool GetScope(FName Flag, EUWFlagScope& OutScope) const;

	/** Remove one flag; reads 0 afterwards. Returns whether it existed. */
	bool Clear(FName Flag);

	/** Remove every flag of a scope (the loop reset removes Cycle). Returns how many. */
	int32 ResetScope(EUWFlagScope Scope);

	/** Remove everything without firing change events (used when loading a save). */
	void ClearAllSilently() { Values.Reset(); }

	bool Evaluate(const FUWFlagCondition& Condition) const;

	/** All conditions hold: every Required flag set, every Forbidden flag unset, every
	 *  Condition true. Empty lists impose nothing. */
	bool EvaluateAll(const TArray<FName>& Required, const TArray<FName>& Forbidden,
	                 const TArray<FUWFlagCondition>& Conditions) const;

	/** Sorted by name, so two stores with the same content flatten identically (saves diff
	 *  cleanly; replication can compare arrays). */
	TArray<FUWWorldFlagRecord> ToRecords() const;

	/** Replace the content with Records. Fires OnChanged for every value that differs from
	 *  what was there before, including flags that disappear. */
	void ApplyRecords(const TArray<FUWWorldFlagRecord>& Records);

	int32 Num() const { return Values.Num(); }

private:
	UPROPERTY()
	TMap<FName, FUWWorldFlagValue> Values;
};
