// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/IUWLuaExtension.h"

/**
 * uw.proc — check, dry-run and drive UW processors from Lua / the AI Editor.
 *
 *   uw.proc.check(src)                       -> {"instructions":N,"variables":[..]} | nil, "line N: msg\n..."
 *   uw.proc.run(src [, ticks [, ipt [, dt]]])-> {"executed","halted","pc","time","warnings","lastWarning","prints":[..],"sent":[..],"vars":{..}}
 *   uw.proc.set_program(id, src)             -> "ok" | nil, "line N: msg"
 *   uw.proc.status(id)                       -> status JSON of a live processor
 *   uw.proc.link(id, target_id)              -> link index | nil, why
 *
 * `run` is headless: no links exist, `send`/`emit` are recorded instead of delivered. It lets an
 * author (or the model) test a program before placing it.
 */
class FUWProcLuaExtension final : public IUWLuaExtension
{
public:
	virtual FString GetTableName() const override { return TEXT("proc"); }
	virtual TArray<FString> GetFunctionNames() const override;
	virtual bool CallFunction(const FString& FunctionName, const TArray<FString>& Args, FString& OutResult) const override;
	virtual TArray<FString> GetApiReferenceLines() const override;

	/** Headless dry run used by `run`; public for tests. */
	static bool RunHeadless(const FString& Source, int32 Ticks, int32 Ipt, float DeltaSeconds, FString& OutJson);
};
