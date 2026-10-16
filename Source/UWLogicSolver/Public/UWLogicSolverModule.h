// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "Modules/ModuleManager.h"

/** Reachability logic + assumed-fill item placement (randomizer engine), multiworld. */
class FUWLogicSolverModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
