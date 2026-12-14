// Copyright NALWorlds Team. All Rights Reserved.

#include "UWProcLuaExtension.h"

#include "Agent/UWAgentTarget.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UWProcAssembler.h"
#include "UWProcVM.h"
#include "UWProcessorActor.h"

namespace UWProcLuaPrivate
{
	constexpr int32 MaxRunTicks = 10000;
	constexpr int32 MaxRecorded = 100;

	FString ToJson(const TSharedRef<FJsonObject>& Obj)
	{
		FString Out;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
		FJsonSerializer::Serialize(Obj, Writer);
		return Out;
	}

	/** Headless host: no links, records outputs. */
	class FRecordingHost final : public IUWProcHost
	{
	public:
		TArray<FString> Prints;
		TArray<FString> Sent;

		virtual void Send(const FString& Signal, double Value, bool bBool) override
		{
			Record(FString::Printf(TEXT("%s=%s"), *Signal, *FUWProcValue(Value).ToDisplayString()));
		}
		virtual bool Emit(const FString& Channel, double Value) override
		{
			Record(FString::Printf(TEXT("emit %s=%s"), *Channel, *FUWProcValue(Value).ToDisplayString()));
			return true;
		}
		virtual void PrintFlush(const FString& Text) override
		{
			if (Prints.Num() < MaxRecorded) { Prints.Add(Text); }
		}
		virtual FString GetThisId() const override { return TEXT("dry_run"); }

	private:
		void Record(const FString& S)
		{
			if (Sent.Num() < MaxRecorded) { Sent.Add(S); }
		}
	};

	UWorld* FindGameWorld()
	{
		if (!GEngine) { return nullptr; }
		UWorld* Fallback = nullptr;
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			UWorld* World = Context.World();
			if (!World || (Context.WorldType != EWorldType::PIE && Context.WorldType != EWorldType::Game)) { continue; }
			// Programs run on the authority; prefer the server world in multi-client PIE.
			if (World->GetNetMode() != NM_Client) { return World; }
			Fallback = Fallback ? Fallback : World;
		}
		return Fallback;
	}

	bool ParseInt(const FString& S, int32 Default, int32 Min, int32 Max, int32& Out, FString& Error, const TCHAR* What)
	{
		if (S.IsEmpty()) { Out = Default; return true; }
		if (!S.IsNumeric())
		{
			Error = FString::Printf(TEXT("uw.proc: %s must be a number, got '%s'"), What, *S);
			return false;
		}
		Out = FMath::Clamp(int32(FCString::Atod(*S)), Min, Max);
		return true;
	}
}

using namespace UWProcLuaPrivate;

TArray<FString> FUWProcLuaExtension::GetFunctionNames() const
{
	return { TEXT("check"), TEXT("run"), TEXT("set_program"), TEXT("status"), TEXT("link") };
}

bool FUWProcLuaExtension::RunHeadless(const FString& Source, int32 Ticks, int32 Ipt, float DeltaSeconds, FString& OutJson)
{
	TSharedRef<FUWProcProgram> Program = MakeShared<FUWProcProgram>();
	const FString Error = FUWProcAssembler::AssembleWithMessage(Source, *Program);
	if (!Error.IsEmpty())
	{
		OutJson = Error;
		return false;
	}
	FUWProcVM VM;
	VM.Load(Program);
	FRecordingHost Host;
	int64 Executed = 0;
	for (int32 i = 0; i < Ticks && !VM.IsHalted(); ++i)
	{
		Executed += VM.Tick(Host, DeltaSeconds, Ipt).Executed;
	}

	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetNumberField(TEXT("executed"), double(Executed));
	Root->SetBoolField(TEXT("halted"), VM.IsHalted());
	Root->SetNumberField(TEXT("pc"), VM.GetPC());
	Root->SetNumberField(TEXT("time"), VM.GetTime());
	Root->SetNumberField(TEXT("warnings"), VM.GetWarningCount());
	Root->SetStringField(TEXT("lastWarning"), VM.GetLastWarning());
	TArray<TSharedPtr<FJsonValue>> Prints, Sent;
	for (const FString& S : Host.Prints) { Prints.Add(MakeShared<FJsonValueString>(S)); }
	for (const FString& S : Host.Sent) { Sent.Add(MakeShared<FJsonValueString>(S)); }
	Root->SetArrayField(TEXT("prints"), Prints);
	Root->SetArrayField(TEXT("sent"), Sent);
	TSharedRef<FJsonObject> Vars = MakeShared<FJsonObject>();
	for (const TPair<FString, FUWProcValue>& Pair : VM.GetVariables())
	{
		if (Pair.Value.bIsString) { Vars->SetStringField(Pair.Key, Pair.Value.Str); }
		else { Vars->SetNumberField(Pair.Key, Pair.Value.Num); }
	}
	Root->SetObjectField(TEXT("vars"), Vars);
	OutJson = ToJson(Root);
	return true;
}

