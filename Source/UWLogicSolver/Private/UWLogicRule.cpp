// Copyright NALWorlds Team. All Rights Reserved.
// Adapted from OoT-Randomizer RuleParser.py (MIT, OoTRandomizer) — see ThirdPartyLicenses/OoT-Randomizer-MIT.txt

#include "UWLogicRule.h"

namespace UWLogicRuleParserPrivate
{
	enum class ETok : uint8
	{
		End,
		Ident,
		String,
		Number,
		LParen,
		RParen,
		Comma,
		At,
		And,
		Or,
		Not,
		True,
		False
	};

	struct FToken
	{
		ETok Type = ETok::End;
		FString Text;
		int32 Number = 0;
		int32 Pos = 0;
	};

	static bool IsIdentStart(TCHAR C)
	{
		return FChar::IsAlpha(C) || C == TEXT('_');
	}

	static bool IsIdentChar(TCHAR C)
	{
		// '.' and '-' let tag-like names (Key.Forest, Small-Key) stay unquoted; neither is an operator here.
		return FChar::IsAlnum(C) || C == TEXT('_') || C == TEXT('.') || C == TEXT('-');
	}

	class FLexer
	{
	public:
		explicit FLexer(const FString& InSrc) : Src(InSrc) {}

		bool Tokenize(TArray<FToken>& Out, FUWLogicParseError& Err)
		{
			int32 I = 0;
			const int32 N = Src.Len();
			while (I < N)
			{
				const TCHAR C = Src[I];
				if (FChar::IsWhitespace(C)) { ++I; continue; }

				FToken T;
				T.Pos = I;
				if (C == TEXT('(')) { T.Type = ETok::LParen; ++I; }
				else if (C == TEXT(')')) { T.Type = ETok::RParen; ++I; }
				else if (C == TEXT(',')) { T.Type = ETok::Comma; ++I; }
				else if (C == TEXT('@')) { T.Type = ETok::At; ++I; }
				else if (C == TEXT('!')) { T.Type = ETok::Not; ++I; }
				else if (C == TEXT('&') || C == TEXT('|'))
				{
					if (I + 1 < N && Src[I + 1] == C)
					{
						T.Type = C == TEXT('&') ? ETok::And : ETok::Or;
						I += 2;
					}
					else
					{
						Err.Position = I;
						Err.Message = FString::Printf(TEXT("'%c' must be doubled ('%c%c') or written as '%s'"),
							C, C, C, C == TEXT('&') ? TEXT("and") : TEXT("or"));
						return false;
					}
				}
				else if (C == TEXT('"') || C == TEXT('\''))
				{
					const TCHAR Quote = C;
					int32 J = I + 1;
					while (J < N && Src[J] != Quote) { ++J; }
					if (J >= N)
					{
						Err.Position = I;
						Err.Message = TEXT("unterminated quoted name");
						return false;
					}
					T.Type = ETok::String;
					T.Text = Src.Mid(I + 1, J - I - 1);
					if (T.Text.TrimStartAndEnd().IsEmpty())
					{
						Err.Position = I;
						Err.Message = TEXT("empty quoted name");
						return false;
					}
					I = J + 1;
				}
				else if (FChar::IsDigit(C))
				{
					int32 J = I;
					while (J < N && FChar::IsDigit(Src[J])) { ++J; }
					// A run of digits followed by name characters is a name ("3DS_Key"), not a number.
					if (J < N && (IsIdentChar(Src[J]) && !FChar::IsDigit(Src[J])))
					{
						while (J < N && IsIdentChar(Src[J])) { ++J; }
						T.Type = ETok::Ident;
						T.Text = Src.Mid(I, J - I);
					}
					else
					{
						T.Type = ETok::Number;
						T.Text = Src.Mid(I, J - I);
						if (T.Text.Len() > 9)
						{
							Err.Position = I;
							Err.Message = TEXT("number too large");
							return false;
						}
						T.Number = FCString::Atoi(*T.Text);
					}
					I = J;
				}
				else if (IsIdentStart(C))
				{
					int32 J = I;
					while (J < N && IsIdentChar(Src[J])) { ++J; }
					T.Text = Src.Mid(I, J - I);
					I = J;
					if (T.Text.Equals(TEXT("and"), ESearchCase::IgnoreCase)) { T.Type = ETok::And; }
					else if (T.Text.Equals(TEXT("or"), ESearchCase::IgnoreCase)) { T.Type = ETok::Or; }
					else if (T.Text.Equals(TEXT("not"), ESearchCase::IgnoreCase)) { T.Type = ETok::Not; }
					else if (T.Text.Equals(TEXT("true"), ESearchCase::IgnoreCase)) { T.Type = ETok::True; }
					else if (T.Text.Equals(TEXT("false"), ESearchCase::IgnoreCase)) { T.Type = ETok::False; }
					else { T.Type = ETok::Ident; }
				}
				else
				{
					Err.Position = I;
					Err.Message = FString::Printf(TEXT("unexpected character '%c'"), C);
					return false;
				}
				Out.Add(MoveTemp(T));
			}
			FToken EndTok;
			EndTok.Type = ETok::End;
			EndTok.Pos = N;
			Out.Add(EndTok);
			return true;
		}

