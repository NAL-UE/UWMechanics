// Copyright NALWorlds Team. All Rights Reserved.

#include "UWProcAssembler.h"

namespace UWProcAsmPrivate
{
	constexpr int32 MaxErrors = 20;
	/** Dest index meaning "write @counter" (computed jump). */
	constexpr int32 DestCounter = -2;

	struct FToken
	{
		FString Text;
		bool bQuoted = false;
	};

	struct FStatement
	{
		TArray<FToken> Tokens;
		int32 Line = 0;
	};

	struct FNamePair { const TCHAR* Name; uint8 Value; };

	const FNamePair MathNames[] = {
		{ TEXT("add"), uint8(EUWProcMath::Add) }, { TEXT("+"), uint8(EUWProcMath::Add) },
		{ TEXT("sub"), uint8(EUWProcMath::Sub) }, { TEXT("-"), uint8(EUWProcMath::Sub) },
		{ TEXT("mul"), uint8(EUWProcMath::Mul) }, { TEXT("*"), uint8(EUWProcMath::Mul) },
		{ TEXT("div"), uint8(EUWProcMath::Div) }, { TEXT("/"), uint8(EUWProcMath::Div) },
		{ TEXT("idiv"), uint8(EUWProcMath::IDiv) }, { TEXT("//"), uint8(EUWProcMath::IDiv) },
		{ TEXT("mod"), uint8(EUWProcMath::Mod) }, { TEXT("%"), uint8(EUWProcMath::Mod) },
		{ TEXT("pow"), uint8(EUWProcMath::Pow) }, { TEXT("^"), uint8(EUWProcMath::Pow) },
		{ TEXT("min"), uint8(EUWProcMath::Min) }, { TEXT("max"), uint8(EUWProcMath::Max) },
		{ TEXT("and"), uint8(EUWProcMath::And) }, { TEXT("or"), uint8(EUWProcMath::Or) },
		{ TEXT("xor"), uint8(EUWProcMath::Xor) }, { TEXT("shl"), uint8(EUWProcMath::Shl) },
		{ TEXT("shr"), uint8(EUWProcMath::Shr) },
		{ TEXT("land"), uint8(EUWProcMath::LAnd) }, { TEXT("&&"), uint8(EUWProcMath::LAnd) },
		{ TEXT("lor"), uint8(EUWProcMath::LOr) }, { TEXT("||"), uint8(EUWProcMath::LOr) },
		{ TEXT("eq"), uint8(EUWProcMath::Eq) }, { TEXT("equal"), uint8(EUWProcMath::Eq) }, { TEXT("=="), uint8(EUWProcMath::Eq) },
		{ TEXT("ne"), uint8(EUWProcMath::Ne) }, { TEXT("notequal"), uint8(EUWProcMath::Ne) }, { TEXT("!="), uint8(EUWProcMath::Ne) },
		{ TEXT("lt"), uint8(EUWProcMath::Lt) }, { TEXT("lessthan"), uint8(EUWProcMath::Lt) }, { TEXT("<"), uint8(EUWProcMath::Lt) },
		{ TEXT("le"), uint8(EUWProcMath::Le) }, { TEXT("lessthaneq"), uint8(EUWProcMath::Le) }, { TEXT("<="), uint8(EUWProcMath::Le) },
		{ TEXT("gt"), uint8(EUWProcMath::Gt) }, { TEXT("greaterthan"), uint8(EUWProcMath::Gt) }, { TEXT(">"), uint8(EUWProcMath::Gt) },
		{ TEXT("ge"), uint8(EUWProcMath::Ge) }, { TEXT("greaterthaneq"), uint8(EUWProcMath::Ge) }, { TEXT(">="), uint8(EUWProcMath::Ge) },
		{ TEXT("stricteq"), uint8(EUWProcMath::StrictEq) }, { TEXT("strictequal"), uint8(EUWProcMath::StrictEq) }, { TEXT("==="), uint8(EUWProcMath::StrictEq) },
		{ TEXT("not"), uint8(EUWProcMath::Not) }, { TEXT("!"), uint8(EUWProcMath::Not) },
		{ TEXT("neg"), uint8(EUWProcMath::Neg) }, { TEXT("abs"), uint8(EUWProcMath::Abs) },
		{ TEXT("floor"), uint8(EUWProcMath::Floor) }, { TEXT("ceil"), uint8(EUWProcMath::Ceil) },
		{ TEXT("round"), uint8(EUWProcMath::Round) }, { TEXT("sqrt"), uint8(EUWProcMath::Sqrt) },
		{ TEXT("sin"), uint8(EUWProcMath::Sin) }, { TEXT("cos"), uint8(EUWProcMath::Cos) },
		{ TEXT("tan"), uint8(EUWProcMath::Tan) }, { TEXT("log"), uint8(EUWProcMath::Log) },
		{ TEXT("rand"), uint8(EUWProcMath::Rand) }, { TEXT("len"), uint8(EUWProcMath::Len) },
	};

