// Copyright NALWorlds Team. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "UWFighterMath.h"
#include "UWPlatformFighterTags.h"

namespace UWFighterMathTest
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter;

	/** The documented knockback formula written out independently of the production code,
	 *  with the literal constants, in double precision. */
	double ReferenceKB(double P, double D, double W, double KBG, double BKB)
	{
		return ((((P / 10.0 + P * D / 20.0) * 200.0 / (W + 100.0) * 1.4) + 18.0) * (KBG / 100.0)) + BKB;
	}

	double ReferenceSetKB(double SKB, double W, double KBG, double BKB)
	{
		return ((((1.0 + 10.0 * SKB / 20.0) * 200.0 / (W + 100.0) * 1.4) + 18.0) * (KBG / 100.0)) + BKB;
	}
}

using namespace UWFighterMathTest;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWFighterTagsTest, "UWMechanics.Fighter.Tags.Registered", Flags)
bool FUWFighterTagsTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("KO channel registered"), UWFighterTags::Message_KO.GetTag().IsValid());
	TestTrue(TEXT("MatchEnd channel registered"), UWFighterTags::Message_MatchEnd.GetTag().IsValid());
	TestTrue(TEXT("Electric element registered"), UWFighterTags::Element_Electric.GetTag().IsValid());
	TestEqual(TEXT("KO channel name"), UWFighterTags::Message_KO.GetTag().GetTagName(), FName(TEXT("UW.Fighter.Message.KO")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWFighterKnockbackFormulaTest, "UWMechanics.Fighter.Math.KnockbackFormula", Flags)
bool FUWFighterKnockbackFormulaTest::RunTest(const FString& Parameters)
{
	const FUWFighterRules Rules; // documented constants, no modifiers

	struct FCase { double P, D, W, KBG, BKB; };
	const FCase Cases[] = {
		{ 10, 10, 100, 100, 30 },   // 56.4 by hand
		{ 0, 0, 100, 100, 0 },      // only the additive term: 18
		{ 112, 12, 98, 110, 40 },
		{ 55, 5, 70, 60, 20 },
		{ 150, 20, 120, 95, 80 },
		{ 300, 1, 100, 200, 0 },
		{ 42.5, 7.5, 85, 75, 15 },
	};
	for (const FCase& C : Cases)
	{
		const double Expected = ReferenceKB(C.P, C.D, C.W, C.KBG, C.BKB);
		const float Actual = FUWFighterMath::RawKnockback(C.P, C.D, C.W, C.KBG, C.BKB, Rules);
		TestEqual(*FString::Printf(TEXT("KB p=%.1f d=%.1f w=%.0f kbg=%.0f bkb=%.0f"), C.P, C.D, C.W, C.KBG, C.BKB),
			static_cast<double>(Actual), Expected, 1e-3);
	}
	TestEqual(TEXT("hand-computed case"), static_cast<double>(FUWFighterMath::RawKnockback(10, 10, 100, 100, 30, Rules)), 56.4, 1e-3);

	// Heavier takes less, more percent takes more.
	TestTrue(TEXT("heavier victim takes less KB"),
		FUWFighterMath::RawKnockback(80, 10, 130, 100, 30, Rules) < FUWFighterMath::RawKnockback(80, 10, 70, 100, 30, Rules));
	TestTrue(TEXT("higher percent takes more KB"),
		FUWFighterMath::RawKnockback(120, 10, 100, 100, 30, Rules) > FUWFighterMath::RawKnockback(20, 10, 100, 100, 30, Rules));

	// Negative control: the formula must use percent AFTER the hit. Feeding the pre-hit percent
	// gives a different (smaller) number.
	const float After = FUWFighterMath::RawKnockback(60, 10, 100, 100, 30, Rules);
	const float Before = FUWFighterMath::RawKnockback(50, 10, 100, 100, 30, Rules);
	TestNotEqual(TEXT("pre-hit percent differs"), After, Before);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWFighterKnockbackModifiersTest, "UWMechanics.Fighter.Math.KnockbackModifiers", Flags)
bool FUWFighterKnockbackModifiersTest::RunTest(const FString& Parameters)
{
	FUWFighterRules Rules;
	FUWKnockbackInput In;
	In.PercentAfter = 80; In.Damage = 12; In.Weight = 100; In.KnockbackGrowth = 100; In.BaseKnockback = 30;
	const double Base = ReferenceKB(80, 12, 100, 100, 30);

	TestEqual(TEXT("no modifiers"), static_cast<double>(FUWFighterMath::ComputeKnockback(In, Rules)), Base, 1e-3);

	FUWKnockbackInput Crouch = In; Crouch.bCrouching = true;
	TestEqual(TEXT("crouch cancel x0.85"), static_cast<double>(FUWFighterMath::ComputeKnockback(Crouch, Rules)), Base * 0.85, 1e-3);

	FUWFighterRules OneVOne = Rules; OneVOne.bApply1v1Multipliers = true; OneVOne.OneVOneKnockbackMultiplier = 1.2f;
	FUWKnockbackInput Duel = In; Duel.b1v1 = true;
	TestEqual(TEXT("1v1 multiplier"), static_cast<double>(FUWFighterMath::ComputeKnockback(Duel, OneVOne)), Base * 1.2, 1e-3);
	TestEqual(TEXT("1v1 multiplier needs a 1v1"), static_cast<double>(FUWFighterMath::ComputeKnockback(In, OneVOne)), Base, 1e-3);

	FUWFighterRules Rage = Rules; Rage.bRageEnabled = true; // 35% -> 1.0, 150% -> 1.1
	FUWKnockbackInput Angry = In;
	Angry.AttackerPercent = 0;   TestEqual(TEXT("rage below min"), static_cast<double>(FUWFighterMath::ComputeKnockback(Angry, Rage)), Base, 1e-3);
	Angry.AttackerPercent = 150; TestEqual(TEXT("rage at max"), static_cast<double>(FUWFighterMath::ComputeKnockback(Angry, Rage)), Base * 1.1, 1e-3);
	Angry.AttackerPercent = 92.5f; TestEqual(TEXT("rage midway"), static_cast<double>(FUWFighterMath::ComputeKnockback(Angry, Rage)), Base * 1.05, 1e-3);
	Angry.AttackerPercent = 999; TestEqual(TEXT("rage clamps"), static_cast<double>(FUWFighterMath::ComputeKnockback(Angry, Rage)), Base * 1.1, 1e-3);

	FUWFighterRules Capped = Rules; Capped.KnockbackCap = 100.f;
	FUWKnockbackInput Huge = In; Huge.PercentAfter = 400;
	TestEqual(TEXT("knockback cap"), FUWFighterMath::ComputeKnockback(Huge, Capped), 100.f, 1e-4f);

	FUWFighterRules Scaled = Rules; Scaled.KnockbackScale = 0.5f;
	TestEqual(TEXT("global scale"), static_cast<double>(FUWFighterMath::ComputeKnockback(In, Scaled)), Base * 0.5, 1e-3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWFighterSetKnockbackTest, "UWMechanics.Fighter.Math.SetKnockback", Flags)
bool FUWFighterSetKnockbackTest::RunTest(const FString& Parameters)
{
	const FUWFighterRules Rules;
	TestEqual(TEXT("SKB 50 w100"), static_cast<double>(FUWFighterMath::SetKnockbackValue(50, 100, 100, 0, Rules)), 54.4, 1e-3);
	TestEqual(TEXT("SKB 50 w50"), static_cast<double>(FUWFighterMath::SetKnockbackValue(50, 50, 100, 0, Rules)), ReferenceSetKB(50, 50, 100, 0), 1e-3);
	TestEqual(TEXT("SKB 30 w115 kbg 80 bkb 10"), static_cast<double>(FUWFighterMath::SetKnockbackValue(30, 115, 80, 10, Rules)), ReferenceSetKB(30, 115, 80, 10), 1e-3);

	FUWKnockbackInput A;
	A.bUseSetKnockback = true; A.SetKnockback = 40; A.KnockbackGrowth = 100; A.BaseKnockback = 10; A.Weight = 90; A.Damage = 8;
	A.PercentAfter = 10;
	FUWKnockbackInput B = A; B.PercentAfter = 180;
	TestEqual(TEXT("set KB ignores percent"), FUWFighterMath::ComputeKnockback(A, Rules), FUWFighterMath::ComputeKnockback(B, Rules), 1e-4f);

	FUWKnockbackInput Light = A; Light.Weight = 60;
	TestTrue(TEXT("set KB still depends on weight"), FUWFighterMath::ComputeKnockback(Light, Rules) > FUWFighterMath::ComputeKnockback(A, Rules));

	FUWKnockbackInput IndepLight = Light; IndepLight.bWeightIndependent = true;
	FUWKnockbackInput IndepHeavy = A; IndepHeavy.Weight = 140; IndepHeavy.bWeightIndependent = true;
	TestEqual(TEXT("weight-independent ignores weight"), FUWFighterMath::ComputeKnockback(IndepLight, Rules), FUWFighterMath::ComputeKnockback(IndepHeavy, Rules), 1e-4f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWFighterStunTest, "UWMechanics.Fighter.Math.HitstunHitlag", Flags)
bool FUWFighterStunTest::RunTest(const FString& Parameters)
{
	FUWFighterRules Rules; // hitstun 0.4; hitlag d/3 + 3, cap 20
	TestEqual(TEXT("hitstun KB 56.4"), FUWFighterMath::HitstunFrames(56.4f, Rules), 22);
	TestEqual(TEXT("hitstun KB 100"), FUWFighterMath::HitstunFrames(100.f, Rules), 40);
	TestEqual(TEXT("hitstun KB 79.99"), FUWFighterMath::HitstunFrames(79.99f, Rules), 31);
	TestEqual(TEXT("hitstun KB 0"), FUWFighterMath::HitstunFrames(0.f, Rules), 0);

	const FGameplayTag Electric = UWFighterTags::Element_Electric.GetTag();
	TestEqual(TEXT("hitlag d9"), FUWFighterMath::HitlagFrames(9, 1, FGameplayTag(), false, Rules), 6);
	TestEqual(TEXT("hitlag d10"), FUWFighterMath::HitlagFrames(10, 1, FGameplayTag(), false, Rules), 6);
	TestEqual(TEXT("hitlag d12"), FUWFighterMath::HitlagFrames(12, 1, FGameplayTag(), false, Rules), 7);
	TestEqual(TEXT("hitlag electric without a table entry is plain"), FUWFighterMath::HitlagFrames(12, 1, Electric, false, Rules), 7);
	Rules.ElementHitlagMultipliers.Add(Electric, 1.5f);
	TestEqual(TEXT("hitlag electric x1.5"), FUWFighterMath::HitlagFrames(12, 1, Electric, false, Rules), 10);
	TestEqual(TEXT("hitlag hitbox multiplier"), FUWFighterMath::HitlagFrames(12, 2, FGameplayTag(), false, Rules), 14);
	TestEqual(TEXT("hitlag cap"), FUWFighterMath::HitlagFrames(60, 1, FGameplayTag(), false, Rules), 20);
	Rules.HitlagCap = 0;
	TestEqual(TEXT("hitlag uncapped"), FUWFighterMath::HitlagFrames(60, 1, FGameplayTag(), false, Rules), 23);

	const FUWFighterRules Ult = FUWFighterRules::MakePreset(EUWFighterRulesetPreset::UltimateLike);
	TestEqual(TEXT("ultimate-like hitlag d10 = floor(10*0.65+6)"), FUWFighterMath::HitlagFrames(10, 1, FGameplayTag(), false, Ult), 12);
	TestEqual(TEXT("ultimate-like cap 30"), FUWFighterMath::HitlagFrames(60, 1, FGameplayTag(), false, Ult), 30);

	TestFalse(TEXT("KB 79.9 does not tumble"), FUWFighterMath::IsTumble(79.9f, Rules));
	TestTrue(TEXT("KB 80 tumbles"), FUWFighterMath::IsTumble(80.f, Rules));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWFighterLaunchTest, "UWMechanics.Fighter.Math.LaunchSpeedDecay", Flags)
bool FUWFighterLaunchTest::RunTest(const FString& Parameters)
{
	const FUWFighterRules Rules;
	TestEqual(TEXT("launch speed KB100"), FUWFighterMath::LaunchSpeed(100, Rules), 3.f, 1e-5f);
	const FVector2D Up = FUWFighterMath::LaunchVelocity2D(90, 100, Rules);
	TestEqual(TEXT("90 deg x"), Up.X, 0.0, 1e-5);
	TestEqual(TEXT("90 deg y"), Up.Y, 3.0, 1e-5);

	const FVector2D Diag = FUWFighterMath::LaunchVelocity2D(45, 100, Rules);
	const FVector2D Decayed = FUWFighterMath::DecayLaunchVelocity(Diag, Rules);
	TestEqual(TEXT("decay removes 0.051 of magnitude"), Decayed.Size(), 3.0 - 0.051, 1e-5);
	TestEqual(TEXT("decay keeps direction"), FMath::RadiansToDegrees(FMath::Atan2(Decayed.Y, Decayed.X)), 45.0, 1e-3);
	TestTrue(TEXT("decay never reverses"), FUWFighterMath::DecayLaunchVelocity(FVector2D(0.03, 0.0), Rules).IsZero());
	TestEqual(TEXT("frames until stop KB100"), FUWFighterMath::FramesUntilLaunchStops(100, Rules), 59);

	TestEqual(TEXT("gravity step"), FUWFighterMath::StepFallSpeed(0.f, 0.1f, 1.8f), -0.1f, 1e-6f);
	TestEqual(TEXT("fall speed cap"), FUWFighterMath::StepFallSpeed(-1.75f, 0.1f, 1.8f), -1.8f, 1e-6f);

	TestEqual(TEXT("frames->seconds"), FUWFighterMath::FramesToSeconds(90), 1.5f, 1e-6f);
	TestEqual(TEXT("seconds->frames"), FUWFighterMath::SecondsToFrames(2.f), 120);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWFighterAnglesTest, "UWMechanics.Fighter.Math.SakuraiAndAutolink", Flags)
bool FUWFighterAnglesTest::RunTest(const FString& Parameters)
{
	const FUWFighterRules Melee = FUWFighterRules::MakePreset(EUWFighterRulesetPreset::MeleeLike);
	const FVector2D Still = FVector2D::ZeroVector;
	TestEqual(TEXT("361 aerial"), FUWFighterMath::ResolveLaunchAngle(361, 20, false, Still, Melee), 45.f, 1e-4f);
	TestEqual(TEXT("361 grounded low KB"), FUWFighterMath::ResolveLaunchAngle(361, 31.9f, true, Still, Melee), 0.f, 1e-4f);
	TestEqual(TEXT("361 grounded high KB"), FUWFighterMath::ResolveLaunchAngle(361, 32.f, true, Still, Melee), 44.f, 1e-4f);
	TestEqual(TEXT("361 aerial ignores KB"), FUWFighterMath::ResolveLaunchAngle(361, 5.f, false, Still, Melee), 45.f, 1e-4f);

	const FUWFighterRules Ult = FUWFighterRules::MakePreset(EUWFighterRulesetPreset::UltimateLike);
	TestEqual(TEXT("361 grounded interpolates"), FUWFighterMath::ResolveLaunchAngle(361, 74.f, true, Still, Ult), 20.f, 1e-3f);
	TestEqual(TEXT("361 grounded below min"), FUWFighterMath::ResolveLaunchAngle(361, 59.f, true, Still, Ult), 0.f, 1e-4f);
	TestEqual(TEXT("361 grounded above max"), FUWFighterMath::ResolveLaunchAngle(361, 120.f, true, Still, Ult), 40.f, 1e-4f);

	TestEqual(TEXT("ordinary angle passes through"), FUWFighterMath::ResolveLaunchAngle(70, 50, true, Still, Melee), 70.f, 1e-4f);
	TestEqual(TEXT("angle normalised"), FUWFighterMath::ResolveLaunchAngle(400, 50, true, Still, Melee), 40.f, 1e-4f);
	TestEqual(TEXT("negative angle normalised"), FUWFighterMath::ResolveLaunchAngle(-30, 50, true, Still, Melee), 330.f, 1e-4f);

	TestEqual(TEXT("autolink follows attacker"), FUWFighterMath::ResolveLaunchAngle(365, 50, false, FVector2D(0, 2), Melee), 90.f, 1e-3f);
	TestEqual(TEXT("autolink fallback"), FUWFighterMath::ResolveLaunchAngle(365, 50, false, Still, Melee), 45.f, 1e-4f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWFighterDITest, "UWMechanics.Fighter.Math.DIBounds", Flags)
bool FUWFighterDITest::RunTest(const FString& Parameters)
{
	FUWFighterRules Rules; // 18 deg max, 0.2 deadzone

	TestEqual(TEXT("perpendicular CCW = +max"), FUWFighterMath::DIAngleOffset(0, FVector2D(0, 1), Rules), 18.f, 1e-4f);
	TestEqual(TEXT("perpendicular CW = -max"), FUWFighterMath::DIAngleOffset(0, FVector2D(0, -1), Rules), -18.f, 1e-4f);
	TestEqual(TEXT("parallel = 0"), FUWFighterMath::DIAngleOffset(0, FVector2D(1, 0), Rules), 0.f, 1e-4f);
	TestEqual(TEXT("anti-parallel = 0"), FUWFighterMath::DIAngleOffset(0, FVector2D(-1, 0), Rules), 0.f, 1e-4f);
	TestEqual(TEXT("diagonal = max * sin45"), FUWFighterMath::DIAngleOffset(0, FVector2D(UE_INV_SQRT_2, UE_INV_SQRT_2), Rules), 18.f * UE_INV_SQRT_2, 1e-3f);

	const float R135 = FMath::DegreesToRadians(135.f);
	TestEqual(TEXT("perpendicular to a 45 deg launch"), FUWFighterMath::DIAngleOffset(45, FVector2D(FMath::Cos(R135), FMath::Sin(R135)), Rules), 18.f, 1e-3f);
	TestEqual(TEXT("parallel to a 45 deg launch"), FUWFighterMath::DIAngleOffset(45, FVector2D(UE_INV_SQRT_2, UE_INV_SQRT_2), Rules), 0.f, 1e-3f);

	TestEqual(TEXT("inside deadzone = 0"), FUWFighterMath::DIAngleOffset(0, FVector2D(0, 0.1), Rules), 0.f, 1e-4f);
	TestEqual(TEXT("overlong stick still capped"), FUWFighterMath::DIAngleOffset(0, FVector2D(0, 5), Rules), 18.f, 1e-4f);
	TestEqual(TEXT("ApplyDI wraps below zero"), FUWFighterMath::ApplyDI(5, FVector2D(0, -1), Rules), 5.f + 360.f - 18.f * FMath::Cos(FMath::DegreesToRadians(5.f)), 1e-2f);

	// Sweep: whatever the stick and launch angle, DI never exceeds the cap.
	FRandomStream Rng(1234);
	float MaxSeen = 0.f;
	for (int32 Index = 0; Index < 500; ++Index)
	{
		const float Angle = Rng.FRandRange(0.f, 360.f);
		const FVector2D Stick(Rng.FRandRange(-1.5f, 1.5f), Rng.FRandRange(-1.5f, 1.5f));
		MaxSeen = FMath::Max(MaxSeen, FMath::Abs(FUWFighterMath::DIAngleOffset(Angle, Stick, Rules)));
	}
	TestTrue(TEXT("DI bounded by max"), MaxSeen <= 18.f + 1e-4f);
	TestTrue(TEXT("sweep reaches near the max"), MaxSeen > 17.f);

	Rules.bDIEnabled = false;
	TestEqual(TEXT("DI disabled"), FUWFighterMath::DIAngleOffset(0, FVector2D(0, 1), Rules), 0.f, 1e-6f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWFighterSDITest, "UWMechanics.Fighter.Math.SDI", Flags)
bool FUWFighterSDITest::RunTest(const FString& Parameters)
{
	FUWFighterRules Rules; // 6 units, threshold 0.7, retrigger 45 deg
	const FVector2D Step = FUWFighterMath::SDIStep(FVector2D::ZeroVector, FVector2D(1, 0), 1.f, Rules);
	TestEqual(TEXT("fresh smash input steps"), Step.X, 6.0, 1e-4);
	TestTrue(TEXT("held stick does not repeat"), FUWFighterMath::SDIStep(FVector2D(1, 0), FVector2D(1, 0), 1.f, Rules).IsZero());
	TestEqual(TEXT("quarter turn retriggers"), FUWFighterMath::SDIStep(FVector2D(1, 0), FVector2D(0, 1), 1.f, Rules).Y, 6.0, 1e-4);
	TestTrue(TEXT("small rotation does not"), FUWFighterMath::SDIStep(FVector2D(1, 0), FVector2D(0.95, 0.31), 1.f, Rules).IsZero());
	TestTrue(TEXT("tilt below threshold does not"), FUWFighterMath::SDIStep(FVector2D::ZeroVector, FVector2D(0.5, 0), 1.f, Rules).IsZero());
	TestEqual(TEXT("hitbox SDI multiplier"), FUWFighterMath::SDIStep(FVector2D::ZeroVector, FVector2D(-1, 0), 2.f, Rules).X, -12.0, 1e-4);
	Rules.bSDIEnabled = false;
	TestTrue(TEXT("SDI disabled"), FUWFighterMath::SDIStep(FVector2D::ZeroVector, FVector2D(1, 0), 1.f, Rules).IsZero());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWFighterStaleTest, "UWMechanics.Fighter.Math.StaleQueue", Flags)
bool FUWFighterStaleTest::RunTest(const FString& Parameters)
{
	FUWFighterRules Rules; // 0.09 .. 0.01, fresh bonus 1.0
	Rules.FreshBonus = 1.05f;
	const FName Jab(TEXT("Jab")), Tilt(TEXT("Tilt")), Smash(TEXT("Smash"));
	FUWStaleMoveQueue Q;

	TestEqual(TEXT("unused move gets the fresh bonus"), Q.GetMultiplier(Jab, Rules), 1.05f, 1e-5f);
	Q.Push(Jab, 9);
	TestEqual(TEXT("once: 1 - 0.09"), Q.GetMultiplier(Jab, Rules), 0.91f, 1e-5f);
	TestEqual(TEXT("another move still fresh"), Q.GetMultiplier(Smash, Rules), 1.05f, 1e-5f);
	Q.Push(Tilt, 9);
	Q.Push(Jab, 9); // Jab in slots 0 and 2
	TestEqual(TEXT("slots 0 and 2: 1 - 0.16"), Q.GetMultiplier(Jab, Rules), 0.84f, 1e-5f);
	TestEqual(TEXT("tilt in slot 1: 1 - 0.08"), Q.GetMultiplier(Tilt, Rules), 0.92f, 1e-5f);

	for (int32 Index = 0; Index < 9; ++Index)
	{
		Q.Push(Smash, 9);
	}
	TestEqual(TEXT("queue holds 9"), Q.Recent.Num(), 9);
	TestEqual(TEXT("jab pushed out: fresh again"), Q.GetMultiplier(Jab, Rules), 1.05f, 1e-5f);
	TestEqual(TEXT("nine smashes: 1 - 0.45"), Q.GetMultiplier(Smash, Rules), 0.55f, 1e-4f);

	Q.Push(NAME_None, 9);
	TestEqual(TEXT("None is not tracked"), Q.Recent.Num(), 9);
	TestEqual(TEXT("None never stales"), Q.GetMultiplier(NAME_None, Rules), 1.f, 1e-6f);

	const FUWFighterRules Casual = FUWFighterRules::MakePreset(EUWFighterRulesetPreset::Casual);
	TestEqual(TEXT("casual has no staling"), Q.GetMultiplier(Smash, Casual), 1.f, 1e-6f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWFighterShieldTest, "UWMechanics.Fighter.Math.Shield", Flags)
bool FUWFighterShieldTest::RunTest(const FString& Parameters)
{
	const FUWFighterRules Rules; // 50 HP, stun d*0.58+2, break 300 frames, recover 30
	FUWShieldState S;
	S.Health = Rules.ShieldMaxHealth;

	TestFalse(TEXT("10 dmg does not break"), FUWFighterMath::ApplyShieldHit(S, 10, 0, Rules));
	TestEqual(TEXT("shield health 40"), S.Health, 40.f, 1e-4f);
	TestEqual(TEXT("shieldstun floor(5.8 + 2)"), S.ShieldstunFrames, 7);
	TestEqual(TEXT("extra hitbox shield damage"), FUWFighterMath::ShieldDamage(10, 5, Rules), 15.f, 1e-4f);

	// Stun counts down, health does not regen while held.
	for (int32 Frame = 0; Frame < 7; ++Frame)
	{
		FUWFighterMath::StepShield(S, true, Rules);
	}
	TestEqual(TEXT("shieldstun over"), S.ShieldstunFrames, 0);
	TestEqual(TEXT("held shield depletes"), S.Health, 40.f - 7 * 0.15f, 1e-3f);

	TestTrue(TEXT("45 dmg breaks it"), FUWFighterMath::ApplyShieldHit(S, 45, 0, Rules));
	TestTrue(TEXT("broken"), S.bBroken);
	TestEqual(TEXT("break timer"), S.BreakFramesRemaining, 300);
	for (int32 Frame = 0; Frame < 299; ++Frame)
	{
		FUWFighterMath::StepShield(S, false, Rules);
	}
	TestTrue(TEXT("still broken at 299"), S.bBroken);
	FUWFighterMath::StepShield(S, false, Rules);
	TestFalse(TEXT("recovered at 300"), S.bBroken);
	TestEqual(TEXT("recover health"), S.Health, 30.f, 1e-4f);

	// Holding an almost empty shield breaks it by depletion alone.
	FUWShieldState Low; Low.Health = 1.f;
	int32 Frames = 0;
	while (!Low.bBroken && Frames < 100)
	{
		FUWFighterMath::StepShield(Low, true, Rules);
		++Frames;
	}
	TestEqual(TEXT("depletion break after ceil(1/0.15) frames"), Frames, 7);

	FUWShieldState Regen; Regen.Health = 49.95f;
	FUWFighterMath::StepShield(Regen, false, Rules);
	TestEqual(TEXT("regen capped at max"), Regen.Health, 50.f, 1e-4f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWFighterClankTest, "UWMechanics.Fighter.Math.Clank", Flags)
bool FUWFighterClankTest::RunTest(const FString& Parameters)
{
	const FUWFighterRules Rules; // threshold 9
	FUWFighterHitbox A, B;
	A.Damage = 10; B.Damage = 15;
	TestEqual(TEXT("within 9: both rebound"), FUWFighterMath::ResolveClank(A, B, Rules), EUWClankResult::BothRebound);
	B.Damage = 25;
	TestEqual(TEXT("15 stronger: second wins"), FUWFighterMath::ResolveClank(A, B, Rules), EUWClankResult::SecondWins);
	A.Priority = 1;
	TestEqual(TEXT("priority beats damage"), FUWFighterMath::ResolveClank(A, B, Rules), EUWClankResult::FirstWins);
	B.bTranscendent = true;
	TestEqual(TEXT("transcendent never clanks"), FUWFighterMath::ResolveClank(A, B, Rules), EUWClankResult::NoInteraction);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWFighterPresetsTest, "UWMechanics.Fighter.Math.Presets", Flags)
bool FUWFighterPresetsTest::RunTest(const FString& Parameters)
{
	const FUWFighterRules Melee = FUWFighterRules::MakePreset(EUWFighterRulesetPreset::MeleeLike);
	const FUWFighterRules Ult = FUWFighterRules::MakePreset(EUWFighterRulesetPreset::UltimateLike);
	const FUWFighterRules Casual = FUWFighterRules::MakePreset(EUWFighterRulesetPreset::Casual);

	TestEqual(TEXT("melee hitlag cap"), Melee.HitlagCap, 20);
	TestEqual(TEXT("ultimate hitlag cap"), Ult.HitlagCap, 30);
	TestTrue(TEXT("ultimate has rage, melee not"), Ult.bRageEnabled && !Melee.bRageEnabled);
	TestTrue(TEXT("casual softer knockback"), Casual.KnockbackScale < Ult.KnockbackScale);
	TestEqual(TEXT("casual no stale queue"), Casual.StaleReductions.Num(), 0);
	TestEqual(TEXT("presets keep the 9-move queue"), Ult.StaleReductions.Num(), 9);
	TestEqual(TEXT("melee shieldstun d=10: floor((10+4.45)/2.235)"), FUWFighterMath::ShieldstunFrames(10, Melee), 6);
	TestTrue(TEXT("electric hitlag registered in presets"), Ult.ElementHitlagMultipliers.Contains(UWFighterTags::Element_Electric.GetTag()));

	UUWFighterRuleset* Asset = UUWFighterRuleset::CreateFromPreset(GetTransientPackage(), EUWFighterRulesetPreset::MeleeLike);
	TestEqual(TEXT("asset carries preset"), Asset->Rules.ShieldMaxHealth, 60.f, 1e-4f);
	Asset->ApplyPreset(EUWFighterRulesetPreset::Casual);
	TestEqual(TEXT("asset re-preset"), Asset->Rules.KnockbackScale, 0.85f, 1e-4f);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
