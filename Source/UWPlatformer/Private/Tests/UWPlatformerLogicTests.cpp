// Copyright NALWorlds Team. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/HitResult.h"
#include "Misc/AutomationTest.h"
#include "UWPlatformerComponent.h"
#include "UWPlatformerLogic.h"
#include "UWPlatformerProfile.h"
#include "UWPlatformerTags.h"
#include "UWPlatformerTypes.h"

namespace UWPlatformerTestUtil
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter;

	FHitResult MakeHit(const FVector& Point, const FVector& Normal)
	{
		FHitResult Hit;
		Hit.bBlockingHit = true;
		Hit.ImpactPoint = Point;
		Hit.Location = Point;
		Hit.ImpactNormal = Normal.GetSafeNormal();
		Hit.Normal = Hit.ImpactNormal;
		return Hit;
	}
}

using namespace UWPlatformerTestUtil;

// ---------------------------------------------------------------------------------------------
// Jump buffer
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWPlatformerJumpBufferTest, "UWMechanics.Platformer.Logic.JumpBuffer", Flags)
bool FUWPlatformerJumpBufferTest::RunTest(const FString& Parameters)
{
	FUWJumpBuffer Buffer;
	TestFalse(TEXT("nothing pressed: not buffered"), Buffer.IsBuffered(0.0, 0.12f));

	Buffer.Press(1.0);
	TestTrue(TEXT("same instant is buffered"), Buffer.IsBuffered(1.0, 0.12f));
	TestTrue(TEXT("0.10 s later, window 0.12: buffered"), Buffer.IsBuffered(1.10, 0.12f));
	TestTrue(TEXT("exactly at the window edge: buffered"), Buffer.IsBuffered(1.12, 0.12f));
	TestFalse(TEXT("0.13 s later: outside the window"), Buffer.IsBuffered(1.13, 0.12f));
	TestFalse(TEXT("window 0 accepts nothing later"), Buffer.IsBuffered(1.001, 0.f));

	TestTrue(TEXT("consume within window succeeds"), Buffer.Consume(1.05, 0.12f));
	TestFalse(TEXT("a press is consumed exactly once"), Buffer.Consume(1.06, 0.12f));
	TestFalse(TEXT("no longer pending"), Buffer.HasPending());

	// Negative control: a stale press must not fire, and is dropped when found stale.
	Buffer.Press(2.0);
	TestFalse(TEXT("stale press does not consume"), Buffer.Consume(2.5, 0.12f));
	TestFalse(TEXT("stale press is dropped"), Buffer.HasPending());
	return true;
}

// ---------------------------------------------------------------------------------------------
// Coyote time
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWPlatformerCoyoteTest, "UWMechanics.Platformer.Logic.Coyote", Flags)
bool FUWPlatformerCoyoteTest::RunTest(const FString& Parameters)
{
	FUWCoyoteTimer Coyote;
	TestFalse(TEXT("never left ground: no coyote"), Coyote.CanJump(0.0, 0.1f));

	Coyote.OnLeftGround(5.0, false);
	TestTrue(TEXT("0.05 s after walking off: can jump"), Coyote.CanJump(5.05, 0.1f));
	TestTrue(TEXT("exactly at expiry: can jump"), Coyote.CanJump(5.1, 0.1f));
	TestFalse(TEXT("0.11 s after: expired"), Coyote.CanJump(5.11, 0.1f));

	Coyote.OnLeftGround(6.0, false);
	Coyote.Consume();
	TestFalse(TEXT("consumed coyote cannot be reused"), Coyote.CanJump(6.01, 0.1f));

	// Negative control: leaving the ground by jumping must not grant a coyote jump.
	Coyote.OnLeftGround(7.0, true);
	TestFalse(TEXT("left by jump: no coyote"), Coyote.CanJump(7.01, 0.1f));

	Coyote.OnLeftGround(8.0, false);
	Coyote.OnLanded();
	TestFalse(TEXT("landing disarms"), Coyote.CanJump(8.01, 0.1f));
	return true;
}

