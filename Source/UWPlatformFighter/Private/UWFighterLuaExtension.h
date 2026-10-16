// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/IUWLuaExtension.h"

class UUWFighterMatchSubsystem;
class UUWFighterComponent;
class UWorld;

/**
 * `uw.fighter.*` — lets an AI Editor session or a mod read and drive platform-fighter combat.
 * Actors are addressed by the names uw.spawn / uw.find_actor return.
 */
class FUWFighterLuaExtension : public IUWLuaExtension
{
public:
	virtual FString GetTableName() const override { return TEXT("fighter"); }
	virtual TArray<FString> GetFunctionNames() const override;
	virtual bool CallFunction(const FString& FunctionName, const TArray<FString>& Args, FString& OutResult) const override;
	virtual TArray<FString> GetApiReferenceLines() const override;

	/** The most recently created live match subsystem (the world scripts are running in). */
	static UUWFighterMatchSubsystem* ResolveSubsystem();

	/** Finds an actor by object name (or, in the editor, by label) and returns its fighter. */
	static UUWFighterComponent* FindFighter(UWorld* World, const FString& ActorName, FString& OutError);
};
