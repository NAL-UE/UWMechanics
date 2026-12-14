// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/**
 * Data model of the UW processor language: a small assembly-like language for in-world
 * programmable blocks. Behaviour modelled on the publicly documented "logic processor" of
 * Mindustry and the signal components of Barotrauma (clean-room: no code from either was read
 * or copied; see docs/UWPROCESSOR.md).
 *
 * Everything here is plain C++ so the VM can run and be tested without a world.
 */
namespace UWProc
{
	/** Hard limits. A UGC program can never exceed these, whatever the processor's settings. */
	inline constexpr int32 MaxInstructions = 1000;
	inline constexpr int32 MaxVariables = 256;
	inline constexpr int32 MaxStringLength = 256;
	inline constexpr int32 MaxPrintBuffer = 1024;
	inline constexpr int32 MaxInstructionsPerTick = 1000;
	inline constexpr int32 MaxLinks = 32;
	inline constexpr int32 MaxSourceLength = 64 * 1024;
}

/** A runtime value: a number or a string. Unset variables read as number 0. */
struct UWPROCESSOR_API FUWProcValue
{
	double Num = 0.0;
	FString Str;
	bool bIsString = false;

	FUWProcValue() = default;
	explicit FUWProcValue(double InNum) : Num(InNum) {}
	explicit FUWProcValue(const FString& InStr) : Str(InStr.Left(UWProc::MaxStringLength)), bIsString(true) {}

	/** Numeric view: strings are 1 when non-empty (truthiness), as there is no implicit parse. */
	double AsNumber() const { return bIsString ? (Str.IsEmpty() ? 0.0 : 1.0) : Num; }
	bool IsTruthy() const { return bIsString ? !Str.IsEmpty() : Num != 0.0; }
	/** Display form: integers without a decimal point, other numbers with up to 6 significant decimals. */
	FString ToDisplayString() const;
	bool StrictEquals(const FUWProcValue& Other) const;
};

enum class EUWProcOp : uint8
{
	Set,
	Op,
	Jump,
	Wait,
	Yield,
	End,
	Stop,
	Sensor,
	Control,
	Send,
	SendTo,
	Emit,
	Recv,
	Print,
	PrintFlush,
	Noop
};

/** Binary / unary operators of `op`. */
enum class EUWProcMath : uint8
{
	Add, Sub, Mul, Div, IDiv, Mod, Pow, Min, Max,
	And, Or, Xor, Shl, Shr, LAnd, LOr,
	Eq, Ne, Lt, Le, Gt, Ge, StrictEq,
	// unary (b ignored)
	Not, Neg, Abs, Floor, Ceil, Round, Sqrt, Sin, Cos, Tan, Log, Rand, Len
};

enum class EUWProcCond : uint8 { Always, Eq, Ne, Lt, Le, Gt, Ge, StrictEq };

/** Properties `sensor` can read from a linked primitive. */
enum class EUWProcSensor : uint8 { Exists, Active, State, Value, Bool, Count, X, Y, Z, Connections, Id };

/** Actions `control` can apply to a linked primitive. */
enum class EUWProcControl : uint8 { Activate, Deactivate, Toggle, Reset, Disable };

/** Fields `recv` can read from the signal inbox. */
enum class EUWProcRecv : uint8 { Value, Bool, Count, Fresh };

/** Read-only (except @counter) built-in variables. */
enum class EUWProcBuiltin : uint8 { Counter, Time, Tick, Ipt, Links, Sender, Signal, Pi, E, This };

/** Where an operand's value comes from. */
struct FUWProcOperand
{
	enum class EKind : uint8 { None, Var, Const, Builtin };
	EKind Kind = EKind::None;
	int32 Index = INDEX_NONE;
};

struct FUWProcInstr
{
	EUWProcOp Op = EUWProcOp::Noop;
	/** Sub-selector: EUWProcMath / EUWProcCond / EUWProcSensor / EUWProcControl / EUWProcRecv, by Op. */
	uint8 Sub = 0;
	/** Destination variable index for set/op/sensor/recv, or jump target for jump. */
	int32 Dest = INDEX_NONE;
	FUWProcOperand A;
	FUWProcOperand B;
	FUWProcOperand C;
	FUWProcOperand D;
	/** 1-based source line, for runtime diagnostics. */
	int32 Line = 0;
};

/** An assembled program. Immutable once built; one program can back many VMs. */
struct UWPROCESSOR_API FUWProcProgram
{
	TArray<FUWProcInstr> Code;
	TArray<FString> VarNames;
	TArray<FUWProcValue> Constants;

	int32 FindVar(const FString& Name) const { return VarNames.IndexOfByPredicate([&](const FString& N) { return N.Equals(Name, ESearchCase::IgnoreCase); }); }
	bool IsEmpty() const { return Code.IsEmpty(); }
};

/** One assembly diagnostic. */
struct FUWProcError
{
	int32 Line = 0;
	FString Message;
	FString ToString() const { return FString::Printf(TEXT("line %d: %s"), Line, *Message); }
};
