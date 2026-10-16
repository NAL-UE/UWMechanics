// Copyright NALWorlds Team. All Rights Reserved.

#include "UWPlatformerSubsystem.h"

#include "Core/UWLuaExtensionRegistry.h"
#include "Engine/GameInstance.h"
#include "UWPlatformerLog.h"
#include "UWPlatformerLuaExtension.h"

void UUWPlatformerSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	TWeakObjectPtr<UUWPlatformerSubsystem> WeakThis(this);
	LuaExtension = MakeShared<FUWPlatformerLuaExtension>([WeakThis]() -> UWorld*
	{
		const UUWPlatformerSubsystem* Self = WeakThis.Get();
		const UGameInstance* Instance = Self ? Self->GetGameInstance() : nullptr;
		return Instance ? Instance->GetWorld() : nullptr;
	});
	if (!FUWLuaExtensionRegistry::Register(LuaExtension.Get()))
	{
		// A second game instance (multi-client PIE) finds the table taken; the first one keeps it.
		UE_LOG(LogUWPlatformer, Log, TEXT("uw.platformer is already registered by another game instance."));
		LuaExtension.Reset();
	}
}

void UUWPlatformerSubsystem::Deinitialize()
{
	if (LuaExtension.IsValid())
	{
		FUWLuaExtensionRegistry::Unregister(LuaExtension.Get());
		LuaExtension.Reset();
	}
	Super::Deinitialize();
}