// ---------------------------------------------------------------------------------------------
// Jump chain
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWPlatformerJumpChainTest, "UWMechanics.Platformer.Logic.JumpChain", Flags)
bool FUWPlatformerJumpChainTest::RunTest(const FString& Parameters)
{
	const float Window = 0.2f;
	const float MinSpeed = 300.f;
	const int32 Stages = 3;
	FUWJumpChain Chain;

	TestEqual(TEXT("first jump is stage 0"), Chain.GetNextStage(0.0, 600.f, Window, MinSpeed, Stages), 0);
	Chain.OnJump(0);
	TestEqual(TEXT("still airborne (no landing): stage 0"), Chain.GetNextStage(0.5, 600.f, Window, MinSpeed, Stages), 0);

	Chain.OnLanded(1.0);
	TestEqual(TEXT("0.1 s after landing at speed: stage 1"), Chain.GetNextStage(1.1, 600.f, Window, MinSpeed, Stages), 1);
	Chain.OnJump(1);
	Chain.OnLanded(2.0);
	TestEqual(TEXT("again within window: stage 2 (triple)"), Chain.GetNextStage(2.2, 600.f, Window, MinSpeed, Stages), 2);
	Chain.OnJump(2);
	Chain.OnLanded(3.0);
	TestEqual(TEXT("after the last stage the chain restarts"), Chain.GetNextStage(3.05, 600.f, Window, MinSpeed, Stages), 0);

	// Negative controls: too late, too slow, reset.
	Chain.OnJump(0);
	Chain.OnLanded(4.0);
	TestEqual(TEXT("0.21 s after landing: window closed, stage 0"), Chain.GetNextStage(4.21, 600.f, Window, MinSpeed, Stages), 0);
	TestEqual(TEXT("299 cm/s: below min speed, stage 0"), Chain.GetNextStage(4.1, 299.f, Window, MinSpeed, Stages), 0);
	TestEqual(TEXT("300 cm/s exactly: advances"), Chain.GetNextStage(4.1, 300.f, Window, MinSpeed, Stages), 1);
	Chain.Reset();
	TestEqual(TEXT("reset by a wall kick: stage 0"), Chain.GetNextStage(4.1, 600.f, Window, MinSpeed, Stages), 0);
	TestEqual(TEXT("single-stage chain never advances"), Chain.GetNextStage(4.1, 600.f, Window, MinSpeed, 1), 0);
	return true;
}

// ---------------------------------------------------------------------------------------------
// Variable jump height
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWPlatformerVariableJumpTest, "UWMechanics.Platformer.Logic.VariableJump", Flags)
bool FUWPlatformerVariableJumpTest::RunTest(const FString& Parameters)
{
	FUWVariableJump Jump;
	TestFalse(TEXT("no jump: no cut"), Jump.ConsumeCut(0.0, 0.05f, 500.f));

	Jump.OnJump(1.0, true);
	TestFalse(TEXT("held: no cut"), Jump.ConsumeCut(1.2, 0.05f, 500.f));

	Jump.OnRelease();
	TestTrue(TEXT("released while rising: cut"), Jump.ConsumeCut(1.21, 0.05f, 400.f));
	TestFalse(TEXT("cut happens exactly once"), Jump.ConsumeCut(1.22, 0.05f, 300.f));

	// Tap shorter than the minimum hold: cut deferred until the minimum hold has passed.
	Jump.OnJump(2.0, false);
	TestFalse(TEXT("0.02 s into a tap (min 0.05): not yet"), Jump.ConsumeCut(2.02, 0.05f, 600.f));
	TestTrue(TEXT("at 0.05 s: cut"), Jump.ConsumeCut(2.05, 0.05f, 550.f));

	// Negative control: already falling when the button comes up - nothing to cut.
	Jump.OnJump(3.0, true);
	Jump.OnRelease();
	TestFalse(TEXT("falling: no cut"), Jump.ConsumeCut(3.5, 0.05f, -10.f));
	TestFalse(TEXT("and the jump is over"), Jump.IsActive());
	return true;
}

