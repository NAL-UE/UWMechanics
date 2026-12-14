// Copyright NALWorlds Team. All Rights Reserved.

#include "UWProcVM.h"

namespace UWProcVMPrivate
{
	constexpr int32 DestCounter = -2;
	constexpr int32 MaxInboxNames = 64;
	constexpr double TimeEpsilon = 1e-9;

	double Sanitize(double V)
	{
		return FMath::IsFinite(V) ? V : 0.0;
	}

	int64 ToInt(double V)
	{
		constexpr double Limit = 9.0e18;
		return int64(FMath::Clamp(V, -Limit, Limit));
	}
}

using namespace UWProcVMPrivate;

// ---------------------------------------------------------------------------------------------
// FUWProcValue

FString FUWProcValue::ToDisplayString() const
{
	if (bIsString) { return Str; }
	if (FMath::IsNearlyEqual(Num, FMath::RoundToDouble(Num), 1e-9) && FMath::Abs(Num) < 1e15)
	{
		return FString::Printf(TEXT("%lld"), int64(FMath::RoundToDouble(Num)));
	}
	FString S = FString::Printf(TEXT("%.6f"), Num);
	while (S.EndsWith(TEXT("0"))) { S.LeftChopInline(1); }
	if (S.EndsWith(TEXT("."))) { S.LeftChopInline(1); }
	return S;
}

bool FUWProcValue::StrictEquals(const FUWProcValue& Other) const
{
	if (bIsString != Other.bIsString) { return false; }
	return bIsString ? Str.Equals(Other.Str, ESearchCase::CaseSensitive) : Num == Other.Num;
}

// ---------------------------------------------------------------------------------------------
// FUWProcVM

void FUWProcVM::Load(TSharedPtr<const FUWProcProgram> InProgram, int32 InSeed)
{
	Program = MoveTemp(InProgram);
	Seed = InSeed;
	Reset();
}

void FUWProcVM::Reset()
{
	Vars.Reset();
	if (Program.IsValid())
	{
		Vars.SetNum(Program->VarNames.Num());
	}
	Inbox.Reset();
	LastSender.Reset();
	LastSignal.Reset();
	PrintBuffer.Reset();
	LastWarning.Reset();
	Rng.Initialize(Seed);
	PC = 0;
	bJumped = false;
	bHalted = false;
	Time = 0.0;
	WaitUntil = 0.0;
	Ticks = 0;
	TotalExecuted = 0;
	WarningCount = 0;
}

void FUWProcVM::PushSignal(const FString& Signal, const FString& SenderId, double Value, bool bBool)
{
	const FString Key = Signal.ToLower();
	FInboxEntry* Entry = Inbox.Find(Key);
	if (!Entry)
	{
		if (Inbox.Num() >= MaxInboxNames)
		{
			// A flood of distinct names cannot grow memory without bound; @signal/@sender still update.
			LastSignal = Signal.Left(UWProc::MaxStringLength);
			LastSender = SenderId.Left(UWProc::MaxStringLength);
			return;
		}
		Entry = &Inbox.Add(Key);
	}
	Entry->Value = Sanitize(Value);
	Entry->bBool = bBool;
	Entry->Count = FMath::Min(Entry->Count + 1, MAX_int32 - 1);
	Entry->bFresh = true;
	LastSignal = Signal.Left(UWProc::MaxStringLength);
	LastSender = SenderId.Left(UWProc::MaxStringLength);
}

bool FUWProcVM::GetVariable(const FString& Name, FUWProcValue& Out) const
{
	if (!Program.IsValid()) { return false; }
	const int32 Idx = Program->FindVar(Name);
	if (!Vars.IsValidIndex(Idx)) { return false; }
	Out = Vars[Idx];
	return true;
}

TArray<TPair<FString, FUWProcValue>> FUWProcVM::GetVariables() const
{
	TArray<TPair<FString, FUWProcValue>> Out;
	if (!Program.IsValid()) { return Out; }
	for (int32 i = 0; i < Program->VarNames.Num() && i < Vars.Num(); ++i)
	{
		Out.Emplace(Program->VarNames[i], Vars[i]);
	}
	return Out;
}

void FUWProcVM::Warn(int32 Line, const FString& Message)
{
	WarningCount = FMath::Min(WarningCount + 1, MAX_int32 - 1);
	LastWarning = FString::Printf(TEXT("line %d: %s"), Line, *Message);
}