	const FNamePair CondNames[] = {
		{ TEXT("always"), uint8(EUWProcCond::Always) },
		{ TEXT("eq"), uint8(EUWProcCond::Eq) }, { TEXT("equal"), uint8(EUWProcCond::Eq) }, { TEXT("=="), uint8(EUWProcCond::Eq) },
		{ TEXT("ne"), uint8(EUWProcCond::Ne) }, { TEXT("notequal"), uint8(EUWProcCond::Ne) }, { TEXT("!="), uint8(EUWProcCond::Ne) },
		{ TEXT("lt"), uint8(EUWProcCond::Lt) }, { TEXT("lessthan"), uint8(EUWProcCond::Lt) }, { TEXT("<"), uint8(EUWProcCond::Lt) },
		{ TEXT("le"), uint8(EUWProcCond::Le) }, { TEXT("lessthaneq"), uint8(EUWProcCond::Le) }, { TEXT("<="), uint8(EUWProcCond::Le) },
		{ TEXT("gt"), uint8(EUWProcCond::Gt) }, { TEXT("greaterthan"), uint8(EUWProcCond::Gt) }, { TEXT(">"), uint8(EUWProcCond::Gt) },
		{ TEXT("ge"), uint8(EUWProcCond::Ge) }, { TEXT("greaterthaneq"), uint8(EUWProcCond::Ge) }, { TEXT(">="), uint8(EUWProcCond::Ge) },
		{ TEXT("stricteq"), uint8(EUWProcCond::StrictEq) }, { TEXT("strictequal"), uint8(EUWProcCond::StrictEq) }, { TEXT("==="), uint8(EUWProcCond::StrictEq) },
	};

	const FNamePair SensorNames[] = {
		{ TEXT("exists"), uint8(EUWProcSensor::Exists) }, { TEXT("active"), uint8(EUWProcSensor::Active) },
		{ TEXT("state"), uint8(EUWProcSensor::State) }, { TEXT("value"), uint8(EUWProcSensor::Value) },
		{ TEXT("bool"), uint8(EUWProcSensor::Bool) }, { TEXT("count"), uint8(EUWProcSensor::Count) },
		{ TEXT("x"), uint8(EUWProcSensor::X) }, { TEXT("y"), uint8(EUWProcSensor::Y) }, { TEXT("z"), uint8(EUWProcSensor::Z) },
		{ TEXT("connections"), uint8(EUWProcSensor::Connections) }, { TEXT("id"), uint8(EUWProcSensor::Id) },
	};

	const FNamePair ControlNames[] = {
		{ TEXT("activate"), uint8(EUWProcControl::Activate) }, { TEXT("deactivate"), uint8(EUWProcControl::Deactivate) },
		{ TEXT("toggle"), uint8(EUWProcControl::Toggle) }, { TEXT("reset"), uint8(EUWProcControl::Reset) },
		{ TEXT("disable"), uint8(EUWProcControl::Disable) },
	};

	const FNamePair RecvNames[] = {
		{ TEXT("value"), uint8(EUWProcRecv::Value) }, { TEXT("bool"), uint8(EUWProcRecv::Bool) },
		{ TEXT("count"), uint8(EUWProcRecv::Count) }, { TEXT("fresh"), uint8(EUWProcRecv::Fresh) },
	};

