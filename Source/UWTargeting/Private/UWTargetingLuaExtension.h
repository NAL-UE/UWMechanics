// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/IUWLuaExtension.h"

class AActor;
class UUWLockOnComponent;
class UWorld;

/**
 * uw.targeting.* — lock-on control for the AI Editor and mods.
 *
 * Actors are resolved like every other uw.* function (UUWAgentTarget::FindActorById: exact
 * name, label, PrimitiveID, then substring). The optional locker argument names the actor
 * carrying the UUWLockOnComponent (pawn or controller); omitted, it is the first local
 * player's pawn, or — in a world without players — the first lock-on component found.
 */
class UWTARGETING_API FUWTargetingLuaExtension : public IUWLuaExtension
{
public:
	explicit FUWTargetingLuaExtension(TFunction<UWorld*()> InWorldProvider);

	virtual FString GetTableName() const override;
	virtual TArray<FString> GetFunctionNames() const override;
	virtual bool CallFunction(const FString& FunctionName, const TArray<FString>& Args, FString& OutResult) const override;
	virtual TArray<FString> GetApiReferenceLines() const override;

	/** Resolution helpers, public for tests. */
	static UUWLockOnComponent* FindLockOn(UWorld* World, const FString& LockerId);
	static AActor* FindActor(UWorld* World, const FString& ActorId);

private:
	TFunction<UWorld*()> WorldProvider;
};
