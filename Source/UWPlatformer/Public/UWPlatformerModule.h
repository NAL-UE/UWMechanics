// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "Modules/ModuleManager.h"

/** Platformer movement feel: coyote time, jump buffer, wall kick, ledge grab, multi-jump. */
class FUWPlatformerModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
