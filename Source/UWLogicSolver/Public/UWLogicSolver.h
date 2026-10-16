// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UWLogicTypes.h"

/**
 * One-call entry points over the solver, shared by the subsystem, the Lua extension and tests. Stateless
 * and thread-agnostic: every call compiles its own model.
 *
 * JSON format (keys case-insensitive, names case-insensitive):
 *
 *   { "players": [ {
 *       "name": "Link", "startRegion": "Field", "goal": "Triforce", "accessibility": "full|minimal",
 *       "regions":   ["Field", {"name": "Dungeon"}],                    -- optional
 *       "entrances": [{"name","from","to","rule","reverse","shuffleGroup"}],
 *       "locations": [{"name","region","rule","item","itemPlayer","event","type":"default|priority|excluded",
 *                      "allowedItems":[],"allowedGroups":[],"forbiddenGroups":[],"ownItemsOnly":false}],
 *       "items":          [{"name","classification":"progression|useful|filler|trap","groups":[],"count":1} | "Name"],
 *       "startInventory": [{"name","count"} | "Name"] } ],
 *     "shuffleEntrances": false, "crossWorldItems": true, "padWithFiller": true,
 *     "fillerItem": "Nothing", "maxAttempts": 10 }
 */
class UWLOGICSOLVER_API FUWLogicSolver
{
public:
	static FUWLogicValidationReport Validate(const FUWLogicWorldDef& World);
	static FUWLogicGenerateResult Generate(const FUWLogicWorldDef& World, int32 Seed);
	static bool Playthrough(const FUWLogicWorldDef& World, TArray<FUWLogicSphere>& OutSpheres, FString& OutError);

	/** Syntax check of one rule; OutCanonical is the fully parenthesised form. */
	static bool CheckRule(const FString& Rule, FString& OutCanonical, FString& OutError);

	static bool WorldFromJson(const FString& Json, FUWLogicWorldDef& OutWorld, FString& OutError);
	static FString WorldToJson(const FUWLogicWorldDef& World);
	static FString ReportToJson(const FUWLogicValidationReport& Report);
	static FString GenerateResultToJson(const FUWLogicGenerateResult& Result);
	static FString SpheresToJson(const TArray<FUWLogicSphere>& Spheres);

	/** JSON in, JSON out. Return false only when the input itself is malformed (OutJson = message). */
	static bool ValidateJson(const FString& WorldJson, FString& OutJson);
	/** False if the input is malformed or generation failed; OutJson holds the result either way when parsable. */
	static bool GenerateJson(const FString& WorldJson, int32 Seed, FString& OutJson);
	/** Accepts a world, or a generate() result (its "world" field). */
	static bool PlaythroughJson(const FString& Json, FString& OutJson);
};
