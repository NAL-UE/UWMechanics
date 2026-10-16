// Copyright NALWorlds Team. All Rights Reserved.
// Rule language adapted from OoT-Randomizer RuleParser.py (MIT, OoTRandomizer) — see
// ThirdPartyLicenses/OoT-Randomizer-MIT.txt. OoTR parses Python expressions and compiles them into
// lambdas; here the same vocabulary is parsed by a small recursive-descent parser and compiled to a
// node array (FUWLogicModel), so nothing is ever evaluated as a string at runtime.

#pragma once

#include "CoreMinimal.h"

/**
 * Rule grammar (keywords case-insensitive):
 *
 *   expr    := and_expr ( ('or' | '||') and_expr )*
 *   and_expr:= unary ( ('and' | '&&') unary )*
 *   unary   := ('not' | '!') unary | primary
 *   primary := '(' expr ')' | 'true' | 'false' | call | name
 *   call    := has(name [, n]) | count(name, n) | group(name [, n])
 *            | can_reach(name) | can_reach_location(name)
 *   name    := (identifier | "quoted string" | 'quoted string') [ '@' player ]
 *   player  := identifier | integer (1-based)
 *
 * A bare name means has(name, 1). '@player' points the reference at another player's world, which is
 * how Archipelago-style multiworld rules say "Bob must have found the Hookshot": count(Key@2, 3).
 */
enum class EUWLogicAstKind : uint8
{
	True,
	False,
	Has,
	Group,
	CanReachRegion,
	CanReachLocation,
	Not,
	And,
	Or
};

struct UWLOGICSOLVER_API FUWLogicAst
{
	EUWLogicAstKind Kind = EUWLogicAstKind::True;
	FString Name;
	/** Empty = the player owning the rule. */
	FString Player;
	int32 Count = 1;
	/** 0-based character offset of the token that produced this node, for compile errors. */
	int32 Position = 0;
	TArray<FUWLogicAst> Children;

	/** Canonical, fully parenthesised form; used by tests to pin precedence. */
	FString ToString() const;
};

struct UWLOGICSOLVER_API FUWLogicParseError
{
	/** 0-based character offset; INDEX_NONE when there is no error. */
	int32 Position = INDEX_NONE;
	FString Message;

	bool IsSet() const { return Position != INDEX_NONE; }
	/** "column N: message" (1-based column, what an editor shows). */
	FString ToString() const;
};

class UWLOGICSOLVER_API FUWLogicRuleParser
{
public:
	/**
	 * Parse one rule. An empty or all-whitespace string parses as true (no requirement).
	 * @return false with OutError set on a syntax error.
	 */
	static bool Parse(const FString& Source, FUWLogicAst& OutAst, FUWLogicParseError& OutError);
};
