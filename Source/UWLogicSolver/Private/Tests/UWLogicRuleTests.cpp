// Copyright NALWorlds Team. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "UWLogicTestHelpers.h"
#include "UWLogicModel.h"
#include "UWLogicSolver.h"
#include "UWLogicLuaExtension.h"
#include "Core/UWLuaExtensionRegistry.h"

using namespace UWLogicTest;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWLogicParserPrecedenceTest, "UWMechanics.Logic.Parser.Precedence", UWLogicTest::Flags)
bool FUWLogicParserPrecedenceTest::RunTest(const FString& Parameters)
{
	struct FCase { const TCHAR* In; const TCHAR* Out; };
	const FCase Cases[] = {
		{ TEXT("a or b and c"), TEXT("(has(a) or (has(b) and has(c)))") },
		{ TEXT("a and b or c"), TEXT("((has(a) and has(b)) or has(c))") },
		{ TEXT("(a or b) and c"), TEXT("((has(a) or has(b)) and has(c))") },
		{ TEXT("not a and b"), TEXT("(not has(a) and has(b))") },
		{ TEXT("not (a and b)"), TEXT("not (has(a) and has(b))") },
		{ TEXT("!a || b && c"), TEXT("(not has(a) or (has(b) and has(c)))") },
		{ TEXT("a or b or c"), TEXT("(has(a) or has(b) or has(c))") },
		{ TEXT("count(Small Key, 3)"), TEXT("") }, // two words unquoted: error, checked below
		{ TEXT("count('Small Key', 3) AND Has(Bow)"), TEXT("(count(Small Key,3) and has(Bow))") },
		{ TEXT("group(Sword, 2) or can_reach(\"Death Mountain\")"), TEXT("(group(Sword,2) or can_reach(Death Mountain))") },
		{ TEXT("can_reach_location(Boss@Bob) and has(Hookshot@2)"), TEXT("(can_reach_location(Boss@Bob) and has(Hookshot@2))") },
		{ TEXT("TRUE and not false"), TEXT("(true and not false)") },
		{ TEXT("Key.Forest or Small-Key"), TEXT("(has(Key.Forest) or has(Small-Key))") },
		{ TEXT("   "), TEXT("true") },
	};
	for (const FCase& C : Cases)
	{
		if (FCString::Strlen(C.Out) == 0) { continue; }
		FString Canonical, Error;
		if (TestTrue(FString::Printf(TEXT("parses: %s"), C.In), FUWLogicSolver::CheckRule(C.In, Canonical, Error)))
		{
			TestEqual(FString::Printf(TEXT("canonical of %s"), C.In), Canonical, FString(C.Out));
		}
		else
		{
			AddError(Error);
		}
	}

	// The canonical form is itself valid input that parses back to the same tree.
	FString Once, Twice, Error;
	FUWLogicSolver::CheckRule(TEXT("a or not b and (c or count(d, 2))"), Once, Error);
	TestTrue(TEXT("canonical re-parses"), FUWLogicSolver::CheckRule(Once, Twice, Error));
	TestEqual(TEXT("canonical is a fixed point"), Twice, Once);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWLogicParserErrorsTest, "UWMechanics.Logic.Parser.Errors", UWLogicTest::Flags)
