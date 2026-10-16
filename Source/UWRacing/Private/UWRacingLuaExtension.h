// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/IUWLuaExtension.h"
#include "UObject/WeakObjectPtr.h"

class AActor;
class UUWRaceSubsystem;
class UWorld;

/**
 * `uw.racing.*` - set up and run a race from a Lua script or the AI Editor.
 *
 * ── Why one extension for many subsystems ──
 *
 * The Lua registry is process-wide and refuses a second owner of a table name, but
 * UUWRaceSubsystem is per world: the editor can hold a PIE world and a test world at once.
 * So a single extension instance exists while at least one race subsystem is alive; each
 * subsystem adds itself on Initialize and removes itself on Deinitialize, and calls go to the
 * most recently created game/PIE world - the one a script running "now" is talking about.
 */
class UWRACING_API FUWRacingLuaExtension : public IUWLuaExtension
{
public:
	static void AddSubsystem(UUWRaceSubsystem* Subsystem);
	static void RemoveSubsystem(UUWRaceSubsystem* Subsystem);

	/** The live instance, or null when no race subsystem exists. */
	static FUWRacingLuaExtension* Get();

	// IUWLuaExtension
	virtual FString GetTableName() const override;
	virtual TArray<FString> GetFunctionNames() const override;
	virtual bool CallFunction(const FString& FunctionName, const TArray<FString>& Args, FString& OutResult) const override;
	virtual TArray<FString> GetApiReferenceLines() const override;

	UUWRaceSubsystem* ResolveSubsystem() const;

	/** Actor by object name (what uw.spawn returns), falling back to the editor label. */
	static AActor* FindActor(UWorld* World, const FString& NameOrLabel);

private:
	TArray<TWeakObjectPtr<UUWRaceSubsystem>> Subsystems;
};