FUWProcValue FUWProcVM::Read(const FUWProcOperand& O, IUWProcHost& Host) const
{
	switch (O.Kind)
	{
	case FUWProcOperand::EKind::Var:
		return Vars.IsValidIndex(O.Index) ? Vars[O.Index] : FUWProcValue();
	case FUWProcOperand::EKind::Const:
		return Program->Constants.IsValidIndex(O.Index) ? Program->Constants[O.Index] : FUWProcValue();
	case FUWProcOperand::EKind::Builtin:
		switch (EUWProcBuiltin(O.Index))
		{
		case EUWProcBuiltin::Counter: return FUWProcValue(double(PC + 1));
		case EUWProcBuiltin::Time:    return FUWProcValue(Time);
		case EUWProcBuiltin::Tick:    return FUWProcValue(double(Ticks));
		case EUWProcBuiltin::Ipt:     return FUWProcValue(double(CurrentIpt));
		case EUWProcBuiltin::Links:   return FUWProcValue(double(Host.NumLinks()));
		case EUWProcBuiltin::Sender:  return FUWProcValue(LastSender);
		case EUWProcBuiltin::Signal:  return FUWProcValue(LastSignal);
		case EUWProcBuiltin::Pi:      return FUWProcValue(UE_DOUBLE_PI);
		case EUWProcBuiltin::E:       return FUWProcValue(UE_DOUBLE_EULERS_NUMBER);
		case EUWProcBuiltin::This:    return FUWProcValue(Host.GetThisId());
		}
		return FUWProcValue();
	default:
		return FUWProcValue();
	}
}

void FUWProcVM::Write(int32 Dest, const FUWProcValue& V)
{
	if (Dest == UWProcVMPrivate::DestCounter)
	{
		const int32 N = Program->Code.Num();
		const int64 Target = ToInt(V.AsNumber());
		PC = (Target < 0 || Target >= N) ? 0 : int32(Target);
		bJumped = true;
		return;
	}
	if (Vars.IsValidIndex(Dest))
	{
		Vars[Dest] = V.bIsString ? FUWProcValue(V.Str) : FUWProcValue(Sanitize(V.Num));
	}
}

FUWProcValue FUWProcVM::Math(EUWProcMath M, const FUWProcValue& A, const FUWProcValue& B)
{
	const double a = A.AsNumber();
	const double b = B.AsNumber();
	auto Bool = [](bool v) { return FUWProcValue(v ? 1.0 : 0.0); };
	const bool bBothStrings = A.bIsString && B.bIsString;
	const bool bLooseEq = bBothStrings ? A.Str.Equals(B.Str, ESearchCase::CaseSensitive) : a == b;

	switch (M)
	{
	case EUWProcMath::Add:
		if (A.bIsString || B.bIsString)
		{
			return FUWProcValue((A.ToDisplayString() + B.ToDisplayString()).Left(UWProc::MaxStringLength));
		}
		return FUWProcValue(Sanitize(a + b));
	case EUWProcMath::Sub:  return FUWProcValue(Sanitize(a - b));
	case EUWProcMath::Mul:  return FUWProcValue(Sanitize(a * b));
	case EUWProcMath::Div:  return FUWProcValue(b == 0.0 ? 0.0 : Sanitize(a / b));
	case EUWProcMath::IDiv: return FUWProcValue(b == 0.0 ? 0.0 : Sanitize(FMath::FloorToDouble(a / b)));
	case EUWProcMath::Mod:  return FUWProcValue(b == 0.0 ? 0.0 : Sanitize(FMath::Fmod(a, b)));
	case EUWProcMath::Pow:  return FUWProcValue(Sanitize(FMath::Pow(a, b)));
	case EUWProcMath::Min:  return FUWProcValue(FMath::Min(a, b));
	case EUWProcMath::Max:  return FUWProcValue(FMath::Max(a, b));
	case EUWProcMath::And:  return FUWProcValue(double(ToInt(a) & ToInt(b)));
	case EUWProcMath::Or:   return FUWProcValue(double(ToInt(a) | ToInt(b)));
	case EUWProcMath::Xor:  return FUWProcValue(double(ToInt(a) ^ ToInt(b)));
	case EUWProcMath::Shl:  return FUWProcValue(double(ToInt(a) << FMath::Clamp<int64>(ToInt(b), 0, 62)));
	case EUWProcMath::Shr:  return FUWProcValue(double(ToInt(a) >> FMath::Clamp<int64>(ToInt(b), 0, 62)));
	case EUWProcMath::LAnd: return Bool(A.IsTruthy() && B.IsTruthy());
	case EUWProcMath::LOr:  return Bool(A.IsTruthy() || B.IsTruthy());
	case EUWProcMath::Eq:   return Bool(bLooseEq);
	case EUWProcMath::Ne:   return Bool(!bLooseEq);
	case EUWProcMath::Lt:   return Bool(a < b);
	case EUWProcMath::Le:   return Bool(a <= b);
	case EUWProcMath::Gt:   return Bool(a > b);
	case EUWProcMath::Ge:   return Bool(a >= b);
	case EUWProcMath::StrictEq: return Bool(A.StrictEquals(B));
	case EUWProcMath::Not:  return Bool(!A.IsTruthy());
	case EUWProcMath::Neg:  return FUWProcValue(-a);
	case EUWProcMath::Abs:  return FUWProcValue(FMath::Abs(a));
	case EUWProcMath::Floor: return FUWProcValue(FMath::FloorToDouble(a));
	case EUWProcMath::Ceil: return FUWProcValue(FMath::CeilToDouble(a));
	case EUWProcMath::Round: return FUWProcValue(FMath::RoundToDouble(a));
	case EUWProcMath::Sqrt: return FUWProcValue(a < 0.0 ? 0.0 : FMath::Sqrt(a));
	case EUWProcMath::Sin:  return FUWProcValue(Sanitize(FMath::Sin(FMath::DegreesToRadians(a))));
	case EUWProcMath::Cos:  return FUWProcValue(Sanitize(FMath::Cos(FMath::DegreesToRadians(a))));
	case EUWProcMath::Tan:  return FUWProcValue(Sanitize(FMath::Tan(FMath::DegreesToRadians(a))));
	case EUWProcMath::Log:  return FUWProcValue(a <= 0.0 ? 0.0 : FMath::Loge(a));
	case EUWProcMath::Rand: return FUWProcValue(a <= 0.0 ? 0.0 : double(Rng.GetFraction()) * a);
	case EUWProcMath::Len:  return FUWProcValue(double(A.ToDisplayString().Len()));
	}
	return FUWProcValue();
}