	const FNamePair BuiltinNames[] = {
		{ TEXT("counter"), uint8(EUWProcBuiltin::Counter) }, { TEXT("time"), uint8(EUWProcBuiltin::Time) },
		{ TEXT("tick"), uint8(EUWProcBuiltin::Tick) }, { TEXT("ipt"), uint8(EUWProcBuiltin::Ipt) },
		{ TEXT("links"), uint8(EUWProcBuiltin::Links) }, { TEXT("sender"), uint8(EUWProcBuiltin::Sender) },
		{ TEXT("signal"), uint8(EUWProcBuiltin::Signal) }, { TEXT("pi"), uint8(EUWProcBuiltin::Pi) },
		{ TEXT("e"), uint8(EUWProcBuiltin::E) }, { TEXT("this"), uint8(EUWProcBuiltin::This) },
	};

	template<int32 N>
	bool Lookup(const FNamePair (&Table)[N], FString Name, uint8& Out)
	{
		Name.RemoveFromStart(TEXT("@"));
		for (const FNamePair& P : Table)
		{
			if (Name.Equals(P.Name, ESearchCase::IgnoreCase))
			{
				Out = P.Value;
				return true;
			}
		}
		return false;
	}

	template<int32 N>
	const TCHAR* ReverseLookup(const FNamePair (&Table)[N], uint8 Value)
	{
		for (const FNamePair& P : Table)
		{
			if (P.Value == Value && FChar::IsAlpha(P.Name[0])) { return P.Name; }
		}
		return TEXT("?");
	}

	bool IsIdentifier(const FString& S)
	{
		if (S.IsEmpty() || !(FChar::IsAlpha(S[0]) || S[0] == TEXT('_'))) { return false; }
		for (TCHAR C : S)
		{
			if (!(FChar::IsAlnum(C) || C == TEXT('_') || C == TEXT('.'))) { return false; }
		}
		return true;
	}

	bool TryParseNumber(const FString& S, double& Out)
	{
		if (S.IsEmpty()) { return false; }
		int32 i = 0;
		bool bNeg = false;
		if (S[i] == TEXT('-') || S[i] == TEXT('+')) { bNeg = S[i] == TEXT('-'); ++i; }
		if (i >= S.Len()) { return false; }
		if (S.Len() - i > 2 && S[i] == TEXT('0') && (S[i + 1] == TEXT('x') || S[i + 1] == TEXT('X')))
		{
			uint64 V = 0;
			for (int32 j = i + 2; j < S.Len(); ++j)
			{
				if (!FChar::IsHexDigit(S[j]) || j - i - 2 >= 15) { return false; }
				V = V * 16 + FParse::HexDigit(S[j]);
			}
			Out = bNeg ? -double(V) : double(V);
			return true;
		}
		int32 Digits = 0;
		while (i < S.Len() && FChar::IsDigit(S[i])) { ++i; ++Digits; }
		if (i < S.Len() && S[i] == TEXT('.'))
		{
			++i;
			while (i < S.Len() && FChar::IsDigit(S[i])) { ++i; ++Digits; }
		}
		if (Digits == 0) { return false; }
		if (i < S.Len() && (S[i] == TEXT('e') || S[i] == TEXT('E')))
		{
			++i;
			if (i < S.Len() && (S[i] == TEXT('-') || S[i] == TEXT('+'))) { ++i; }
			int32 ExpDigits = 0;
			while (i < S.Len() && FChar::IsDigit(S[i])) { ++i; ++ExpDigits; }
			if (ExpDigits == 0) { return false; }
		}
		if (i != S.Len()) { return false; }
		Out = FCString::Atod(*S);
		return FMath::IsFinite(Out);
	}

