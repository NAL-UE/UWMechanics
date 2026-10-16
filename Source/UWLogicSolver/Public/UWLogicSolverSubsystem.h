// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "UWLogicTypes.h"
#include "UWLogicSolverSubsystem.generated.h"

class FUWLogicLuaExtension;

/**
 * Blueprint and Lua face of the randomizer logic solver. The solver itself is stateless; this
 * subsystem exists so Blueprints have a context object to call through and so uw.logic is registered
 * for as long as a game is running.
 */
UCLASS()
class UWLOGICSOLVER_API UUWLogicSolverSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Reachability report of a world as it stands (placed items count, the unplaced pool does not). */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|LogicSolver")
	FUWLogicValidationReport ValidateWorld(const FUWLogicWorldDef& World) const;

	/** Shuffle entrances (if enabled) and place every pool item so that each goal is reachable. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|LogicSolver")
	FUWLogicGenerateResult GenerateWorld(const FUWLogicWorldDef& World, int32 Seed) const;

	/** Minimal winning route as spheres; false when the world is not beatable. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|LogicSolver")
	bool PlaythroughWorld(const FUWLogicWorldDef& World, TArray<FUWLogicSphere>& OutSpheres, FString& OutError) const;

	/** Returns false with OutJson = the error message when the input JSON is malformed. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|LogicSolver")
	bool ValidateJson(const FString& WorldJson, FString& OutJson) const;

	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|LogicSolver")
	bool GenerateJson(const FString& WorldJson, int32 Seed, FString& OutJson) const;

	/** Accepts a world, or a GenerateJson result. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|LogicSolver")
	bool PlaythroughJson(const FString& Json, FString& OutJson) const;

	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|LogicSolver")
	bool WorldFromJson(const FString& Json, FUWLogicWorldDef& OutWorld, FString& OutError) const;

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|LogicSolver")
	FString WorldToJson(const FUWLogicWorldDef& World) const;

	/** Syntax check; OutCanonical is the fully parenthesised rule, OutError "column N: message". */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|LogicSolver")
	bool CheckRule(const FString& Rule, FString& OutCanonical, FString& OutError) const;

private:
	TSharedPtr<FUWLogicLuaExtension> LuaExtension;
};
