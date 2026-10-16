// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/IUWLuaExtension.h"
#include "UObject/WeakObjectPtr.h"

class UUWScheduleSubsystem;

/**
 * uw.schedule.* - the clock, flags and NPC activities for the AI Editor and mods.
 *
 * The registered instance has no fixed subsystem: Lua states are created by code that knows
 * nothing about worlds, so each call resolves the running game world (server/standalone
 * preferred over a client in multi-client PIE). Tests construct one bound to their own world.
 */
class UWSCHEDULES_API FUWScheduleLuaExtension : public IUWLuaExtension
{
public:
	explicit FUWScheduleLuaExtension(UUWScheduleSubsystem* InBoundSubsystem = nullptr);

	virtual FString GetTableName() const override;
	virtual TArray<FString> GetFunctionNames() const override;
	virtual bool CallFunction(const FString& FunctionName, const TArray<FString>& Args, FString& OutResult) const override;
	virtual TArray<FString> GetApiReferenceLines() const override;

private:
	UUWScheduleSubsystem* ResolveSubsystem() const;

	TWeakObjectPtr<UUWScheduleSubsystem> BoundSubsystem;
};

namespace UWScheduleLua
{
	/** Reference-counted registration of the process-wide extension: the first schedule
	 *  subsystem to initialize registers it, the last to deinitialize removes it. */
	void AddRef();
	void Release();
}
