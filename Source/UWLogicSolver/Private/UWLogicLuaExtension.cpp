// Copyright NALWorlds Team. All Rights Reserved.

#include "UWLogicLuaExtension.h"
#include "UWLogicSolver.h"

TArray<FString> FUWLogicLuaExtension::GetFunctionNames() const
{
	return { TEXT("validate"), TEXT("generate"), TEXT("playthrough"), TEXT("check_rule") };
}

bool FUWLogicLuaExtension::CallFunction(const FString& FunctionName, const TArray<FString>& Args, FString& OutResult) const
{
	const FString First = Args.Num() > 0 ? Args[0] : FString();
	if (FunctionName == TEXT("check_rule"))
	{
		FString Canonical;
		if (!FUWLogicSolver::CheckRule(First, Canonical, OutResult)) { return false; }
		OutResult = Canonical;
		return true;
	}
	if (First.TrimStartAndEnd().IsEmpty())
	{
		OutResult = FString::Printf(TEXT("uw.logic.%s: expected a world JSON string as the first argument"), *FunctionName);
		return false;
	}
	if (FunctionName == TEXT("validate"))
	{
		return FUWLogicSolver::ValidateJson(First, OutResult);
	}
	if (FunctionName == TEXT("generate"))
	{
		int32 Seed = 0;
		if (Args.Num() > 1 && !Args[1].IsEmpty())
		{
			// Lua numbers arrive as "12345" or "12345.0"; anything else is a caller error, not seed 0.
			if (!Args[1].IsNumeric())
			{
				OutResult = FString::Printf(TEXT("uw.logic.generate: seed must be a number, got '%s'"), *Args[1]);
				return false;
			}
			Seed = int32(FCString::Atod(*Args[1]));
		}
		FString Json;
		const bool bOk = FUWLogicSolver::GenerateJson(First, Seed, Json);
		// A failed generation still returns its JSON as the message, so a script can read "error" from it.
		OutResult = MoveTemp(Json);
		return bOk;
	}
	if (FunctionName == TEXT("playthrough"))
	{
		return FUWLogicSolver::PlaythroughJson(First, OutResult);
	}
	OutResult = FString::Printf(TEXT("uw.logic: unknown function '%s'"), *FunctionName);
	return false;
}

TArray<FString> FUWLogicLuaExtension::GetApiReferenceLines() const
{
	return {
		TEXT("  -- uw.logic: randomizer logic solver (Archipelago/OoTR-style). Worlds are JSON strings."),
		TEXT("  uw.logic.validate(world_json) -> report_json   {valid,beatable,allLocationsReachable,numLocations,numReachable,"),
		TEXT("      unreachable:[{player,location,region,regionReachable,reason,missing:[...]}],unmetGoals,spheres,errors,warnings}"),
		TEXT("  uw.logic.generate(world_json, seed) -> result_json  {success,seed,attempts,placements:[{player,location,itemPlayer,item,classification}],"),
		TEXT("      entrances,spheres,world}   (nil,result_json on failure; result.error says why)"),
		TEXT("  uw.logic.playthrough(world_or_result_json) -> {spheres:[{index,entries:[{player,location,item}]}]}  minimal winning route"),
		TEXT("  uw.logic.check_rule(rule) -> canonical form, or nil,\"column N: message\""),
		TEXT("  World: {players:[{name,startRegion,goal,accessibility:\"full|minimal\",regions:[..],"),
		TEXT("      entrances:[{name,from,to,rule,reverse,shuffleGroup}],"),
		TEXT("      locations:[{name,region,rule,item,itemPlayer,event,type:\"default|priority|excluded\",allowedItems,allowedGroups,forbiddenGroups,ownItemsOnly}],"),
		TEXT("      items:[{name,classification:\"progression|useful|filler|trap\",groups,count}],startInventory:[..]}],shuffleEntrances,crossWorldItems}"),
		TEXT("  Rules: has(X) | count(X,n) | group(G,n) | can_reach(Region) | can_reach_location(L) | true | false"),
		TEXT("      combined with not / and / or / ( ). Bare item names mean has(). Name@Player points at another player: has(Bow@2), count(Key@Bob,3)"),
		TEXT("  Example:"),
		TEXT("    local w = [[{\"players\":[{\"name\":\"Hero\",\"startRegion\":\"Village\",\"goal\":\"has(Victory)\","),
		TEXT("      \"entrances\":[{\"from\":\"Village\",\"to\":\"Cave\",\"rule\":\"has(Lamp)\"},{\"from\":\"Cave\",\"to\":\"Lair\",\"rule\":\"has(Sword) and has(Key)\"}],"),
		TEXT("      \"locations\":[{\"name\":\"Chest\",\"region\":\"Village\"},{\"name\":\"Shop\",\"region\":\"Village\"},{\"name\":\"Cave Chest\",\"region\":\"Cave\"},"),
		TEXT("        {\"name\":\"Boss\",\"region\":\"Lair\",\"item\":\"Victory\",\"event\":true}],"),
		TEXT("      \"items\":[{\"name\":\"Lamp\",\"classification\":\"progression\"},{\"name\":\"Sword\",\"classification\":\"progression\"},\"Key\"]}]}]]"),
		TEXT("    local report = uw.logic.validate(w)                 -- beatable=false until items are placed; 'missing' lists Lamp etc."),
		TEXT("    local result = assert(uw.logic.generate(w, 42))      -- placements: Lamp at Chest or Shop, Key/Sword anywhere reachable"),
		TEXT("    uw.progress(uw.logic.playthrough(result))            -- spheres of the winning route"),
	};
}
