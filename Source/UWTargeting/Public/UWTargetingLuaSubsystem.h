// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "UWTargetingLuaSubsystem.generated.h"

class FUWTargetingLuaExtension;

/**
 * Owns the uw.targeting Lua table for the lifetime of a game instance. Registration is
 * process-wide and refuses duplicate table names, so a second simultaneous game instance
 * (multi-client PIE) logs a warning and Lua keeps reaching the first instance's world.
 */
UCLASS()
class UWTARGETING_API UUWTargetingLuaSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	bool IsLuaExtensionRegistered() const;

private:
	TSharedPtr<FUWTargetingLuaExtension> LuaExtension;
};
