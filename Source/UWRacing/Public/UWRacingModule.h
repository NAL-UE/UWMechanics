// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "Modules/ModuleManager.h"

UWRACING_API DECLARE_LOG_CATEGORY_EXTERN(LogUWRacing, Log, All);

/** Racing layer: checkpoints/laps/positions, position-based items, catch-up, ghosts, AI racers. */
class FUWRacingModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