// ---------------------------------------------------------------------------------------------
// Wall kick
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWPlatformerWallKickTest, "UWMechanics.Platformer.Logic.WallKick", Flags)
bool FUWPlatformerWallKickTest::RunTest(const FString& Parameters)
{
	const FVector WallNormal(-1.0, 0.0, 0.0);
	const FVector Incoming(600.0, 0.0, -200.0);
	FUWWallKickWindow Kick;

	TestFalse(TEXT("no contact yet: no kick"), Kick.CanKick(0.0, 0.15f, 0.2f, 0.f));

	Kick.UpdateContact(true, WallNormal, Incoming, 1.0);
	TestTrue(TEXT("in contact: can kick"), Kick.CanKick(1.0, 0.15f, 0.2f, 0.f));
	TestEqual(TEXT("incoming speed recorded at contact start"), Kick.GetIncomingSpeed(), 600.f, 0.01f);

	// The movement component slides the velocity along the wall after the hit; the record must keep the original.
	Kick.UpdateContact(true, WallNormal, FVector(0.0, 0.0, -250.0), 1.016);
	TestEqual(TEXT("staying on the same wall keeps the contact velocity"), Kick.GetIncomingSpeed(), 600.f, 0.01f);

	Kick.UpdateContact(false, FVector::ZeroVector, FVector::ZeroVector, 1.05);
	TestTrue(TEXT("0.134 s after last contact (window 0.15): can kick"), Kick.CanKick(1.15, 0.15f, 0.2f, 0.f));
	TestFalse(TEXT("0.17 s after last contact: window closed"), Kick.CanKick(1.186, 0.15f, 0.2f, 0.f));
	TestFalse(TEXT("min incoming speed 700 > 600: refused"), Kick.CanKick(1.1, 0.15f, 0.2f, 700.f));

	Kick.OnKick(1.1);
	TestFalse(TEXT("kick consumes the contact"), Kick.CanKick(1.1, 0.15f, 0.2f, 0.f));
	Kick.UpdateContact(true, WallNormal, Incoming, 1.2);
	TestFalse(TEXT("same wall inside the lockout: refused"), Kick.CanKick(1.2, 0.15f, 0.2f, 0.f));
	TestTrue(TEXT("same wall after the lockout: allowed"), Kick.CanKick(1.31, 0.15f, 0.2f, 0.f));
	Kick.UpdateContact(true, FVector(1.0, 0.0, 0.0), FVector(-500.0, 0.0, 0.0), 1.21);
	TestTrue(TEXT("opposite wall inside the lockout: allowed (corridor kicks)"), Kick.CanKick(1.21, 0.15f, 0.2f, 0.f));

	// Kick velocity: head-on reflection.
	const FVector HeadOn = FUWWallKickWindow::ComputeKickVelocity(Incoming, WallNormal, 800.f, 400.f, 500.f);
	TestEqual(TEXT("head-on X reflected"), HeadOn.X, -600.0, 0.01);
	TestEqual(TEXT("head-on Y kept"), HeadOn.Y, 0.0, 0.01);
	TestEqual(TEXT("head-on Z replaced by up velocity"), HeadOn.Z, 800.0, 0.01);

	// Glancing: away component raised to MinAwaySpeed, along-wall kept.
	const FVector Glance = FUWWallKickWindow::ComputeKickVelocity(FVector(100.0, 500.0, 0.0), WallNormal, 800.f, 400.f, 500.f);
	TestEqual(TEXT("glancing away speed raised to 400"), Glance.X, -400.0, 0.01);
	TestEqual(TEXT("glancing along-wall speed kept"), Glance.Y, 500.0, 0.01);

	// Standing still against the wall: pushed straight out at MinHorizontalSpeed.
	const FVector Still = FUWWallKickWindow::ComputeKickVelocity(FVector::ZeroVector, WallNormal, 800.f, 400.f, 500.f);
	TestEqual(TEXT("from rest: horizontal speed is MinHorizontalSpeed"), FVector(Still.X, Still.Y, 0.0).Size(), 500.0, 0.01);
	TestTrue(TEXT("from rest: directed away from the wall"), Still.X < 0.0);
	return true;
}

