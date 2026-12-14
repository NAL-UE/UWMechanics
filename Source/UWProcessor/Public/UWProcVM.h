// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Math/RandomStream.h"
#include "UWProcTypes.h"

/**
 * What the VM can do to the world. AUWProcessor implements it on top of primitives; tests and the
 * headless `uw.proc.run` use a stub. Every call can fail softly: a failed call becomes a runtime
 * warning on the VM, never an abort.
 */
class UWPROCESSOR_API IUWProcHost
{
public:
	virtual ~IUWProcHost() = default;

	virtual int32 NumLinks() const { return 0; }
	/** A number picks a link slot; a string picks a link by primitive id (case-insensitive). */
	virtual int32 ResolveLink(const FUWProcValue& Ref) const { return INDEX_NONE; }
	virtual bool Sensor(int32 Link, EUWProcSensor Prop, FUWProcValue& Out) const { return false; }
	virtual bool Control(int32 Link, EUWProcControl Action) { return false; }
	/** To every primitive this processor is connected to (its outputs). */
	virtual void Send(const FString& Signal, double Value, bool bBool) {}
	/** To one linked primitive only. */
	virtual bool SendTo(int32 Link, const FString& Signal, double Value, bool bBool) { return false; }
	/** On a gameplay-tag channel of the signal bus. False when the tag does not exist. */
	virtual bool Emit(const FString& Channel, double Value) { return false; }
	virtual void PrintFlush(const FString& Text) {}
	virtual FString GetThisId() const { return FString(); }
};

/** Result of one Tick(). */
struct FUWProcTickResult
{
	int32 Executed = 0;
	bool bHalted = false;
	bool bWaiting = false;
};

/**
 * Executes an FUWProcProgram.
 *
 * Determinism: the same program, seed, inbox pushes and tick deltas always give the same state.
 * Budget: at most `InstructionsPerTick` instructions per Tick(), clamped to UWProc::MaxInstructionsPerTick,
 * so a UGC program can never stall the server — an infinite loop simply runs forever at that rate.
 */
class UWPROCESSOR_API FUWProcVM
{
public:
	void Load(TSharedPtr<const FUWProcProgram> InProgram, int32 Seed = 0);
	/** Back to instruction 0 with fresh variables, inbox, clock and print buffer. */
	void Reset();

	FUWProcTickResult Tick(IUWProcHost& Host, float DeltaSeconds, int32 InstructionsPerTick);

	/** Deliver a signal into the inbox read by `recv`, @sender and @signal. */
	void PushSignal(const FString& Signal, const FString& SenderId, double Value, bool bBool);

	bool IsLoaded() const { return Program.IsValid(); }
	bool IsHalted() const { return bHalted; }
	int32 GetPC() const { return PC; }
	double GetTime() const { return Time; }
	int64 GetTickCount() const { return Ticks; }
	int64 GetTotalExecuted() const { return TotalExecuted; }
	int32 GetWarningCount() const { return WarningCount; }
	const FString& GetLastWarning() const { return LastWarning; }
	const FString& GetPrintBuffer() const { return PrintBuffer; }

	bool GetVariable(const FString& Name, FUWProcValue& Out) const;
	/** Name → value for every variable the program declares. */
	TArray<TPair<FString, FUWProcValue>> GetVariables() const;

private:
	struct FInboxEntry
	{
		double Value = 0.0;
		bool bBool = false;
		int32 Count = 0;
		bool bFresh = false;
	};

	FUWProcValue Read(const FUWProcOperand& O, IUWProcHost& Host) const;
	void Write(int32 Dest, const FUWProcValue& V);
	FUWProcValue Math(EUWProcMath M, const FUWProcValue& A, const FUWProcValue& B);
	bool Compare(EUWProcCond C, const FUWProcValue& A, const FUWProcValue& B) const;
	void Warn(int32 Line, const FString& Message);

	TSharedPtr<const FUWProcProgram> Program;
	TArray<FUWProcValue> Vars;
	TMap<FString, FInboxEntry> Inbox;
	FString LastSender;
	FString LastSignal;
	FString PrintBuffer;
	FString LastWarning;
	FRandomStream Rng;
	int32 Seed = 0;
	int32 PC = 0;
	/** Set by `set @counter` so the step loop does not advance past the computed target. */
	bool bJumped = false;
	bool bHalted = false;
	double Time = 0.0;
	double WaitUntil = 0.0;
	int64 Ticks = 0;
	int64 TotalExecuted = 0;
	int32 WarningCount = 0;
	int32 CurrentIpt = 0;
};
