// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "Modules/ModuleManager.h"

/** Time cycles and NPC daily schedules, looping multi-day cycles with persistent flags. */
class FUWSchedulesModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
