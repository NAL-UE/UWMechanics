// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "Modules/ModuleManager.h"

/** Lock-on targeting: target acquisition, switching, camera/rotation assist. */
class FUWTargetingModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
