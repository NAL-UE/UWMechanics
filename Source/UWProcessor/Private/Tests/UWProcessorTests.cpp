// Copyright NALWorlds Team. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UWProcAssembler.h"
#include "UWProcLuaExtension.h"
#include "UWProcVM.h"
#include "UWProcessorActor.h"

namespace UWProcTest
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter;

	TSharedPtr<const FUWProcProgram> Build(FAutomationTestBase& T, const FString& Src)
	{
		TSharedRef<FUWProcProgram> P = MakeShared<FUWProcProgram>();
		TArray<FUWProcError> Errors;
		const bool bOk = FUWProcAssembler::Assemble(Src, *P, Errors);
		if (!bOk)
		{
			for (const FUWProcError& E : Errors) { T.AddError(FString::Printf(TEXT("assembly: %s"), *E.ToString())); }
			return nullptr;
		}
		return P;
	}

	double Num(const FUWProcVM& VM, const TCHAR* Name)
	{
		FUWProcValue V;
		return VM.GetVariable(Name, V) ? V.AsNumber() : -999999.0;
	}

	FString Str(const FUWProcVM& VM, const TCHAR* Name)
	{
		FUWProcValue V;
		return VM.GetVariable(Name, V) ? V.ToDisplayString() : FString(TEXT("<missing>"));
	}

	/** Records every host call; links 0..N-1 exist. */
	struct FFakeHost : IUWProcHost
	{
		int32 Links = 2;
		TArray<FString> Calls;
		FString Printed;

		virtual int32 NumLinks() const override { return Links; }
		virtual int32 ResolveLink(const FUWProcValue& Ref) const override
		{
			if (Ref.bIsString) { return Ref.Str == TEXT("Door") ? 1 : INDEX_NONE; }
			return (Ref.Num >= 0 && Ref.Num < Links) ? int32(Ref.Num) : INDEX_NONE;
		}
		virtual bool Sensor(int32 Link, EUWProcSensor Prop, FUWProcValue& Out) const override
		{
			Out = FUWProcValue(Prop == EUWProcSensor::X ? 100.0 * (Link + 1) : 1.0);
			return true;
		}
		virtual bool Control(int32 Link, EUWProcControl Action) override
		{
			Calls.Add(FString::Printf(TEXT("control %d %d"), Link, int32(Action)));
			return true;
		}
		virtual void Send(const FString& Signal, double Value, bool bBool) override
		{
			Calls.Add(FString::Printf(TEXT("send %s %s %d"), *Signal, *FUWProcValue(Value).ToDisplayString(), bBool ? 1 : 0));
		}
		virtual bool SendTo(int32 Link, const FString& Signal, double Value, bool bBool) override
		{
			Calls.Add(FString::Printf(TEXT("sendto %d %s %s %d"), Link, *Signal, *FUWProcValue(Value).ToDisplayString(), bBool ? 1 : 0));
			return true;
		}
		virtual bool Emit(const FString& Channel, double Value) override
		{
			Calls.Add(FString::Printf(TEXT("emit %s %s"), *Channel, *FUWProcValue(Value).ToDisplayString()));
			return Channel.StartsWith(TEXT("UW."));
		}
		virtual void PrintFlush(const FString& Text) override { Printed = Text; }
		virtual FString GetThisId() const override { return TEXT("P1"); }
	};

	/** A throwaway game world (TESTING.md §2). */
	struct FTestWorld
	{
		UWorld* World = nullptr;
		FTestWorld()
		{
			World = UWorld::CreateWorld(EWorldType::Game, false, MakeUniqueObjectName(GetTransientPackage(), UWorld::StaticClass(), TEXT("UWProcTestWorld")));
			World->InitializeActorsForPlay(FURL());
		}
		~FTestWorld()
		{
			if (World) { World->DestroyWorld(false); }
		}

		AUWProcessor* Spawn(const FString& Program, const TArray<AUWPrimitive*>& Links = {})
		{
			AUWProcessor* P = World->SpawnActorDeferred<AUWProcessor>(AUWProcessor::StaticClass(), FTransform::Identity);
			P->Program = Program;
			for (AUWPrimitive* L : Links) { P->Links.Add(L); }
			P->FinishSpawning(FTransform::Identity);
			P->DispatchBeginPlay(); // a test world routes no BeginPlay on spawn (TESTING.md §2.4)
			return P;
		}
	};
}

