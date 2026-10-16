// Copyright NALWorlds Team. All Rights Reserved.

#include "UWLogicSolverSubsystem.h"
#include "Core/UWLuaExtensionRegistry.h"
#include "UWLogicLuaExtension.h"
#include "UWLogicSolver.h"

void UUWLogicSolverSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	LuaExtension = MakeShared<FUWLogicLuaExtension>();
	// With several game instances (multi-client PIE) the first one owns the table; the registry refuses
	// the rest with a warning. The extension is stateless, so whichever instance owns it serves all.
	if (!FUWLuaExtensionRegistry::Register(LuaExtension.Get()))
	{
		LuaExtension.Reset();
	}
}

void UUWLogicSolverSubsystem::Deinitialize()
{
	if (LuaExtension.IsValid())
	{
		FUWLuaExtensionRegistry::Unregister(LuaExtension.Get());
		LuaExtension.Reset();
	}
	Super::Deinitialize();
}

FUWLogicValidationReport UUWLogicSolverSubsystem::ValidateWorld(const FUWLogicWorldDef& World) const
{
	return FUWLogicSolver::Validate(World);
}

FUWLogicGenerateResult UUWLogicSolverSubsystem::GenerateWorld(const FUWLogicWorldDef& World, int32 Seed) const
{
	return FUWLogicSolver::Generate(World, Seed);
}

bool UUWLogicSolverSubsystem::PlaythroughWorld(const FUWLogicWorldDef& World, TArray<FUWLogicSphere>& OutSpheres, FString& OutError) const
{
	return FUWLogicSolver::Playthrough(World, OutSpheres, OutError);
}

bool UUWLogicSolverSubsystem::ValidateJson(const FString& WorldJson, FString& OutJson) const
{
	return FUWLogicSolver::ValidateJson(WorldJson, OutJson);
}

bool UUWLogicSolverSubsystem::GenerateJson(const FString& WorldJson, int32 Seed, FString& OutJson) const
{
	return FUWLogicSolver::GenerateJson(WorldJson, Seed, OutJson);
}

bool UUWLogicSolverSubsystem::PlaythroughJson(const FString& Json, FString& OutJson) const
{
	return FUWLogicSolver::PlaythroughJson(Json, OutJson);
}

bool UUWLogicSolverSubsystem::WorldFromJson(const FString& Json, FUWLogicWorldDef& OutWorld, FString& OutError) const
{
	return FUWLogicSolver::WorldFromJson(Json, OutWorld, OutError);
}

FString UUWLogicSolverSubsystem::WorldToJson(const FUWLogicWorldDef& World) const
{
	return FUWLogicSolver::WorldToJson(World);
}

bool UUWLogicSolverSubsystem::CheckRule(const FString& Rule, FString& OutCanonical, FString& OutError) const
{
	return FUWLogicSolver::CheckRule(Rule, OutCanonical, OutError);
}
