// Copyright NALWorlds Team. All Rights Reserved.

#include "UWProcessorSubsystem.h"

#include "Core/UWLuaExtensionRegistry.h"
#include "UWProcAssembler.h"
#include "UWProcLuaExtension.h"

void UUWProcessorSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	LuaExtension = MakeShared<FUWProcLuaExtension>();
	// Multi-client PIE: the first game instance owns the table, the registry refuses the rest.
	// The extension resolves the authority world itself, so one owner serves all.
	if (!FUWLuaExtensionRegistry::Register(LuaExtension.Get()))
	{
		LuaExtension.Reset();
	}
}

void UUWProcessorSubsystem::Deinitialize()
{
	if (LuaExtension.IsValid())
	{
		FUWLuaExtensionRegistry::Unregister(LuaExtension.Get());
		LuaExtension.Reset();
	}
	Super::Deinitialize();
}

bool UUWProcessorSubsystem::CheckProgram(const FString& Source, int32& OutInstructionCount, FString& OutError) const
{
	FUWProcProgram Program;
	OutError = FUWProcAssembler::AssembleWithMessage(Source, Program);
	OutInstructionCount = Program.Code.Num();
	return OutError.IsEmpty();
}