// ---------------------------------------------------------------------------------------------
// Ledge geometry
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWPlatformerLedgeGeometryTest, "UWMechanics.Platformer.Logic.LedgeGeometry", Flags)
bool FUWPlatformerLedgeGeometryTest::RunTest(const FString& Parameters)
{
	FUWLedgeProbeParams P;
	P.CapsuleCenter = FVector(0.0, 0.0, 100.0);
	P.Forward = FVector(1.0, 0.0, 0.0);
	P.CapsuleRadius = 34.f;
	P.CapsuleHalfHeight = 88.f;
	P.Reach = 30.f;
	P.MinHeightAboveCenter = 30.f;
	P.MaxHeightAboveCenter = 120.f;
	P.MaxSlopeAngleDeg = 30.f;
	P.HangOffsetBelowTop = 70.f;
	P.WallGap = 2.f;
	P.ClimbInset = 10.f;

	FVector Start, End;
	FUWLedgeGeometry::GetWallTrace(P, Start, End);
	TestEqual(TEXT("wall trace start"), Start, FVector(0.0, 0.0, 120.0));
	TestEqual(TEXT("wall trace end (radius + reach)"), End, FVector(64.0, 0.0, 120.0));

	const FHitResult Wall = MakeHit(FVector(50.0, 0.0, 120.0), FVector(-1.0, 0.0, 0.0));
	FUWLedgeGeometry::GetTopTrace(P, Wall, Start, End);
	TestEqual(TEXT("top trace start, inset 17 behind the face, above the band"), Start, FVector(67.0, 0.0, 230.0));
	TestEqual(TEXT("top trace end, below the band"), End, FVector(67.0, 0.0, 120.0));

	const FHitResult Top = MakeHit(FVector(67.0, 0.0, 180.0), FVector(0.0, 0.0, 1.0));
	FUWLedgeResult R;
	FString Why;
	TestTrue(TEXT("flat ledge 80 cm above centre is grabbable"), FUWLedgeGeometry::Evaluate(P, Wall, Top, R, &Why));
	TestEqual(TEXT("ledge point on the wall at top height"), R.LedgePoint, FVector(50.0, 0.0, 180.0));
	TestEqual(TEXT("hang: radius + gap off the wall, 70 below top"), R.HangLocation, FVector(14.0, 0.0, 110.0));
	TestEqual(TEXT("climb: radius + inset onto the ledge, half height + 2 above top"), R.ClimbLocation, FVector(94.0, 0.0, 270.0));
	TestEqual(TEXT("wall normal"), R.WallNormal, FVector(-1.0, 0.0, 0.0));

	// A 25 degree top is fine, a 40 degree top is not.
	const FVector Slope25(FMath::Sin(FMath::DegreesToRadians(25.0)), 0.0, FMath::Cos(FMath::DegreesToRadians(25.0)));
	const FVector Slope40(FMath::Sin(FMath::DegreesToRadians(40.0)), 0.0, FMath::Cos(FMath::DegreesToRadians(40.0)));
	TestTrue(TEXT("25 degree top grabbable"), FUWLedgeGeometry::Evaluate(P, Wall, MakeHit(Top.ImpactPoint, Slope25), R));
	TestFalse(TEXT("40 degree top refused"), FUWLedgeGeometry::Evaluate(P, Wall, MakeHit(Top.ImpactPoint, Slope40), R, &Why));
	TestEqual(TEXT("reason names the slope"), Why, FString(TEXT("ledge top too steep")));

	TestFalse(TEXT("top 150 above centre: above the band"),
		FUWLedgeGeometry::Evaluate(P, Wall, MakeHit(FVector(67.0, 0.0, 250.0), FVector::UpVector), R, &Why));
	TestEqual(TEXT("reason names the band"), Why, FString(TEXT("ledge outside height band")));
	TestFalse(TEXT("top 20 above centre: below the band"),
		FUWLedgeGeometry::Evaluate(P, Wall, MakeHit(FVector(67.0, 0.0, 120.0), FVector::UpVector), R));
	TestFalse(TEXT("wall behind the probe refused"),
		FUWLedgeGeometry::Evaluate(P, MakeHit(FVector(50.0, 0.0, 120.0), FVector(1.0, 0.0, 0.0)), Top, R));
	TestFalse(TEXT("slanted wall (normal z 0.5) refused"),
		FUWLedgeGeometry::Evaluate(P, MakeHit(FVector(50.0, 0.0, 120.0), FVector(-0.866, 0.0, 0.5)), Top, R));

	FHitResult NoTop;
	TestFalse(TEXT("no top hit refused"), FUWLedgeGeometry::Evaluate(P, Wall, NoTop, R));
	FHitResult Inside = Top;
	Inside.bStartPenetrating = true;
	TestFalse(TEXT("top trace starting inside geometry (wall continues up) refused"), FUWLedgeGeometry::Evaluate(P, Wall, Inside, R));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWPlatformerClimbPathTest, "UWMechanics.Platformer.Logic.ClimbPath", Flags)
