// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "Modules/ModuleManager.h"

UWPLATFORMFIGHTER_API DECLARE_LOG_CATEGORY_EXTERN(LogUWPlatformFighter, Log, All);

/** Platform-fighter combat: percent damage, knockback scaling, hitstun, hitlag, DI. */
class FUWPlatformFighterModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
