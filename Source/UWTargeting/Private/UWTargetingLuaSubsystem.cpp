// Copyright NALWorlds Team. All Rights Reserved.

#include "UWTargetingLuaSubsystem.h"
#include "UWTargetingLuaExtension.h"
#include "UWTargetingLog.h"

#include "Core/UWLuaExtensionRegistry.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

void UUWTargetingLuaSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	TWeakObjectPtr<UUWTargetingLuaSubsystem> WeakThis(this);
	LuaExtension = MakeShared<FUWTargetingLuaExtension>([WeakThis]() -> UWorld*
	{
		const UUWTargetingLuaSubsystem* Self = WeakThis.Get();
		const UGameInstance* Instance = Self ? Self->GetGameInstance() : nullptr;
		return Instance ? Instance->GetWorld() : nullptr;
	});

	if (!FUWLuaExtensionRegistry::Register(LuaExtension.Get()))
	{
		UE_LOG(LogUWTargeting, Warning, TEXT("uw.targeting is already registered by another game instance; this one has no Lua table."));
		LuaExtension.Reset();
	}
}

void UUWTargetingLuaSubsystem::Deinitialize()
{
	if (LuaExtension.IsValid())
	{
		FUWLuaExtensionRegistry::Unregister(LuaExtension.Get());
		LuaExtension.Reset();
	}
	Super::Deinitialize();
}

bool UUWTargetingLuaSubsystem::IsLuaExtensionRegistered() const
{
	return LuaExtension.IsValid() && FUWLuaExtensionRegistry::Contains(LuaExtension.Get());
}