	/** Splits source into statements; reports unterminated strings. */
	void Tokenize(const FString& Source, TArray<FStatement>& Out, TArray<FUWProcError>& Errors)
	{
		TArray<FString> Lines;
		Source.ParseIntoArrayLines(Lines, false);
		for (int32 LineIdx = 0; LineIdx < Lines.Num(); ++LineIdx)
		{
			const FString& L = Lines[LineIdx];
			FStatement Cur;
			Cur.Line = LineIdx + 1;
			FString Tok;
			bool bInTok = false;
			int32 i = 0;
			auto Flush = [&]()
			{
				if (bInTok) { Cur.Tokens.Add({ Tok, false }); Tok.Reset(); bInTok = false; }
			};
			auto EndStatement = [&]()
			{
				Flush();
				if (!Cur.Tokens.IsEmpty()) { Out.Add(MoveTemp(Cur)); }
				Cur = FStatement();
				Cur.Line = LineIdx + 1;
			};
			while (i < L.Len())
			{
				const TCHAR C = L[i];
				if (C == TEXT('#')) { break; }
				if (C == TEXT(';')) { EndStatement(); ++i; continue; }
				if (FChar::IsWhitespace(C)) { Flush(); ++i; continue; }
				if (C == TEXT('"') && !bInTok)
				{
					FString Str;
					++i;
					bool bClosed = false;
					while (i < L.Len())
					{
						const TCHAR D = L[i];
						if (D == TEXT('\\') && i + 1 < L.Len())
						{
							const TCHAR Esc = L[i + 1];
							Str.AppendChar(Esc == TEXT('n') ? TEXT('\n') : Esc == TEXT('t') ? TEXT('\t') : Esc);
							i += 2;
							continue;
						}
						if (D == TEXT('"')) { bClosed = true; ++i; break; }
						Str.AppendChar(D);
						++i;
					}
					if (!bClosed)
					{
						Errors.Add({ LineIdx + 1, TEXT("unterminated string") });
					}
					if (Str.Len() > UWProc::MaxStringLength)
					{
						Errors.Add({ LineIdx + 1, FString::Printf(TEXT("string longer than %d characters"), UWProc::MaxStringLength) });
					}
					Cur.Tokens.Add({ Str, true });
					continue;
				}
				Tok.AppendChar(C);
				bInTok = true;
				++i;
			}
			EndStatement();
		}
	}

	class FBuilder
	{
	public:
		FUWProcProgram& P;
		TArray<FUWProcError>& Errors;
		int32 Line = 0;

		FBuilder(FUWProcProgram& InP, TArray<FUWProcError>& InErrors) : P(InP), Errors(InErrors) {}

		void Error(const FString& Msg) { Errors.Add({ Line, Msg }); }

		int32 Var(const FString& Name)
		{
			const int32 Found = P.FindVar(Name);
			if (Found != INDEX_NONE) { return Found; }
			if (P.VarNames.Num() >= UWProc::MaxVariables)
			{
				Error(FString::Printf(TEXT("too many variables (max %d)"), UWProc::MaxVariables));
				return INDEX_NONE;
			}
			return P.VarNames.Add(Name.ToLower());
		}

		FUWProcOperand Const(const FUWProcValue& V)
		{
			FUWProcOperand O;
			O.Kind = FUWProcOperand::EKind::Const;
			O.Index = P.Constants.Add(V);
			return O;
		}

		FUWProcOperand Value(const FToken& T)
		{
			if (T.bQuoted) { return Const(FUWProcValue(T.Text)); }
			double Num = 0.0;
			if (TryParseNumber(T.Text, Num)) { return Const(FUWProcValue(Num)); }
			if (T.Text.Equals(TEXT("true"), ESearchCase::IgnoreCase)) { return Const(FUWProcValue(1.0)); }
			if (T.Text.Equals(TEXT("false"), ESearchCase::IgnoreCase) || T.Text.Equals(TEXT("null"), ESearchCase::IgnoreCase))
			{
				return Const(FUWProcValue(0.0));
			}
			if (T.Text.StartsWith(TEXT("@")))
			{
				uint8 B = 0;
				if (!Lookup(BuiltinNames, T.Text, B))
				{
					Error(FString::Printf(TEXT("unknown built-in '%s'"), *T.Text));
					return {};
				}
				FUWProcOperand O;
				O.Kind = FUWProcOperand::EKind::Builtin;
				O.Index = B;
				return O;
			}
			// link0 .. link31 name the processor's link slots.
			if (T.Text.StartsWith(TEXT("link"), ESearchCase::IgnoreCase) && T.Text.Len() > 4)
			{
				const FString Digits = T.Text.Mid(4);
				if (Digits.IsNumeric() && !Digits.Contains(TEXT(".")) && !Digits.Contains(TEXT("-")))
				{
					const int32 Slot = FCString::Atoi(*Digits);
					if (Slot >= 0 && Slot < UWProc::MaxLinks) { return Const(FUWProcValue(double(Slot))); }
					Error(FString::Printf(TEXT("'%s': link slots are link0..link%d"), *T.Text, UWProc::MaxLinks - 1));
					return {};
				}
			}
			if (T.Text.StartsWith(TEXT("$")) && IsIdentifier(T.Text.Mid(1)))
			{
				return VarOperand(T.Text.Mid(1));
			}
			if (IsIdentifier(T.Text)) { return VarOperand(T.Text); }
			Error(FString::Printf(TEXT("'%s' is not a number, string, variable or built-in"), *T.Text));
			return {};
		}