using namespace UWProcTest;

// ---------------------------------------------------------------------------------------------
// Assembler

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWProcAsmValidTest, "UWMechanics.Processor.Assembler.Valid", UWProcTest::Flags)
bool FUWProcAsmValidTest::RunTest(const FString&)
{
	const FString Src = TEXT(
		"# counts presses\n"
		"start:\n"
		"  recv p Pressed @fresh\n"
		"  jump start eq p 0   # wait for a new press\n"
		"  op add n n 1; print \"n=\"; print n; printflush\n"
		"  sendto link1 Open 1 true\n"
		"  emit UW.Signal.Test n\n"
		"  jump start always\n");
	FUWProcProgram P;
	TArray<FUWProcError> Errors;
	TestTrue(TEXT("assembles"), FUWProcAssembler::Assemble(Src, P, Errors));
	TestEqual(TEXT("instruction count"), P.Code.Num(), 9);
	TestEqual(TEXT("variables"), P.VarNames.Num(), 2);
	const FString Listing = FUWProcAssembler::Disassemble(P);
	TestTrue(TEXT("label resolved to index 0"), Listing.Contains(TEXT("jump 0 eq p 0")));
	TestTrue(TEXT("link1 is slot 1"), Listing.Contains(TEXT("sendto 1 \"Open\" 1 1")));
	TestTrue(TEXT("strings kept"), Listing.Contains(TEXT("print \"n=\"")));

	// The disassembly is itself a valid program with the same shape.
	FUWProcProgram Again;
	TestTrue(TEXT("listing reassembles"), FUWProcAssembler::Assemble(Listing, Again, Errors));
	TestEqual(TEXT("same size after round trip"), Again.Code.Num(), P.Code.Num());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWProcAsmErrorsTest, "UWMechanics.Processor.Assembler.Errors", UWProcTest::Flags)
bool FUWProcAsmErrorsTest::RunTest(const FString&)
{
	struct FCase { const TCHAR* Src; int32 Line; const TCHAR* Fragment; };
	const FCase Cases[] = {
		{ TEXT("set a 1\nfrobnicate a"), 2, TEXT("unknown instruction") },
		{ TEXT("jump nowhere always"), 1, TEXT("unknown label 'nowhere'") },
		{ TEXT("op blend a 1 2"), 1, TEXT("unknown operation") },
		{ TEXT("op add a 1"), 1, TEXT("needs two operands") },
		{ TEXT("print \"open"), 1, TEXT("unterminated string") },
		{ TEXT("set 5 1"), 1, TEXT("cannot be assigned") },
		{ TEXT("sensor a link0 @colour"), 1, TEXT("unknown sensor property") },
		{ TEXT("set a link99"), 1, TEXT("link slots") },
		{ TEXT("x:\nx:\nend"), 2, TEXT("defined twice") },
		{ TEXT("jump 0 lt a"), 1, TEXT("two operands") },
		{ TEXT("set a @nothing"), 1, TEXT("unknown built-in") },
		{ TEXT("jump 9 always"), 1, TEXT("outside the program") },
	};
	for (const FCase& C : Cases)
	{
		FUWProcProgram P;
		TArray<FUWProcError> Errors;
		const bool bOk = FUWProcAssembler::Assemble(C.Src, P, Errors);
		TestFalse(FString::Printf(TEXT("rejects: %s"), C.Src), bOk);
		if (Errors.IsEmpty()) { continue; }
		TestEqual(FString::Printf(TEXT("line of: %s"), C.Src), Errors[0].Line, C.Line);
		TestTrue(FString::Printf(TEXT("message of '%s' is '%s'"), C.Src, *Errors[0].Message), Errors[0].Message.Contains(C.Fragment));
		TestTrue(TEXT("failed program is empty"), P.IsEmpty());
	}

	// All errors are reported, not just the first.
	FUWProcProgram P;
	TArray<FUWProcError> Errors;
	FUWProcAssembler::Assemble(TEXT("bogus\nset a 1\nalso_bogus\nop nope a 1 2"), P, Errors);
	TestEqual(TEXT("three errors collected"), Errors.Num(), 3);

	// Size limit.
	FString Huge;
	for (int32 i = 0; i <= UWProc::MaxInstructions; ++i) { Huge += TEXT("noop\n"); }
	TestFalse(TEXT("over-long program rejected"), FUWProcAssembler::Assemble(Huge, P, Errors));
	return true;
}