bool FUWPlatformerClimbPathTest::RunTest(const FString& Parameters)
{
	const FVector A(14.0, 0.0, 110.0);
	const FVector B(94.0, 0.0, 270.0);
	TestEqual(TEXT("alpha 0 = start"), FUWLedgeGeometry::EvaluateClimbPath(A, B, 0.f), A);
	TestEqual(TEXT("alpha 1 = end"), FUWLedgeGeometry::EvaluateClimbPath(A, B, 1.f), B);
	const FVector Mid = FUWLedgeGeometry::EvaluateClimbPath(A, B, 0.6f);
	TestEqual(TEXT("end of rise: still over the hang spot"), Mid.X, 14.0, 0.01);
	TestEqual(TEXT("end of rise: at final height"), Mid.Z, 270.0, 0.01);
	const FVector Early = FUWLedgeGeometry::EvaluateClimbPath(A, B, 0.3f);
	TestEqual(TEXT("during rise: no forward motion into the lip"), Early.X, 14.0, 0.01);
	TestTrue(TEXT("during rise: between start and end height"), Early.Z > 110.0 && Early.Z < 270.0);
	TestEqual(TEXT("alpha clamps above 1"), FUWLedgeGeometry::EvaluateClimbPath(A, B, 3.f), B);
	return true;
}

// ---------------------------------------------------------------------------------------------
// Corner correction
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWPlatformerCornerCorrectionTest, "UWMechanics.Platformer.Logic.CornerCorrection", Flags)
bool FUWPlatformerCornerCorrectionTest::RunTest(const FString& Parameters)
{
	const FVector C = FVector::ZeroVector;
	FVector Nudge;

	TestTrue(TEXT("edge 30 cm off-axis (radius 34): nudge"), FUWCornerCorrection::ComputeNudge(C, 34.f, FVector(30.0, 0.0, 80.0), 15.f, 1.f, Nudge));
	TestEqual(TEXT("nudge = radius - offset + skin, away from the edge"), Nudge, FVector(-5.0, 0.0, 0.0));

	TestTrue(TEXT("diagonal edge"), FUWCornerCorrection::ComputeNudge(C, 34.f, FVector(20.0, 20.0, 80.0), 15.f, 1.f, Nudge));
	const double Expected = 34.0 - FMath::Sqrt(800.0) + 1.0;
	TestEqual(TEXT("diagonal nudge length"), Nudge.Size(), Expected, 0.001);
	TestTrue(TEXT("diagonal nudge direction"), FVector::DotProduct(Nudge.GetSafeNormal(), FVector(-1.0, -1.0, 0.0).GetSafeNormal()) > 0.999);
	TestEqual(TEXT("nudge is horizontal"), Nudge.Z, 0.0, 0.0001);

	// Negative controls.
	TestFalse(TEXT("flat ceiling dead centre: no nudge"), FUWCornerCorrection::ComputeNudge(C, 34.f, FVector(0.1, 0.0, 80.0), 15.f, 1.f, Nudge));
	TestFalse(TEXT("needs 25 cm, max 15: no nudge"), FUWCornerCorrection::ComputeNudge(C, 34.f, FVector(10.0, 0.0, 80.0), 15.f, 1.f, Nudge));
	TestFalse(TEXT("hit below centre is not a ceiling"), FUWCornerCorrection::ComputeNudge(C, 34.f, FVector(30.0, 0.0, -10.0), 15.f, 1.f, Nudge));
	TestTrue(TEXT("Nudge cleared on failure"), Nudge.IsZero());
	return true;
}