		FUWProcOperand VarOperand(const FString& Name)
		{
			FUWProcOperand O;
			O.Kind = FUWProcOperand::EKind::Var;
			O.Index = Var(Name);
			return O;
		}

		/** A signal / channel name: bare words are literal names; `$var` reads a variable. */
		FUWProcOperand Name(const FToken& T)
		{
			if (!T.bQuoted && !T.Text.StartsWith(TEXT("$")) && !T.Text.StartsWith(TEXT("@")) && IsIdentifier(T.Text))
			{
				return Const(FUWProcValue(T.Text));
			}
			return Value(T);
		}

		int32 Dest(const FToken& T)
		{
			if (!T.bQuoted && T.Text.Equals(TEXT("@counter"), ESearchCase::IgnoreCase)) { return DestCounter; }
			if (T.bQuoted || !IsIdentifier(T.Text) || T.Text.Equals(TEXT("true"), ESearchCase::IgnoreCase)
				|| T.Text.Equals(TEXT("false"), ESearchCase::IgnoreCase) || T.Text.Equals(TEXT("null"), ESearchCase::IgnoreCase))
			{
				Error(FString::Printf(TEXT("'%s' cannot be assigned to"), *T.Text));
				return INDEX_NONE;
			}
			return Var(T.Text);
		}
	};
}

using namespace UWProcAsmPrivate;