bool FUWProcLuaExtension::CallFunction(const FString& FunctionName, const TArray<FString>& Args, FString& OutResult) const
{
	auto Arg = [&Args](int32 i) { return Args.IsValidIndex(i) ? Args[i] : FString(); };

	if (FunctionName == TEXT("check"))
	{
		FUWProcProgram Program;
		TArray<FUWProcError> Errors;
		if (!FUWProcAssembler::Assemble(Arg(0), Program, Errors))
		{
			TArray<FString> Lines;
			for (const FUWProcError& E : Errors) { Lines.Add(E.ToString()); }
			OutResult = FString::Join(Lines, TEXT("\n"));
			return false;
		}
		TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
		Root->SetNumberField(TEXT("instructions"), Program.Code.Num());
		TArray<TSharedPtr<FJsonValue>> Vars;
		for (const FString& V : Program.VarNames) { Vars.Add(MakeShared<FJsonValueString>(V)); }
		Root->SetArrayField(TEXT("variables"), Vars);
		OutResult = ToJson(Root);
		return true;
	}

	if (FunctionName == TEXT("run"))
	{
		int32 Ticks = 0, Ipt = 0;
		if (!ParseInt(Arg(1), 60, 1, MaxRunTicks, Ticks, OutResult, TEXT("ticks"))
			|| !ParseInt(Arg(2), 50, 1, UWProc::MaxInstructionsPerTick, Ipt, OutResult, TEXT("ipt")))
		{
			return false;
		}
		float Dt = 1.0f / 60.0f;
		if (!Arg(3).IsEmpty())
		{
			if (!Arg(3).IsNumeric())
			{
				OutResult = FString::Printf(TEXT("uw.proc.run: dt must be a number, got '%s'"), *Arg(3));
				return false;
			}
			Dt = FMath::Clamp(float(FCString::Atod(*Arg(3))), 0.0f, 10.0f);
		}
		return RunHeadless(Arg(0), Ticks, Ipt, Dt, OutResult);
	}

	UWorld* World = FindGameWorld();
	if (!World)
	{
		OutResult = TEXT("uw.proc: no game world (start PIE or a game)");
		return false;
	}
	AUWProcessor* Processor = Cast<AUWProcessor>(UUWAgentTarget::FindActorById(World, Arg(0)));
	if (!Processor)
	{
		OutResult = FString::Printf(TEXT("uw.proc.%s: '%s' is not a processor"), *FunctionName, *Arg(0));
		return false;
	}

	if (FunctionName == TEXT("set_program"))
	{
		if (!Processor->SetProgram(Arg(1)))
		{
			OutResult = Processor->CompileError.IsEmpty() ? FString(TEXT("not the authority")) : Processor->CompileError;
			return false;
		}
		OutResult = TEXT("ok");
		return true;
	}
	if (FunctionName == TEXT("status"))
	{
		OutResult = Processor->GetStatusJson();
		return true;
	}
	if (FunctionName == TEXT("link"))
	{
		AUWPrimitive* Target = Cast<AUWPrimitive>(UUWAgentTarget::FindActorById(World, Arg(1)));
		if (!Target)
		{
			OutResult = FString::Printf(TEXT("uw.proc.link: '%s' is not a primitive"), *Arg(1));
			return false;
		}
		if (!Processor->AddLink(Target))
		{
			OutResult = TEXT("uw.proc.link: already linked, self, or 32 links used");
			return false;
		}
		OutResult = FString::FromInt(Processor->Links.Num() - 1);
		return true;
	}

	OutResult = FString::Printf(TEXT("uw.proc: unknown function '%s'"), *FunctionName);
	return false;
}

TArray<FString> FUWProcLuaExtension::GetApiReferenceLines() const
{
	return {
		TEXT("  -- uw.proc: in-world programmable processors (class /Script/UWProcessor.UWProcessor). Program = assembly text."),
		TEXT("  uw.proc.check(src) -> {instructions,variables}  | nil,\"line N: msg\\n...\""),
		TEXT("  uw.proc.run(src [,ticks=60 [,ipt=50 [,dt=1/60]]]) -> {executed,halted,pc,time,warnings,lastWarning,prints,sent,vars}  dry run, no world"),
		TEXT("  uw.proc.set_program(id, src) -> \"ok\" | nil,err     uw.proc.status(id) -> JSON     uw.proc.link(id, target_id) -> slot index"),
		TEXT("  Language: one instruction per line, '#' comments, 'label:' labels. Links[i] is link<i>."),
		TEXT("    set v x | op add|sub|mul|div|idiv|mod|pow|min|max|and|or|xor|shl|shr|land|lor|eq|ne|lt|le|gt|ge|stricteq v a b"),
		TEXT("    op not|neg|abs|floor|ceil|round|sqrt|sin|cos|tan|log|rand|len v a | jump label always | jump label eq|ne|lt|le|gt|ge a b"),
		TEXT("    wait secs | yield | end (restart+yield) | stop | sensor v link0 @active|@state|@value|@bool|@count|@x|@y|@z|@exists|@id"),
		TEXT("    control link0 activate|deactivate|toggle|reset|disable | send Name [value [bool]] | sendto link0 Name [value [bool]]"),
		TEXT("    emit UW.Signal.Tag [value] | recv v Name [@value|@bool|@count|@fresh] | print x | printflush"),
		TEXT("    Built-ins: @time @tick @counter(settable) @ipt @links @sender @signal @this @pi @e. Signal names are bare words; $var reads a variable."),
		TEXT("  Example (plate opens door for 3 s):"),
		TEXT("    local p = uw.spawn(\"/Script/UWProcessor.UWProcessor\", 0, 0, 0); uw.proc.link(p, \"Plate_1\"); uw.proc.link(p, \"Door_1\")"),
		TEXT("    assert(uw.proc.set_program(p, \"loop:\\nrecv p Pressed @fresh\\njump loop eq p 0\\nsendto link1 Open 1 true\\nwait 3\\nsendto link1 Close 0 false\"))"),
		TEXT("    (plate link0 sends Pressed/Released; doors take Open/Close; @fresh is 1 once per new signal)"),
	};
}