// ---------------------------------------------------------------------------------------------
// Air math
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWPlatformerAirMathTest, "UWMechanics.Platformer.Logic.AirMath", Flags)
bool FUWPlatformerAirMathTest::RunTest(const FString& Parameters)
{
	FUWPlatformerSettings S;
	S.GravityScaleMultiplier = 2.f;
	S.bApexHang = true;
	S.ApexVelocityThreshold = 100.f;
	S.ApexGravityMultiplier = 0.5f;
	S.bApexHangRequiresHeld = true;
	S.FallGravityMultiplier = 1.5f;
	S.bFastFall = true;
	S.FastFallGravityMultiplier = 3.f;
	S.bFallSpeedCap = true;
	S.MaxFallSpeed = 1800.f;
	S.FastFallMaxSpeed = 2600.f;
	S.bWallSlide = true;
	S.WallSlideMaxFallSpeed = 250.f;

	TestEqual(TEXT("rising fast: base x2"), FUWPlatformerAirMath::ComputeGravityMultiplier(S, 500.f, true, false), 2.f, 1e-4f);
	TestEqual(TEXT("apex, held: x2 x0.5"), FUWPlatformerAirMath::ComputeGravityMultiplier(S, 50.f, true, false), 1.f, 1e-4f);
	TestEqual(TEXT("apex, not held (requires held): no hang"), FUWPlatformerAirMath::ComputeGravityMultiplier(S, 50.f, false, false), 2.f, 1e-4f);
	TestEqual(TEXT("just past apex, not held: fall multiplier"), FUWPlatformerAirMath::ComputeGravityMultiplier(S, -50.f, false, false), 3.f, 1e-4f);
	TestEqual(TEXT("falling: x2 x1.5"), FUWPlatformerAirMath::ComputeGravityMultiplier(S, -500.f, true, false), 3.f, 1e-4f);
	TestEqual(TEXT("fast fall: x2 x3"), FUWPlatformerAirMath::ComputeGravityMultiplier(S, -500.f, true, true), 6.f, 1e-4f);
	TestEqual(TEXT("fast fall does not apply while still rising fast"), FUWPlatformerAirMath::ComputeGravityMultiplier(S, 500.f, true, true), 2.f, 1e-4f);

	TestEqual(TEXT("cap: normal"), FUWPlatformerAirMath::ComputeFallSpeedCap(S, false, false), 1800.f);
	TestEqual(TEXT("cap: fast fall"), FUWPlatformerAirMath::ComputeFallSpeedCap(S, true, false), 2600.f);
	TestEqual(TEXT("cap: wall slide wins"), FUWPlatformerAirMath::ComputeFallSpeedCap(S, true, true), 250.f);
	S.bFallSpeedCap = false;
	TestEqual(TEXT("cap disabled: 0 (none)"), FUWPlatformerAirMath::ComputeFallSpeedCap(S, false, false), 0.f);

	const FVector Platform(300.0, 0.0, 200.0);
	const FVector One(1.0, 1.0, 1.0);
	TestEqual(TEXT("already fully imparted: no correction"),
		FUWPlatformerAirMath::ComputePlatformCorrection(Platform, Platform, One, true), FVector::ZeroVector);
	TestEqual(TEXT("impart flags off: full platform velocity added"),
		FUWPlatformerAirMath::ComputePlatformCorrection(Platform, FVector::ZeroVector, One, true), Platform);
	TestEqual(TEXT("sinking platform, upward-only: imparted downward Z is removed"),
		FUWPlatformerAirMath::ComputePlatformCorrection(FVector(0.0, 0.0, -200.0), FVector(0.0, 0.0, -200.0), One, true), FVector(0.0, 0.0, 200.0));
	TestEqual(TEXT("half scale"),
		FUWPlatformerAirMath::ComputePlatformCorrection(Platform, Platform, FVector(0.5, 0.5, 0.5), false), FVector(-150.0, 0.0, -100.0));
	return true;
}