bool FUWProcAssembler::Assemble(const FString& Source, FUWProcProgram& OutProgram, TArray<FUWProcError>& OutErrors)
{
	OutProgram = FUWProcProgram();
	OutErrors.Reset();

	if (Source.Len() > UWProc::MaxSourceLength)
	{
		OutErrors.Add({ 0, FString::Printf(TEXT("program text longer than %d characters"), UWProc::MaxSourceLength) });
		return false;
	}

	TArray<FStatement> Statements;
	Tokenize(Source, Statements, OutErrors);

	FBuilder B(OutProgram, OutErrors);
	TMap<FString, int32> Labels;
	struct FPendingJump { int32 Instr; FString Label; int32 Line; };
	TArray<FPendingJump> Pending;

	for (FStatement& S : Statements)
	{
		if (OutErrors.Num() >= MaxErrors) { break; }
		B.Line = S.Line;
		TArray<FToken>& T = S.Tokens;

		// Leading labels: "loop:" (possibly followed by an instruction on the same line).
		while (!T.IsEmpty() && !T[0].bQuoted && T[0].Text.Len() > 1 && T[0].Text.EndsWith(TEXT(":")))
		{
			const FString Label = T[0].Text.LeftChop(1).ToLower();
			if (!IsIdentifier(Label))
			{
				B.Error(FString::Printf(TEXT("bad label name '%s'"), *Label));
			}
			else if (Labels.Contains(Label))
			{
				B.Error(FString::Printf(TEXT("label '%s' defined twice"), *Label));
			}
			else
			{
				Labels.Add(Label, OutProgram.Code.Num());
			}
			T.RemoveAt(0);
		}
		if (T.IsEmpty()) { continue; }

		const FString Mnemonic = T[0].Text.ToLower();
		const int32 Argc = T.Num() - 1;
		auto Need = [&](int32 Min, int32 Max, const TCHAR* Usage) -> bool
		{
			if (Argc < Min || Argc > Max)
			{
				B.Error(FString::Printf(TEXT("usage: %s"), Usage));
				return false;
			}
			return true;
		};

		if (OutProgram.Code.Num() >= UWProc::MaxInstructions)
		{
			B.Error(FString::Printf(TEXT("program longer than %d instructions"), UWProc::MaxInstructions));
			break;
		}

		FUWProcInstr I;
		I.Line = S.Line;
		bool bOk = true;

		if (Mnemonic == TEXT("set"))
		{
			bOk = Need(2, 2, TEXT("set <var> <value>"));
			if (bOk) { I.Op = EUWProcOp::Set; I.Dest = B.Dest(T[1]); I.A = B.Value(T[2]); }
		}
		else if (Mnemonic == TEXT("op"))
		{
			bOk = Need(3, 4, TEXT("op <operation> <var> <a> [b]"));
			uint8 M = 0;
			if (bOk && !Lookup(MathNames, T[1].Text, M))
			{
				B.Error(FString::Printf(TEXT("unknown operation '%s'"), *T[1].Text));
				bOk = false;
			}
			if (bOk)
			{
				const bool bUnary = M >= uint8(EUWProcMath::Not);
				if (!bUnary && Argc != 4)
				{
					B.Error(FString::Printf(TEXT("'%s' needs two operands"), *T[1].Text));
					bOk = false;
				}
				else
				{
					I.Op = EUWProcOp::Op;
					I.Sub = M;
					I.Dest = B.Dest(T[2]);
					I.A = B.Value(T[3]);
					if (Argc == 4) { I.B = B.Value(T[4]); }
				}
			}
		}
		else if (Mnemonic == TEXT("jump"))
		{
			bOk = Need(2, 4, TEXT("jump <label|index> <always|eq|ne|lt|le|gt|ge|stricteq> [a b]"));
			uint8 Cond = 0;
			if (bOk && !Lookup(CondNames, T[2].Text, Cond))
			{
				B.Error(FString::Printf(TEXT("unknown condition '%s'"), *T[2].Text));
				bOk = false;
			}
			if (bOk && Cond != uint8(EUWProcCond::Always) && Argc != 4)
			{
				B.Error(TEXT("a conditional jump needs two operands"));
				bOk = false;
			}
			if (bOk)
			{
				I.Op = EUWProcOp::Jump;
				I.Sub = Cond;
				if (Argc == 4) { I.A = B.Value(T[3]); I.B = B.Value(T[4]); }
				double Index = 0.0;
				if (!T[1].bQuoted && TryParseNumber(T[1].Text, Index))
				{
					I.Dest = int32(Index);
					if (Index < 0.0 || Index != double(I.Dest)) { B.Error(TEXT("jump index must be a non-negative integer")); }
				}
				else
				{
					Pending.Add({ OutProgram.Code.Num(), T[1].Text.ToLower(), S.Line });
				}
			}
		}
		else if (Mnemonic == TEXT("wait"))
		{
			bOk = Need(1, 1, TEXT("wait <seconds>"));
			if (bOk) { I.Op = EUWProcOp::Wait; I.A = B.Value(T[1]); }
		}
		else if (Mnemonic == TEXT("yield")) { bOk = Need(0, 0, TEXT("yield")); I.Op = EUWProcOp::Yield; }
		else if (Mnemonic == TEXT("end")) { bOk = Need(0, 0, TEXT("end")); I.Op = EUWProcOp::End; }
		else if (Mnemonic == TEXT("stop")) { bOk = Need(0, 0, TEXT("stop")); I.Op = EUWProcOp::Stop; }
		else if (Mnemonic == TEXT("noop")) { bOk = Need(0, 0, TEXT("noop")); I.Op = EUWProcOp::Noop; }
		else if (Mnemonic == TEXT("printflush")) { bOk = Need(0, 0, TEXT("printflush")); I.Op = EUWProcOp::PrintFlush; }
		else if (Mnemonic == TEXT("print"))
		{
			bOk = Need(1, 1, TEXT("print <value>"));
			if (bOk) { I.Op = EUWProcOp::Print; I.A = B.Value(T[1]); }
		}
		else if (Mnemonic == TEXT("sensor"))
		{
			bOk = Need(3, 3, TEXT("sensor <var> <link> <@exists|@active|@state|@value|@bool|@count|@x|@y|@z|@connections|@id>"));
			uint8 Prop = 0;
			if (bOk && !Lookup(SensorNames, T[3].Text, Prop))
			{
				B.Error(FString::Printf(TEXT("unknown sensor property '%s'"), *T[3].Text));
				bOk = false;
			}
			if (bOk) { I.Op = EUWProcOp::Sensor; I.Sub = Prop; I.Dest = B.Dest(T[1]); I.A = B.Value(T[2]); }
		}
		else if (Mnemonic == TEXT("control"))
		{
			bOk = Need(2, 2, TEXT("control <link> <activate|deactivate|toggle|reset|disable>"));
			uint8 Action = 0;
			if (bOk && !Lookup(ControlNames, T[2].Text, Action))
			{
				B.Error(FString::Printf(TEXT("unknown control action '%s'"), *T[2].Text));
				bOk = false;
			}
			if (bOk) { I.Op = EUWProcOp::Control; I.Sub = Action; I.A = B.Value(T[1]); }
		}
		else if (Mnemonic == TEXT("send"))
		{
			bOk = Need(1, 3, TEXT("send <signal> [value] [bool]"));
			if (bOk)
			{
				I.Op = EUWProcOp::Send;
				I.A = B.Name(T[1]);
				if (Argc >= 2) { I.B = B.Value(T[2]); }
				if (Argc >= 3) { I.C = B.Value(T[3]); }
			}
		}
		else if (Mnemonic == TEXT("sendto"))
		{
			bOk = Need(2, 4, TEXT("sendto <link> <signal> [value] [bool]"));
			if (bOk)
			{
				I.Op = EUWProcOp::SendTo;
				I.A = B.Value(T[1]);
				I.B = B.Name(T[2]);
				if (Argc >= 3) { I.C = B.Value(T[3]); }
				if (Argc >= 4) { I.D = B.Value(T[4]); }
			}
		}
		else if (Mnemonic == TEXT("emit"))
		{
			bOk = Need(1, 2, TEXT("emit <UW.Tag.Channel> [value]"));
			if (bOk)
			{
				I.Op = EUWProcOp::Emit;
				I.A = T[1].bQuoted || !T[1].Text.StartsWith(TEXT("$")) ? B.Const(FUWProcValue(T[1].Text)) : B.Value(T[1]);
				if (Argc >= 2) { I.B = B.Value(T[2]); }
			}
		}
		else if (Mnemonic == TEXT("recv"))
		{
			bOk = Need(2, 3, TEXT("recv <var> <signal> [@value|@bool|@count|@fresh]"));
			uint8 Field = uint8(EUWProcRecv::Value);
			if (bOk && Argc == 3 && !Lookup(RecvNames, T[3].Text, Field))
			{
				B.Error(FString::Printf(TEXT("unknown recv field '%s'"), *T[3].Text));
				bOk = false;
			}
			if (bOk) { I.Op = EUWProcOp::Recv; I.Sub = Field; I.Dest = B.Dest(T[1]); I.A = B.Name(T[2]); }
		}
		else
		{
			B.Error(FString::Printf(TEXT("unknown instruction '%s'"), *T[0].Text));
			bOk = false;
		}

		if (bOk)
		{
			OutProgram.Code.Add(I);
		}
	}

	for (const FPendingJump& J : Pending)
	{
		if (const int32* Target = Labels.Find(J.Label))
		{
			OutProgram.Code[J.Instr].Dest = *Target;
		}
		else
		{
			OutErrors.Add({ J.Line, FString::Printf(TEXT("unknown label '%s'"), *J.Label) });
		}
	}
	for (const FUWProcInstr& I : OutProgram.Code)
	{
		// Unresolved labels (Dest < 0) were reported above. Index == Code.Num() is allowed: it wraps
		// to 0 exactly like falling off the end.
		if (I.Op == EUWProcOp::Jump && I.Dest > OutProgram.Code.Num())
		{
			OutErrors.Add({ I.Line, FString::Printf(TEXT("jump target %d is outside the program"), I.Dest) });
		}
	}

	if (OutErrors.Num() > MaxErrors)
	{
		OutErrors.SetNum(MaxErrors);
	}
	OutErrors.Sort([](const FUWProcError& A, const FUWProcError& B) { return A.Line < B.Line; });
	if (!OutErrors.IsEmpty())
	{
		OutProgram = FUWProcProgram();
		return false;
	}
	return true;
}