// ---------------------------------------------------------------------------------------------
// VM

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWProcVMLoopTest, "UWMechanics.Processor.VM.LoopAndStop", UWProcTest::Flags)
bool FUWProcVMLoopTest::RunTest(const FString&)
{
	TSharedPtr<const FUWProcProgram> P = Build(*this, TEXT(
		"set i 1\nset sum 0\n"
		"loop: op add sum sum i\n op add i i 1\n jump loop le i 10\n"
		"stop\nset after 1"));
	if (!P) { return false; }
	FUWProcVM VM;
	VM.Load(P);
	FFakeHost Host;
	const FUWProcTickResult R = VM.Tick(Host, 0.016f, 1000);
	TestTrue(TEXT("halted by stop"), R.bHalted);
	TestEqual(TEXT("sum 1..10"), Num(VM, TEXT("sum")), 55.0);
	TestEqual(TEXT("never reaches after stop"), Num(VM, TEXT("after")), 0.0);
	TestEqual(TEXT("instructions: 2 + 10*3 + stop"), R.Executed, 33);

	const FUWProcTickResult R2 = VM.Tick(Host, 0.016f, 1000);
	TestEqual(TEXT("halted VM executes nothing"), R2.Executed, 0);
	VM.Reset();
	TestFalse(TEXT("reset clears halt"), VM.IsHalted());
	TestEqual(TEXT("reset clears vars"), Num(VM, TEXT("sum")), 0.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWProcVMBudgetTest, "UWMechanics.Processor.VM.Budget", UWProcTest::Flags)
bool FUWProcVMBudgetTest::RunTest(const FString&)
{
	TSharedPtr<const FUWProcProgram> P = Build(*this, TEXT("spin: op add n n 1\njump spin always"));
	if (!P) { return false; }
	FUWProcVM VM;
	VM.Load(P);
	FFakeHost Host;
	TestEqual(TEXT("exactly the budget"), VM.Tick(Host, 0.016f, 30).Executed, 30);
	TestEqual(TEXT("15 increments"), Num(VM, TEXT("n")), 15.0);
	TestEqual(TEXT("budget clamped to hard cap"), VM.Tick(Host, 0.016f, 1000000).Executed, UWProc::MaxInstructionsPerTick);
	TestEqual(TEXT("budget floor is 1"), VM.Tick(Host, 0.016f, 0).Executed, 1);

	// Falling off the end wraps to 0 within the same tick.
	TSharedPtr<const FUWProcProgram> Wrap = Build(*this, TEXT("op add n n 1"));
	FUWProcVM VM2;
	VM2.Load(Wrap);
	VM2.Tick(Host, 0.016f, 7);
	TestEqual(TEXT("wraps and keeps running"), Num(VM2, TEXT("n")), 7.0);

	// end restarts and yields: one pass per tick.
	TSharedPtr<const FUWProcProgram> EndP = Build(*this, TEXT("op add n n 1\nend"));
	FUWProcVM VM3;
	VM3.Load(EndP);
	VM3.Tick(Host, 0.016f, 100);
	VM3.Tick(Host, 0.016f, 100);
	TestEqual(TEXT("end yields: two ticks, two passes"), Num(VM3, TEXT("n")), 2.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWProcVMWaitTest, "UWMechanics.Processor.VM.Wait", UWProcTest::Flags)
bool FUWProcVMWaitTest::RunTest(const FString&)
{
	TSharedPtr<const FUWProcProgram> P = Build(*this, TEXT("set a 1\nwait 0.5\nset b @time\nstop"));
	if (!P) { return false; }
	FUWProcVM VM;
	VM.Load(P);
	FFakeHost Host;
	int32 TicksUntilB = 0;
	for (int32 i = 1; i <= 20 && !VM.IsHalted(); ++i)
	{
		const FUWProcTickResult R = VM.Tick(Host, 0.1f, 50);
		if (Num(VM, TEXT("b")) > 0.0 && TicksUntilB == 0) { TicksUntilB = i; }
		if (i >= 2 && i <= 5) { TestTrue(FString::Printf(TEXT("waiting on tick %d"), i), R.bWaiting); }
	}
	TestEqual(TEXT("resumes on the tick the clock reaches 0.6"), TicksUntilB, 6);
	TestEqual(TEXT("@time when resumed"), Num(VM, TEXT("b")), 0.6, 1e-6);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWProcVMMathTest, "UWMechanics.Processor.VM.Math", UWProcTest::Flags)
bool FUWProcVMMathTest::RunTest(const FString&)
{
	TSharedPtr<const FUWProcProgram> P = Build(*this, TEXT(
		"op div d 5 0\nop mod m 5 0\nop sqrt s -4\nop log l 0\n"
		"op idiv q -7 2\nop pow w 2 10\nop shl sh 1 4\nop xor x 6 3\n"
		"op add c \"ab\" 3\nop eq se \"ab\" \"ab\"\nop stricteq st 1 \"1\"\nop eq le 1 \"x\"\n"
		"op sin sn 90\nop len ln \"hello\"\nop not nt 0\nop land la 1 \"\"\n"
		"op max mx 3 9\nop round rd 2.5\nset big 1e300\nop mul inf big big\nstop"));
	if (!P) { return false; }
	FUWProcVM VM;
	VM.Load(P);
	FFakeHost Host;
	VM.Tick(Host, 0.016f, 1000);
	TestEqual(TEXT("div by zero is 0"), Num(VM, TEXT("d")), 0.0);
	TestEqual(TEXT("mod by zero is 0"), Num(VM, TEXT("m")), 0.0);
	TestEqual(TEXT("sqrt of negative is 0"), Num(VM, TEXT("s")), 0.0);
	TestEqual(TEXT("log of 0 is 0"), Num(VM, TEXT("l")), 0.0);
	TestEqual(TEXT("idiv floors"), Num(VM, TEXT("q")), -4.0);
	TestEqual(TEXT("pow"), Num(VM, TEXT("w")), 1024.0);
	TestEqual(TEXT("shl"), Num(VM, TEXT("sh")), 16.0);
	TestEqual(TEXT("xor"), Num(VM, TEXT("x")), 5.0);
	TestEqual(TEXT("string concat"), Str(VM, TEXT("c")), FString(TEXT("ab3")));
	TestEqual(TEXT("string eq"), Num(VM, TEXT("se")), 1.0);
	TestEqual(TEXT("strict eq across kinds"), Num(VM, TEXT("st")), 0.0);
	TestEqual(TEXT("loose eq: non-empty string is 1"), Num(VM, TEXT("le")), 1.0);
	TestEqual(TEXT("sin takes degrees"), Num(VM, TEXT("sn")), 1.0, 1e-9);
	TestEqual(TEXT("len"), Num(VM, TEXT("ln")), 5.0);
	TestEqual(TEXT("not"), Num(VM, TEXT("nt")), 1.0);
	TestEqual(TEXT("land with empty string"), Num(VM, TEXT("la")), 0.0);
	TestEqual(TEXT("max"), Num(VM, TEXT("mx")), 9.0);
	TestEqual(TEXT("round half away"), Num(VM, TEXT("rd")), 3.0);
	TestEqual(TEXT("overflow sanitised to 0"), Num(VM, TEXT("inf")), 0.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWProcVMCounterTest, "UWMechanics.Processor.VM.ComputedJump", UWProcTest::Flags)
bool FUWProcVMCounterTest::RunTest(const FString&)
{
	// Jump table: @counter = 3 + k selects one of three "set r" lines.
	TSharedPtr<const FUWProcProgram> P = Build(*this, TEXT(
		"set k 2\nop add t k 3\nset @counter t\n"
		"set r 10\nset r 20\nset r 30\nstop"));
	if (!P) { return false; }
	FUWProcVM VM;
	VM.Load(P);
	FFakeHost Host;
	VM.Tick(Host, 0.016f, 100);
	TestEqual(TEXT("landed on index 5"), Num(VM, TEXT("r")), 30.0);
	TestTrue(TEXT("then stopped"), VM.IsHalted());

	TSharedPtr<const FUWProcProgram> Bad = Build(*this, TEXT("set n 1\nset @counter 999\nset n 2"));
	FUWProcVM VM2;
	VM2.Load(Bad);
	VM2.Tick(Host, 0.016f, 2);
	TestEqual(TEXT("out-of-range @counter restarts at 0"), VM2.GetPC(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWProcVMDeterminismTest, "UWMechanics.Processor.VM.Determinism", UWProcTest::Flags)
bool FUWProcVMDeterminismTest::RunTest(const FString&)
{
	TSharedPtr<const FUWProcProgram> P = Build(*this, TEXT("op rand r 1000\nop add acc acc r\nend"));
	if (!P) { return false; }
	auto Run = [&](int32 Seed)
	{
		FUWProcVM VM;
		VM.Load(P, Seed);
		FFakeHost Host;
		for (int32 i = 0; i < 50; ++i) { VM.Tick(Host, 0.016f, 50); }
		return Num(VM, TEXT("acc"));
	};
	TestEqual(TEXT("same seed, same result"), Run(7), Run(7));
	TestNotEqual(TEXT("different seed, different result"), Run(7), Run(8));
	TestTrue(TEXT("rand in range"), Run(7) >= 0.0 && Run(7) <= 50.0 * 1000.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWProcVMInboxTest, "UWMechanics.Processor.VM.Inbox", UWProcTest::Flags)
bool FUWProcVMInboxTest::RunTest(const FString&)
{
	TSharedPtr<const FUWProcProgram> P = Build(*this, TEXT(
		"recv v Hit\nrecv b hit @bool\nrecv c HIT @count\nrecv f Hit @fresh\nrecv f2 Hit @fresh\n"
		"set who @sender\nset what @signal\nrecv none Missing\nstop"));
	if (!P) { return false; }
	FUWProcVM VM;
	VM.Load(P);
	VM.PushSignal(TEXT("Hit"), TEXT("Plate_1"), 4.0, false);
	VM.PushSignal(TEXT("Hit"), TEXT("Plate_2"), 9.0, true);
	FFakeHost Host;
	VM.Tick(Host, 0.016f, 100);
	TestEqual(TEXT("last value wins"), Num(VM, TEXT("v")), 9.0);
	TestEqual(TEXT("bool, names case-insensitive"), Num(VM, TEXT("b")), 1.0);
	TestEqual(TEXT("count"), Num(VM, TEXT("c")), 2.0);
	TestEqual(TEXT("fresh once"), Num(VM, TEXT("f")), 1.0);
	TestEqual(TEXT("fresh cleared by reading"), Num(VM, TEXT("f2")), 0.0);
	TestEqual(TEXT("@sender"), Str(VM, TEXT("who")), FString(TEXT("Plate_2")));
	TestEqual(TEXT("@signal"), Str(VM, TEXT("what")), FString(TEXT("Hit")));
	TestEqual(TEXT("unknown signal reads 0"), Num(VM, TEXT("none")), 0.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWProcVMHostTest, "UWMechanics.Processor.VM.HostCalls", UWProcTest::Flags)
bool FUWProcVMHostTest::RunTest(const FString&)
{
	TSharedPtr<const FUWProcProgram> P = Build(*this, TEXT(
		"sensor x0 link0 @x\nsensor x1 \"Door\" @x\nsensor gone link5 @exists\nsensor bad link5 @x\n"
		"control link1 toggle\nsend Go\nsend Level 0.5 false\nsendto link0 Ping 2\n"
		"emit UW.Signal.Ready 3\nemit NotATag\nset me @this\nset nl @links\n"
		"print \"x=\"\nprint x1\nprintflush\nstop"));
	if (!P) { return false; }
	FUWProcVM VM;
	VM.Load(P);
	FFakeHost Host;
	VM.Tick(Host, 0.016f, 100);
	TestEqual(TEXT("sensor by slot"), Num(VM, TEXT("x0")), 100.0);
	TestEqual(TEXT("sensor by id"), Num(VM, TEXT("x1")), 200.0);
	TestEqual(TEXT("@exists on a missing link is 0"), Num(VM, TEXT("gone")), 0.0);
	TestEqual(TEXT("missing link reads 0"), Num(VM, TEXT("bad")), 0.0);
	TestEqual(TEXT("@this"), Str(VM, TEXT("me")), FString(TEXT("P1")));
	TestEqual(TEXT("@links"), Num(VM, TEXT("nl")), 2.0);
	TestEqual(TEXT("printflush"), Host.Printed, FString(TEXT("x=200")));
	const TArray<FString> Expected = {
		TEXT("control 1 2"), TEXT("send Go 1 1"), TEXT("send Level 0.5 0"), TEXT("sendto 0 Ping 2 1"),
		TEXT("emit UW.Signal.Ready 3"), TEXT("emit NotATag 1") };
	TestEqual(TEXT("host call log"), FString::Join(Host.Calls, TEXT(" | ")), FString::Join(Expected, TEXT(" | ")));
	TestEqual(TEXT("two warnings: missing link, bad tag"), VM.GetWarningCount(), 2);
	TestTrue(TEXT("warning names the line"), VM.GetLastWarning().StartsWith(TEXT("line 10:")));
	return true;
}

// ---------------------------------------------------------------------------------------------
// Lua dry run

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWProcLuaRunTest, "UWMechanics.Processor.Lua.DryRun", UWProcTest::Flags)
bool FUWProcLuaRunTest::RunTest(const FString&)
{
	FUWProcLuaExtension Ext;
	FString Out;
	TestTrue(TEXT("check ok"), Ext.CallFunction(TEXT("check"), { TEXT("set a 1\nprint a") }, Out));
	TestTrue(TEXT("check reports count"), Out.Contains(TEXT("\"instructions\":2")));
	TestFalse(TEXT("check fails"), Ext.CallFunction(TEXT("check"), { TEXT("nope\nset 1 2") }, Out));
	TestTrue(TEXT("all errors, one per line"), Out.Contains(TEXT("line 1:")) && Out.Contains(TEXT("line 2:")));

	TestTrue(TEXT("run ok"), Ext.CallFunction(TEXT("run"), { TEXT("op add n n 1\nprint n\nprintflush\nsend Tick n\nend"), TEXT("3") }, Out));
	TSharedPtr<FJsonObject> Json;
	TestTrue(TEXT("run returns JSON"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Out), Json) && Json.IsValid());
	if (Json.IsValid())
	{
		TestEqual(TEXT("three passes"), Json->GetObjectField(TEXT("vars"))->GetNumberField(TEXT("n")), 3.0);
		TestEqual(TEXT("three prints"), Json->GetArrayField(TEXT("prints")).Num(), 3);
		TestEqual(TEXT("sent recorded"), Json->GetArrayField(TEXT("sent"))[2]->AsString(), FString(TEXT("Tick=3")));
	}
	TestFalse(TEXT("bad tick count"), Ext.CallFunction(TEXT("run"), { TEXT("noop"), TEXT("many") }, Out));
	return true;
}

// ---------------------------------------------------------------------------------------------
// Actor in a world

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWProcActorWiringTest, "UWMechanics.Processor.Actor.Wiring", UWProcTest::Flags)
bool FUWProcActorWiringTest::RunTest(const FString&)
{
	FTestWorld TW;
	// B: echoes Pong 5 to its outputs (A listens to its links), then records what A sends it.
	AUWProcessor* B = TW.Spawn(TEXT("send Pong 5\nloop: recv v Ping\nrecv n Ping @count\nyield\njump loop always"));
	// C: an output of A.
	AUWProcessor* C = TW.Spawn(TEXT("loop: recv o Out\nyield\njump loop always"));
	AUWProcessor* A = TW.Spawn(TEXT(
		"sensor pv link0 @value\nsendto link0 Ping 7 true\nsensor e link0 @exists\nsensor id link0 @id\n"
		"send Out 3\nprint \"pong=\"\nprint pv\nprintflush\ncontrol link0 deactivate\nstop"), { B });
	A->AddConnection(C);

	TestTrue(TEXT("all assembled"), A->CompileError.IsEmpty() && B->CompileError.IsEmpty() && C->CompileError.IsEmpty());
	TestTrue(TEXT("auto-started"), A->IsActive() && B->IsActive());
	TestTrue(TEXT("link wired back to A"), B->HasConnection(A));

	B->StepTicks(1, 0.016f);  // B sends Pong 5 → A's link-signal slot
	A->StepTicks(1, 0.016f);  // A runs its whole program
	B->StepTicks(1, 0.016f);  // B reads Ping
	C->StepTicks(1, 0.016f);  // C reads Out

	FString V;
	TestTrue(TEXT("A read B's last signal value"), A->GetVariable(TEXT("pv"), V) && V == TEXT("5"));
	TestTrue(TEXT("@exists"), A->GetVariable(TEXT("e"), V) && V == TEXT("1"));
	TestTrue(TEXT("@id is B's primitive id"), A->GetVariable(TEXT("id"), V) && V == B->GetPrimitiveID().ToString());
	TestEqual(TEXT("printflush reaches DisplayText"), A->DisplayText, FString(TEXT("pong=5")));
	TestTrue(TEXT("B got Ping value"), B->GetVariable(TEXT("v"), V) && V == TEXT("7"));
	TestTrue(TEXT("B got one Ping"), B->GetVariable(TEXT("n"), V) && V == TEXT("1"));
	TestTrue(TEXT("C got Out via A's outputs"), C->GetVariable(TEXT("o"), V) && V == TEXT("3"));
	TestFalse(TEXT("control deactivated B"), B->IsActive());
	TestTrue(TEXT("A halted"), A->GetVM().IsHalted());
	TestFalse(TEXT("halted A is not running"), A->IsRunning());

	// Activate restarts a stopped program.
	A->Deactivate();
	A->Activate();
	TestFalse(TEXT("re-activation clears halt"), A->GetVM().IsHalted());

	// Runtime program swap with a bad program keeps the error, then a good one recovers.
	TestFalse(TEXT("bad program refused"), A->SetProgram(TEXT("jump nowhere always")));
	TestTrue(TEXT("error kept"), A->CompileError.Contains(TEXT("unknown label")));
	TestEqual(TEXT("bad program executes nothing"), A->StepTicks(5, 0.016f), 0);
	TestTrue(TEXT("good program accepted"), A->SetProgram(TEXT("op add k k 1\nend")));
	A->StepTicks(4, 0.016f);
	TestTrue(TEXT("new program runs"), A->GetVariable(TEXT("k"), V) && V == TEXT("4"));

	const FString Status = A->GetStatusJson();
	TestTrue(TEXT("status has vars"), Status.Contains(TEXT("\"k\":4")));

	// Links: refuse self and duplicates.
	TestFalse(TEXT("no self link"), A->AddLink(A));
	TestFalse(TEXT("no duplicate link"), A->AddLink(B));
	TestTrue(TEXT("new link"), A->AddLink(C));
	TestTrue(TEXT("new link listens"), C->HasConnection(A));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWProcActorRuntimeFaultTest, "UWMechanics.Processor.Actor.FaultsAreWarnings", UWProcTest::Flags)
bool FUWProcActorRuntimeFaultTest::RunTest(const FString&)
{
	FTestWorld TW;
	AUWProcessor* A = TW.Spawn(TEXT("control link3 activate\nsendto \"Nobody\" Hi\nemit UW.Not.A.Real.Tag.Ever 1\nset ok 1\nstop"));
	A->StepTicks(1, 0.016f);
	FString V;
	TestTrue(TEXT("program ran to the end despite faults"), A->GetVariable(TEXT("ok"), V) && V == TEXT("1"));
	TestEqual(TEXT("three warnings"), A->GetVM().GetWarningCount(), 3);
	TestTrue(TEXT("warning replicated field set"), A->LastWarning.StartsWith(TEXT("line 3:")));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