	private:
		const FString& Src;
	};

	static const TCHAR* Describe(const FToken& T)
	{
		switch (T.Type)
		{
		case ETok::End: return TEXT("end of rule");
		case ETok::Ident: return TEXT("a name");
		case ETok::String: return TEXT("a quoted name");
		case ETok::Number: return TEXT("a number");
		case ETok::LParen: return TEXT("'('");
		case ETok::RParen: return TEXT("')'");
		case ETok::Comma: return TEXT("','");
		case ETok::At: return TEXT("'@'");
		case ETok::And: return TEXT("'and'");
		case ETok::Or: return TEXT("'or'");
		case ETok::Not: return TEXT("'not'");
		case ETok::True: return TEXT("'true'");
		case ETok::False: return TEXT("'false'");
		}
		return TEXT("?");
	}

	class FParser
	{
	public:
		FParser(const TArray<FToken>& InToks, FUWLogicParseError& InErr) : Toks(InToks), Err(InErr) {}

		bool ParseRoot(FUWLogicAst& Out)
		{
			if (!ParseOr(Out)) { return false; }
			if (Peek().Type != ETok::End)
			{
				return Fail(Peek(), FString::Printf(TEXT("expected 'and', 'or' or end of rule, found %s"), Describe(Peek())));
			}
			return true;
		}

	private:
		const TArray<FToken>& Toks;
		FUWLogicParseError& Err;
		int32 Cur = 0;
		int32 Depth = 0;

		// Bounded so a pathological rule ("((((...") reports an error instead of exhausting the stack.
		static constexpr int32 MaxDepth = 200;

		const FToken& Peek() const { return Toks[Cur]; }
		const FToken& Next() { return Toks[Cur++]; }

		bool Fail(const FToken& At, const FString& Message)
		{
			if (!Err.IsSet())
			{
				Err.Position = At.Pos;
				Err.Message = Message;
			}
			return false;
		}

		bool ParseOr(FUWLogicAst& Out)
		{
			FUWLogicAst Left;
			if (!ParseAnd(Left)) { return false; }
			if (Peek().Type != ETok::Or)
			{
				Out = MoveTemp(Left);
				return true;
			}
			Out = FUWLogicAst();
			Out.Kind = EUWLogicAstKind::Or;
			Out.Position = Left.Position;
			Out.Children.Add(MoveTemp(Left));
			while (Peek().Type == ETok::Or)
			{
				Next();
				FUWLogicAst Right;
				if (!ParseAnd(Right)) { return false; }
				Out.Children.Add(MoveTemp(Right));
			}
			return true;
		}

