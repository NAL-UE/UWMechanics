// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/IUWLuaExtension.h"

/** uw.logic.*: the solver is pure (JSON in, JSON out), so this extension holds no state. */
class FUWLogicLuaExtension : public IUWLuaExtension
{
public:
	virtual FString GetTableName() const override { return TEXT("logic"); }
	virtual TArray<FString> GetFunctionNames() const override;
	virtual bool CallFunction(const FString& FunctionName, const TArray<FString>& Args, FString& OutResult) const override;
	virtual TArray<FString> GetApiReferenceLines() const override;
};