bool FUWProcVM::Compare(EUWProcCond C, const FUWProcValue& A, const FUWProcValue& B) const
{
	const double a = A.AsNumber();
	const double b = B.AsNumber();
	const bool bLooseEq = (A.bIsString && B.bIsString) ? A.Str.Equals(B.Str, ESearchCase::CaseSensitive) : a == b;
	switch (C)
	{
	case EUWProcCond::Always:   return true;
	case EUWProcCond::Eq:       return bLooseEq;
	case EUWProcCond::Ne:       return !bLooseEq;
	case EUWProcCond::Lt:       return a < b;
	case EUWProcCond::Le:       return a <= b;
	case EUWProcCond::Gt:       return a > b;
	case EUWProcCond::Ge:       return a >= b;
	case EUWProcCond::StrictEq: return A.StrictEquals(B);
	}
	return false;
}

FUWProcTickResult FUWProcVM::Tick(IUWProcHost& Host, float DeltaSeconds, int32 InstructionsPerTick)
{
	FUWProcTickResult Result;
	if (!Program.IsValid() || Program->Code.IsEmpty())
	{
		Result.bHalted = true;
		return Result;
	}

	Time += FMath::Max(0.0, double(DeltaSeconds));
	++Ticks;
	CurrentIpt = FMath::Clamp(InstructionsPerTick, 1, UWProc::MaxInstructionsPerTick);

	if (bHalted)
	{
		Result.bHalted = true;
		return Result;
	}
	if (Time + TimeEpsilon < WaitUntil)
	{
		Result.bWaiting = true;
		return Result;
	}

	const TArray<FUWProcInstr>& Code = Program->Code;
	bool bYield = false;
	while (Result.Executed < CurrentIpt && !bYield)
	{
		if (PC < 0 || PC >= Code.Num())
		{
			PC = 0; // falling off the end restarts the program
		}
		const FUWProcInstr& I = Code[PC];
		bJumped = false;
		++Result.Executed;

		switch (I.Op)
		{
		case EUWProcOp::Set:
			Write(I.Dest, Read(I.A, Host));
			break;
		case EUWProcOp::Op:
			Write(I.Dest, Math(EUWProcMath(I.Sub), Read(I.A, Host), Read(I.B, Host)));
			break;
		case EUWProcOp::Jump:
			if (Compare(EUWProcCond(I.Sub), Read(I.A, Host), Read(I.B, Host)))
			{
				PC = I.Dest >= Code.Num() ? 0 : I.Dest;
				bJumped = true;
			}
			break;
		case EUWProcOp::Wait:
		{
			const double Secs = FMath::Max(0.0, Read(I.A, Host).AsNumber());
			WaitUntil = Time + Secs;
			bYield = true;
			break;
		}
		case EUWProcOp::Yield:
			bYield = true;
			break;
		case EUWProcOp::End:
			PC = 0;
			bJumped = true;
			bYield = true;
			break;
		case EUWProcOp::Stop:
			bHalted = true;
			bYield = true;
			break;
		case EUWProcOp::Noop:
			break;
		case EUWProcOp::Print:
			if (PrintBuffer.Len() < UWProc::MaxPrintBuffer)
			{
				PrintBuffer += Read(I.A, Host).ToDisplayString();
				PrintBuffer.LeftInline(UWProc::MaxPrintBuffer);
			}
			break;
		case EUWProcOp::PrintFlush:
			Host.PrintFlush(PrintBuffer);
			PrintBuffer.Reset();
			break;
		case EUWProcOp::Sensor:
		{
			const FUWProcValue Ref = Read(I.A, Host);
			const int32 Link = Host.ResolveLink(Ref);
			FUWProcValue Out(0.0);
			if (Link == INDEX_NONE)
			{
				// @exists is how a program probes; everything else on a missing link is a warning.
				if (EUWProcSensor(I.Sub) != EUWProcSensor::Exists)
				{
					Warn(I.Line, FString::Printf(TEXT("sensor: no link '%s'"), *Ref.ToDisplayString()));
				}
			}
			else if (!Host.Sensor(Link, EUWProcSensor(I.Sub), Out))
			{
				Out = FUWProcValue(0.0);
			}
			Write(I.Dest, Out);
			break;
		}
		case EUWProcOp::Control:
		{
			const FUWProcValue Ref = Read(I.A, Host);
			const int32 Link = Host.ResolveLink(Ref);
			if (Link == INDEX_NONE || !Host.Control(Link, EUWProcControl(I.Sub)))
			{
				Warn(I.Line, FString::Printf(TEXT("control: cannot reach link '%s'"), *Ref.ToDisplayString()));
			}
			break;
		}
		case EUWProcOp::Send:
		{
			const FString Name = Read(I.A, Host).ToDisplayString();
			const double Value = I.B.Kind == FUWProcOperand::EKind::None ? 1.0 : Read(I.B, Host).AsNumber();
			const bool bBool = I.C.Kind == FUWProcOperand::EKind::None ? Value != 0.0 : Read(I.C, Host).IsTruthy();
			if (Name.IsEmpty())
			{
				Warn(I.Line, TEXT("send: empty signal name"));
			}
			else
			{
				Host.Send(Name, Value, bBool);
			}
			break;
		}
		case EUWProcOp::SendTo:
		{
			const FUWProcValue Ref = Read(I.A, Host);
			const FString Name = Read(I.B, Host).ToDisplayString();
			const double Value = I.C.Kind == FUWProcOperand::EKind::None ? 1.0 : Read(I.C, Host).AsNumber();
			const bool bBool = I.D.Kind == FUWProcOperand::EKind::None ? Value != 0.0 : Read(I.D, Host).IsTruthy();
			const int32 Link = Host.ResolveLink(Ref);
			if (Name.IsEmpty() || Link == INDEX_NONE || !Host.SendTo(Link, Name, Value, bBool))
			{
				Warn(I.Line, FString::Printf(TEXT("sendto: cannot reach link '%s'"), *Ref.ToDisplayString()));
			}
			break;
		}
		case EUWProcOp::Emit:
		{
			const FString Channel = Read(I.A, Host).ToDisplayString();
			const double Value = I.B.Kind == FUWProcOperand::EKind::None ? 1.0 : Read(I.B, Host).AsNumber();
			if (!Host.Emit(Channel, Value))
			{
				Warn(I.Line, FString::Printf(TEXT("emit: '%s' is not a registered gameplay tag"), *Channel));
			}
			break;
		}
		case EUWProcOp::Recv:
		{
			const FString Key = Read(I.A, Host).ToDisplayString().ToLower();
			FInboxEntry* Entry = Inbox.Find(Key);
			double Out = 0.0;
			if (Entry)
			{
				switch (EUWProcRecv(I.Sub))
				{
				case EUWProcRecv::Value: Out = Entry->Value; break;
				case EUWProcRecv::Bool:  Out = Entry->bBool ? 1.0 : 0.0; break;
				case EUWProcRecv::Count: Out = double(Entry->Count); break;
				case EUWProcRecv::Fresh: Out = Entry->bFresh ? 1.0 : 0.0; Entry->bFresh = false; break;
				}
			}
			Write(I.Dest, FUWProcValue(Out));
			break;
		}
		}

		if (!bJumped && !bHalted)
		{
			++PC;
		}
	}

	TotalExecuted += Result.Executed;
	Result.bHalted = bHalted;
	Result.bWaiting = Time + TimeEpsilon < WaitUntil;
	return Result;
}