		bool ParseAnd(FUWLogicAst& Out)
		{
			FUWLogicAst Left;
			if (!ParseUnary(Left)) { return false; }
			if (Peek().Type != ETok::And)
			{
				Out = MoveTemp(Left);
				return true;
			}
			Out = FUWLogicAst();
			Out.Kind = EUWLogicAstKind::And;
			Out.Position = Left.Position;
			Out.Children.Add(MoveTemp(Left));
			while (Peek().Type == ETok::And)
			{
				Next();
				FUWLogicAst Right;
				if (!ParseUnary(Right)) { return false; }
				Out.Children.Add(MoveTemp(Right));
			}
			return true;
		}

		bool ParseUnary(FUWLogicAst& Out)
		{
			if (++Depth > MaxDepth)
			{
				return Fail(Peek(), TEXT("rule nests too deeply"));
			}
			bool bOk;
			if (Peek().Type == ETok::Not)
			{
				const FToken& NotTok = Next();
				FUWLogicAst Inner;
				bOk = ParseUnary(Inner);
				if (bOk)
				{
					Out = FUWLogicAst();
					Out.Kind = EUWLogicAstKind::Not;
					Out.Position = NotTok.Pos;
					Out.Children.Add(MoveTemp(Inner));
				}
			}
			else
			{
				bOk = ParsePrimary(Out);
			}
			--Depth;
			return bOk;
		}

		/** name [@ player] */
		bool ParseName(FUWLogicAst& Out, const TCHAR* What)
		{
			const FToken& T = Peek();
			if (T.Type != ETok::Ident && T.Type != ETok::String)
			{
				return Fail(T, FString::Printf(TEXT("expected %s, found %s"), What, Describe(T)));
			}
			Next();
			Out.Name = T.Text.TrimStartAndEnd();
			Out.Position = T.Pos;
			if (Peek().Type == ETok::At)
			{
				Next();
				const FToken& P = Peek();
				if (P.Type != ETok::Ident && P.Type != ETok::String && P.Type != ETok::Number)
				{
					return Fail(P, FString::Printf(TEXT("expected a player name or number after '@', found %s"), Describe(P)));
				}
				Next();
				Out.Player = P.Text.TrimStartAndEnd();
			}
			return true;
		}

		bool ParseCount(int32& OutCount)
		{
			const FToken& T = Peek();
			if (T.Type != ETok::Number)
			{
				return Fail(T, FString::Printf(TEXT("expected a count, found %s"), Describe(T)));
			}
			Next();
			OutCount = T.Number;
			return true;
		}

		bool Expect(ETok Type, const TCHAR* Text)
		{
			if (Peek().Type != Type)
			{
				return Fail(Peek(), FString::Printf(TEXT("expected %s, found %s"), Text, Describe(Peek())));
			}
			Next();
			return true;
		}

		bool ParsePrimary(FUWLogicAst& Out)
		{
			const FToken& T = Peek();
			Out = FUWLogicAst();
			Out.Position = T.Pos;
			switch (T.Type)
			{
			case ETok::LParen:
			{
				Next();
				if (!ParseOr(Out)) { return false; }
				return Expect(ETok::RParen, TEXT("')'"));
			}
			case ETok::True:
				Next();
				Out.Kind = EUWLogicAstKind::True;
				return true;
			case ETok::False:
				Next();
				Out.Kind = EUWLogicAstKind::False;
				return true;
			case ETok::String:
				Out.Kind = EUWLogicAstKind::Has;
				return ParseName(Out, TEXT("an item name"));
			case ETok::Ident:
			{
				if (Toks[Cur + 1].Type == ETok::LParen)
				{
					return ParseCall(Out);
				}
				Out.Kind = EUWLogicAstKind::Has;
				return ParseName(Out, TEXT("an item name"));
			}
			default:
				return Fail(T, FString::Printf(TEXT("expected an item, a function call, 'not' or '(', found %s"), Describe(T)));
			}
		}

