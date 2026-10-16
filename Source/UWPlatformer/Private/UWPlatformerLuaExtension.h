// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/IUWLuaExtension.h"

class UWorld;

/**
 * uw.platformer.* - give any character platformer movement from a script.
 *
 *   uw.platformer.set_profile(actor, preset)      -> preset name (adds the component if missing)
 *   uw.platformer.get_state(actor)                -> JSON
 *   uw.platformer.set_param(actor, name, value)   -> the value now in effect
 *   uw.platformer.get_param(actor, name)          -> value
 *   uw.platformer.enable(actor, on)               -> "true"/"false"
 *   uw.platformer.list_presets()                  -> "Classic3D,Precision2D,Floaty"
 *   uw.platformer.list_params()                   -> comma-separated field names
 *
 * actor is an actor id/name/label; "" means the local player's pawn (UUWAgentTarget rules).
 */
class FUWPlatformerLuaExtension : public IUWLuaExtension
{
public:
	explicit FUWPlatformerLuaExtension(TFunction<UWorld*()> InWorldGetter);

	virtual FString GetTableName() const override;
	virtual TArray<FString> GetFunctionNames() const override;
	virtual bool CallFunction(const FString& FunctionName, const TArray<FString>& Args, FString& OutResult) const override;
	virtual TArray<FString> GetApiReferenceLines() const override;

private:
	TFunction<UWorld*()> WorldGetter;
};
