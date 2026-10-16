// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "UWPlatformerSubsystem.generated.h"

class FUWPlatformerLuaExtension;

/**
 * Owns the uw.platformer Lua surface for the AI Editor and mods. Registered per game instance
 * because the functions resolve actors in that instance's world.
 */
UCLASS()
class UWPLATFORMER_API UUWPlatformerSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

private:
	TSharedPtr<FUWPlatformerLuaExtension> LuaExtension;
};