		bool ParseCall(FUWLogicAst& Out)
		{
			const FToken& Fn = Next();
			Next(); // '('
			const FString F = Fn.Text.ToLower();
			Out.Position = Fn.Pos;
			if (F == TEXT("has") || F == TEXT("count") || F == TEXT("group"))
			{
				Out.Kind = F == TEXT("group") ? EUWLogicAstKind::Group : EUWLogicAstKind::Has;
				if (!ParseName(Out, F == TEXT("group") ? TEXT("a group name") : TEXT("an item name"))) { return false; }
				Out.Position = Fn.Pos;
				if (F == TEXT("count"))
				{
					if (!Expect(ETok::Comma, TEXT("',' and a count (count(Item, n))"))) { return false; }
					if (!ParseCount(Out.Count)) { return false; }
				}
				else if (Peek().Type == ETok::Comma)
				{
					Next();
					if (!ParseCount(Out.Count)) { return false; }
				}
				return Expect(ETok::RParen, TEXT("')'"));
			}
			if (F == TEXT("can_reach") || F == TEXT("can_reach_region") || F == TEXT("can_reach_location"))
			{
				Out.Kind = F == TEXT("can_reach_location") ? EUWLogicAstKind::CanReachLocation : EUWLogicAstKind::CanReachRegion;
				if (!ParseName(Out, Out.Kind == EUWLogicAstKind::CanReachLocation ? TEXT("a location name") : TEXT("a region name"))) { return false; }
				Out.Position = Fn.Pos;
				return Expect(ETok::RParen, TEXT("')'"));
			}
			return Fail(Fn, FString::Printf(TEXT("unknown function '%s' (known: has, count, group, can_reach, can_reach_location)"), *Fn.Text));
		}
	};
}

FString FUWLogicAst::ToString() const
{
	auto Qualified = [this]()
	{
		return Player.IsEmpty() ? Name : FString::Printf(TEXT("%s@%s"), *Name, *Player);
	};
	switch (Kind)
	{
	case EUWLogicAstKind::True: return TEXT("true");
	case EUWLogicAstKind::False: return TEXT("false");
	case EUWLogicAstKind::Has:
		return Count == 1 ? FString::Printf(TEXT("has(%s)"), *Qualified()) : FString::Printf(TEXT("count(%s,%d)"), *Qualified(), Count);
	case EUWLogicAstKind::Group: return FString::Printf(TEXT("group(%s,%d)"), *Qualified(), Count);
	case EUWLogicAstKind::CanReachRegion: return FString::Printf(TEXT("can_reach(%s)"), *Qualified());
	case EUWLogicAstKind::CanReachLocation: return FString::Printf(TEXT("can_reach_location(%s)"), *Qualified());
	case EUWLogicAstKind::Not: return FString::Printf(TEXT("not %s"), Children.Num() ? *Children[0].ToString() : TEXT("?"));
	case EUWLogicAstKind::And:
	case EUWLogicAstKind::Or:
	{
		TArray<FString> Parts;
		for (const FUWLogicAst& C : Children) { Parts.Add(C.ToString()); }
		return FString::Printf(TEXT("(%s)"), *FString::Join(Parts, Kind == EUWLogicAstKind::And ? TEXT(" and ") : TEXT(" or ")));
	}
	}
	return TEXT("?");
}

FString FUWLogicParseError::ToString() const
{
	return IsSet() ? FString::Printf(TEXT("column %d: %s"), Position + 1, *Message) : FString();
}

bool FUWLogicRuleParser::Parse(const FString& Source, FUWLogicAst& OutAst, FUWLogicParseError& OutError)
{
	using namespace UWLogicRuleParserPrivate;
	OutError = FUWLogicParseError();
	OutAst = FUWLogicAst();
	if (Source.TrimStartAndEnd().IsEmpty())
	{
		OutAst.Kind = EUWLogicAstKind::True;
		return true;
	}
	TArray<FToken> Tokens;
	FLexer Lexer(Source);
	if (!Lexer.Tokenize(Tokens, OutError))
	{
		return false;
	}
	FParser Parser(Tokens, OutError);
	return Parser.ParseRoot(OutAst);
}