bool FUWLogicParserErrorsTest::RunTest(const FString& Parameters)
{
	struct FCase { const TCHAR* In; int32 Column; const TCHAR* Fragment; };
	const FCase Cases[] = {
		{ TEXT("has(Bow"), 8, TEXT("expected ')'") },
		{ TEXT("a and"), 6, TEXT("found end of rule") },
		{ TEXT("a & b"), 3, TEXT("must be doubled") },
		{ TEXT("jump(Boots)"), 1, TEXT("unknown function 'jump'") },
		{ TEXT("count(Key)"), 10, TEXT("',' and a count") },
		{ TEXT("count(Small Key, 3)"), 13, TEXT("',' and a count") },
		{ TEXT("a b"), 3, TEXT("expected 'and', 'or' or end of rule") },
		{ TEXT("has(\"Bow)"), 5, TEXT("unterminated") },
		{ TEXT("has(Bow@)"), 9, TEXT("player name or number") },
		{ TEXT("a or $"), 6, TEXT("unexpected character") },
		{ TEXT("()"), 2, TEXT("expected an item") },
	};
	for (const FCase& C : Cases)
	{
		FUWLogicAst Ast;
		FUWLogicParseError Err;
		const bool bOk = FUWLogicRuleParser::Parse(C.In, Ast, Err);
		TestFalse(FString::Printf(TEXT("'%s' is rejected"), C.In), bOk);
		TestEqual(FString::Printf(TEXT("'%s' error column"), C.In), Err.Position + 1, C.Column);
		TestTrue(FString::Printf(TEXT("'%s' message '%s' mentions '%s'"), C.In, *Err.Message, C.Fragment), Err.Message.Contains(C.Fragment));
		TestTrue(TEXT("ToString carries the column"), Err.ToString().StartsWith(FString::Printf(TEXT("column %d:"), C.Column)));
	}

	// Depth guard: deep nesting is an error, not a stack overflow.
	FString Deep = FString::ChrN(500, TEXT('(')) + TEXT("a") + FString::ChrN(500, TEXT(')'));
	FUWLogicAst Ast;
	FUWLogicParseError Err;
	TestFalse(TEXT("500-deep nesting is refused"), FUWLogicRuleParser::Parse(Deep, Ast, Err));
	TestTrue(TEXT("depth message"), Err.Message.Contains(TEXT("nests too deeply")));

	// Semantic errors surface at compile time with a position and the rule's owner.
	FUWLogicWorldDef W;
	FUWLogicPlayerDef& P = AddPlayer(W, TEXT("Hero"), TEXT("Start"), TEXT("has(Crown)"));
	Loc(P, TEXT("Chest"), TEXT("Start"), TEXT("has(Bow) and can_reach(Nowhere)"));
	Loc(P, TEXT("Chest2"), TEXT("Start"), TEXT("has(Bow@Ghost)"));
	Item(P, TEXT("Crown"), EUWLogicItemClass::Progression);
	Item(P, TEXT("Bow"), EUWLogicItemClass::Progression);
	const FUWLogicValidationReport Report = FUWLogicSolver::Validate(W);
	TestFalse(TEXT("unknown region / player makes the world invalid"), Report.bValid);
	const FString All = FString::Join(Report.Errors, TEXT("\n"));
	TestTrue(FString::Printf(TEXT("unknown region reported: %s"), *All), All.Contains(TEXT("Nowhere")) && All.Contains(TEXT("column 14")));
	TestTrue(FString::Printf(TEXT("unknown player reported: %s"), *All), All.Contains(TEXT("Ghost")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWLogicLuaSurfaceTest, "UWMechanics.Logic.Lua.Surface", UWLogicTest::Flags)
bool FUWLogicLuaSurfaceTest::RunTest(const FString& Parameters)
{
	FUWLogicLuaExtension Ext;
	TestEqual(TEXT("table"), Ext.GetTableName(), FString(TEXT("logic")));
	TestTrue(TEXT("valid table name"), FUWLuaExtensionRegistry::IsValidTableName(Ext.GetTableName()));
	TestEqual(TEXT("four functions"), Ext.GetFunctionNames().Num(), 4);
	const FString Ref = FString::Join(Ext.GetApiReferenceLines(), TEXT(" "));
	for (const FString& Fn : Ext.GetFunctionNames())
	{
		TestTrue(FString::Printf(TEXT("reference documents %s"), *Fn), Ref.Contains(TEXT("uw.logic.") + Fn + TEXT("(")));
	}
	TestTrue(TEXT("reference has a worked example"), Ref.Contains(TEXT("Example")) && Ref.Contains(TEXT("uw.logic.generate(w, 42)")));

	const FString World = TEXT("{\"players\":[{\"name\":\"Hero\",\"startRegion\":\"Village\",\"goal\":\"has(Victory)\",")
		TEXT("\"entrances\":[{\"from\":\"Village\",\"to\":\"Cave\",\"rule\":\"has(Lamp)\"}],")
		TEXT("\"locations\":[{\"name\":\"Chest\",\"region\":\"Village\"},{\"name\":\"Boss\",\"region\":\"Cave\",\"item\":\"Victory\",\"event\":true}],")
		TEXT("\"items\":[{\"name\":\"Lamp\",\"classification\":\"progression\"}]}]}");
	FString Out;
	TestTrue(TEXT("validate succeeds"), Ext.CallFunction(TEXT("validate"), { World }, Out));
	TestTrue(TEXT("validate returns a report"), Out.Contains(TEXT("\"valid\":true")));
	TestTrue(TEXT("generate succeeds"), Ext.CallFunction(TEXT("generate"), { World, TEXT("42") }, Out));
	FString Again;
	Ext.CallFunction(TEXT("generate"), { World, TEXT("42.0") }, Again);
	TestTrue(TEXT("Lua number forms give the same seed"), Out.Contains(TEXT("\"seed\":42")) && Again.Contains(TEXT("\"seed\":42")));
	FString Spheres;
	TestTrue(TEXT("playthrough of the result"), Ext.CallFunction(TEXT("playthrough"), { Out }, Spheres));
	TestTrue(TEXT("spheres listed"), Spheres.Contains(TEXT("\"spheres\"")) && Spheres.Contains(TEXT("Victory")));
	TestTrue(TEXT("check_rule canonicalises"), Ext.CallFunction(TEXT("check_rule"), { TEXT("a or b and c") }, Out) && Out == TEXT("(has(a) or (has(b) and has(c)))"));

	// Failures come back as (nil, message).
	TestFalse(TEXT("bad rule fails"), Ext.CallFunction(TEXT("check_rule"), { TEXT("has(") }, Out));
	TestTrue(TEXT("with a column"), Out.StartsWith(TEXT("column ")));
	TestFalse(TEXT("missing world fails"), Ext.CallFunction(TEXT("validate"), {}, Out));
	TestFalse(TEXT("non-numeric seed fails"), Ext.CallFunction(TEXT("generate"), { World, TEXT("abc") }, Out));
	TestFalse(TEXT("malformed JSON fails"), Ext.CallFunction(TEXT("generate"), { TEXT("{") }, Out));
	TestFalse(TEXT("unbeatable generation fails"), Ext.CallFunction(TEXT("generate"), { World.Replace(TEXT("has(Lamp)"), TEXT("has(Lamp) and has(Moon)")), TEXT("1") }, Out));
	TestTrue(FString::Printf(TEXT("failure message is the result JSON: %s"), *Out.Left(200)), Out.Contains(TEXT("\"success\":false")) && Out.Contains(TEXT("\"error\"")));
	return true;
}

#endif