// ---------------------------------------------------------------------------------------------
// Presets and settings reflection
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWPlatformerPresetTest, "UWMechanics.Platformer.Profile.Presets", Flags)
bool FUWPlatformerPresetTest::RunTest(const FString& Parameters)
{
	const TArray<FName> Names = UUWPlatformerProfile::GetPresetNames();
	TestEqual(TEXT("three presets"), Names.Num(), 3);

	FUWPlatformerSettings Classic, Precision, Floaty;
	TestTrue(TEXT("Classic3D exists"), UUWPlatformerProfile::MakePreset(TEXT("Classic3D"), Classic));
	TestTrue(TEXT("Precision2D exists"), UUWPlatformerProfile::MakePreset(TEXT("Precision2D"), Precision));
	TestTrue(TEXT("lookup is case-insensitive"), UUWPlatformerProfile::MakePreset(TEXT("floaty"), Floaty));

	TestTrue(TEXT("Classic3D: jump chain on"), Classic.bJumpChain);
	TestEqual(TEXT("Classic3D: three chain stages"), Classic.GetChainLength(), 3);
	TestTrue(TEXT("Classic3D: each stage higher"), Classic.GetGroundJumpVelocity(0) < Classic.GetGroundJumpVelocity(1)
		&& Classic.GetGroundJumpVelocity(1) < Classic.GetGroundJumpVelocity(2));
	TestEqual(TEXT("Classic3D: stage 2 speed"), Classic.GetGroundJumpVelocity(2), 1550.f);
	TestTrue(TEXT("Classic3D: ledge grab, ground pound, long jump, wall kick"),
		Classic.bLedgeGrab && Classic.bGroundPound && Classic.bLongJump && Classic.bWallKick);
	TestFalse(TEXT("Classic3D: no wall slide"), Classic.bWallSlide);
	TestEqual(TEXT("Classic3D: no air jumps"), Classic.MaxAirJumps, 0);

	TestFalse(TEXT("Precision2D: no chain"), Precision.bJumpChain);
	TestTrue(TEXT("Precision2D: fast fall + wall slide + corner correction"), Precision.bFastFall && Precision.bWallSlide && Precision.bCornerCorrection);
	TestFalse(TEXT("Precision2D: no ledge grab"), Precision.bLedgeGrab);
	TestTrue(TEXT("Precision2D: stronger cut than Classic3D"), Precision.JumpCutFactor < Classic.JumpCutFactor);

	TestEqual(TEXT("Floaty: two air jumps"), Floaty.MaxAirJumps, 2);
	TestTrue(TEXT("Floaty: lighter than default gravity"), Floaty.GravityScaleMultiplier < 1.f);
	TestTrue(TEXT("Floaty: slowest fall cap"), Floaty.MaxFallSpeed < Precision.MaxFallSpeed && Floaty.MaxFallSpeed < Classic.MaxFallSpeed);
	TestTrue(TEXT("Floaty: most generous coyote"), Floaty.CoyoteTime > Classic.CoyoteTime);

	FUWPlatformerSettings Untouched;
	Untouched.MaxAirJumps = 7;
	TestFalse(TEXT("unknown preset refused"), UUWPlatformerProfile::MakePreset(TEXT("Nonexistent"), Untouched));
	TestEqual(TEXT("unknown preset leaves output untouched"), Untouched.MaxAirJumps, 7);

	const UUWPlatformerProfile* Asset = UUWPlatformerProfile::CreatePresetProfile(TEXT("Floaty"));
	TestNotNull(TEXT("preset profile asset created"), Asset);
	if (Asset)
	{
		TestEqual(TEXT("asset carries the preset"), Asset->Settings.MaxAirJumps, 2);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWPlatformerSettingsReflectionTest, "UWMechanics.Platformer.Profile.ParamReflection", Flags)
bool FUWPlatformerSettingsReflectionTest::RunTest(const FString& Parameters)
{
	FUWPlatformerSettings S;
	FString Err;
	TestTrue(TEXT("int by name"), UUWPlatformerComponent::ImportSettingsValue(S, TEXT("MaxAirJumps"), TEXT("3"), &Err));
	TestEqual(TEXT("MaxAirJumps = 3"), S.MaxAirJumps, 3);
	TestTrue(TEXT("case-insensitive name"), UUWPlatformerComponent::ImportSettingsValue(S, TEXT("coyotetime"), TEXT("0.25"), &Err));
	TestEqual(TEXT("CoyoteTime = 0.25"), S.CoyoteTime, 0.25f, 1e-5f);
	TestTrue(TEXT("bool"), UUWPlatformerComponent::ImportSettingsValue(S, TEXT("bWallSlide"), TEXT("true"), &Err));
	TestTrue(TEXT("bWallSlide set"), S.bWallSlide);
	TestTrue(TEXT("array"), UUWPlatformerComponent::ImportSettingsValue(S, TEXT("JumpChainVelocities"), TEXT("(100,200)"), &Err));
	TestEqual(TEXT("array has 2 entries"), S.JumpChainVelocities.Num(), 2);
	if (S.JumpChainVelocities.Num() == 2)
	{
		TestEqual(TEXT("second entry"), S.JumpChainVelocities[1], 200.f);
	}

	FString Out;
	TestTrue(TEXT("export"), UUWPlatformerComponent::ExportSettingsValue(S, TEXT("MaxAirJumps"), Out));
	TestEqual(TEXT("exported value"), Out, FString(TEXT("3")));

	// Negative controls: none of these may change the struct.
	TestFalse(TEXT("unknown name refused"), UUWPlatformerComponent::ImportSettingsValue(S, TEXT("NoSuchField"), TEXT("1"), &Err));
	TestTrue(TEXT("error names the field"), Err.Contains(TEXT("NoSuchField")));
	TestFalse(TEXT("non-number refused"), UUWPlatformerComponent::ImportSettingsValue(S, TEXT("MaxAirJumps"), TEXT("lots"), &Err));
	TestEqual(TEXT("MaxAirJumps unchanged"), S.MaxAirJumps, 3);
	TestFalse(TEXT("non-bool refused"), UUWPlatformerComponent::ImportSettingsValue(S, TEXT("bWallSlide"), TEXT("maybe"), &Err));
	TestTrue(TEXT("bWallSlide unchanged"), S.bWallSlide);

	FUWPlatformerSettings Bad;
	Bad.CoyoteTime = -1.f;
	Bad.JumpChainVelocities.Reset();
	Bad.LedgeMinHeightAboveCenter = 200.f;
	Bad.LedgeMaxHeightAboveCenter = 50.f;
	Bad.Sanitize();
	TestEqual(TEXT("sanitize: negative window -> 0"), Bad.CoyoteTime, 0.f);
	TestEqual(TEXT("sanitize: empty chain gets one stage"), Bad.JumpChainVelocities.Num(), 1);
	TestTrue(TEXT("sanitize: ledge band ordered"), Bad.LedgeMinHeightAboveCenter <= Bad.LedgeMaxHeightAboveCenter);
	TestTrue(TEXT("param names listed"), UUWPlatformerComponent::GetSettingsParamNames().Contains(TEXT("WallKickWindow")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWPlatformerTagsTest, "UWMechanics.Platformer.Tags.Registered", Flags)
bool FUWPlatformerTagsTest::RunTest(const FString& Parameters)
{
	const EUWPlatformerState States[] = { EUWPlatformerState::Grounded, EUWPlatformerState::Airborne, EUWPlatformerState::WallSlide,
		EUWPlatformerState::LedgeHang, EUWPlatformerState::LedgeClimb, EUWPlatformerState::GroundPound };
	TSet<FGameplayTag> Seen;
	for (EUWPlatformerState State : States)
	{
		const FGameplayTag Tag = UUWPlatformerComponent::GetStateTag(State);
		TestTrue(FString::Printf(TEXT("state %d tag registered"), static_cast<int32>(State)), Tag.IsValid());
		TestTrue(TEXT("state tag under UW.Platformer.State"), Tag.MatchesTag(UWPlatformerTags::State_Grounded.GetTag().RequestDirectParent()));
		Seen.Add(Tag);
	}
	TestEqual(TEXT("six distinct state tags"), Seen.Num(), 6);
	TestFalse(TEXT("Inactive has no tag"), UUWPlatformerComponent::GetStateTag(EUWPlatformerState::Inactive).IsValid());
	TestTrue(TEXT("event tags under the parent channel"), UWPlatformerTags::Event_WallKick.GetTag().MatchesTag(UWPlatformerTags::Event));
	TestTrue(TEXT("move tag registered"), UWPlatformerTags::Move_LongJump.GetTag().IsValid());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