FString FUWProcAssembler::AssembleWithMessage(const FString& Source, FUWProcProgram& OutProgram)
{
	TArray<FUWProcError> Errors;
	if (Assemble(Source, OutProgram, Errors)) { return FString(); }
	return Errors.IsEmpty() ? FString(TEXT("assembly failed")) : Errors[0].ToString();
}

FString FUWProcAssembler::Disassemble(const FUWProcProgram& P)
{
	auto Operand = [&P](const FUWProcOperand& O) -> FString
	{
		switch (O.Kind)
		{
		case FUWProcOperand::EKind::Var:
			return P.VarNames.IsValidIndex(O.Index) ? P.VarNames[O.Index] : TEXT("?");
		case FUWProcOperand::EKind::Const:
		{
			if (!P.Constants.IsValidIndex(O.Index)) { return TEXT("?"); }
			const FUWProcValue& V = P.Constants[O.Index];
			return V.bIsString ? FString::Printf(TEXT("\"%s\""), *V.Str.ReplaceCharWithEscapedChar()) : V.ToDisplayString();
		}
		case FUWProcOperand::EKind::Builtin:
			return FString(TEXT("@")) + ReverseLookup(BuiltinNames, uint8(O.Index));
		default:
			return FString();
		}
	};
	auto Dest = [&P](int32 D) -> FString
	{
		if (D == DestCounter) { return TEXT("@counter"); }
		return P.VarNames.IsValidIndex(D) ? P.VarNames[D] : TEXT("?");
	};

	TArray<FString> Out;
	for (const FUWProcInstr& I : P.Code)
	{
		FString L;
		switch (I.Op)
		{
		case EUWProcOp::Set:   L = FString::Printf(TEXT("set %s %s"), *Dest(I.Dest), *Operand(I.A)); break;
		case EUWProcOp::Op:
			L = FString::Printf(TEXT("op %s %s %s"), ReverseLookup(MathNames, I.Sub), *Dest(I.Dest), *Operand(I.A));
			if (I.B.Kind != FUWProcOperand::EKind::None) { L += TEXT(" ") + Operand(I.B); }
			break;
		case EUWProcOp::Jump:
			L = FString::Printf(TEXT("jump %d %s"), I.Dest, ReverseLookup(CondNames, I.Sub));
			if (I.A.Kind != FUWProcOperand::EKind::None) { L += TEXT(" ") + Operand(I.A) + TEXT(" ") + Operand(I.B); }
			break;
		case EUWProcOp::Wait:  L = TEXT("wait ") + Operand(I.A); break;
		case EUWProcOp::Yield: L = TEXT("yield"); break;
		case EUWProcOp::End:   L = TEXT("end"); break;
		case EUWProcOp::Stop:  L = TEXT("stop"); break;
		case EUWProcOp::Noop:  L = TEXT("noop"); break;
		case EUWProcOp::Print: L = TEXT("print ") + Operand(I.A); break;
		case EUWProcOp::PrintFlush: L = TEXT("printflush"); break;
		case EUWProcOp::Sensor:
			L = FString::Printf(TEXT("sensor %s %s @%s"), *Dest(I.Dest), *Operand(I.A), ReverseLookup(SensorNames, I.Sub));
			break;
		case EUWProcOp::Control:
			L = FString::Printf(TEXT("control %s %s"), *Operand(I.A), ReverseLookup(ControlNames, I.Sub));
			break;
		case EUWProcOp::Send:
			L = TEXT("send ") + Operand(I.A);
			if (I.B.Kind != FUWProcOperand::EKind::None) { L += TEXT(" ") + Operand(I.B); }
			if (I.C.Kind != FUWProcOperand::EKind::None) { L += TEXT(" ") + Operand(I.C); }
			break;
		case EUWProcOp::SendTo:
		{
			L = FString::Printf(TEXT("sendto %s %s"), *Operand(I.A), *Operand(I.B));
			if (I.C.Kind != FUWProcOperand::EKind::None) { L += TEXT(" ") + Operand(I.C); }
			if (I.D.Kind != FUWProcOperand::EKind::None) { L += TEXT(" ") + Operand(I.D); }
			break;
		}
		case EUWProcOp::Emit:
			L = TEXT("emit ") + Operand(I.A);
			if (I.B.Kind != FUWProcOperand::EKind::None) { L += TEXT(" ") + Operand(I.B); }
			break;
		case EUWProcOp::Recv:
			L = FString::Printf(TEXT("recv %s %s @%s"), *Dest(I.Dest), *Operand(I.A), ReverseLookup(RecvNames, I.Sub));
			break;
		}
		Out.Add(L);
	}
	return FString::Join(Out, TEXT("\n"));
}
