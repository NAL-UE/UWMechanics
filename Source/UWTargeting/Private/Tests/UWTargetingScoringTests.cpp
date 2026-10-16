// Copyright NALWorlds Team. All Rights Reserved.
//
// Pure-logic tests: scoring, ranking, switching, break policy, switch input gate, rotation math.
// No world is needed; every case is exact arithmetic against FUWTargetScoring & co.

#include "UWTargetingTypes.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UWTargetingScoringTest
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter;

	/** View at the origin looking down +X (right = +Y, up = +Z). */
	FUWTargetView ForwardView()
	{
		return FUWTargetView::Make(FVector::ZeroVector, FRotator(0.0, 0.0, 0.0));
	}

	FUWTargetCandidate Make(int32 Id, const FVector& Location, float Priority = 0.5f)
	{
		FUWTargetCandidate Candidate;
		Candidate.Id = Id;
		Candidate.Location = Location;
		Candidate.Priority = Priority;
		return Candidate;
	}

	/** Id of Candidates[Index], or INDEX_NONE when the selector found nothing (never indexes out of range). */
	int32 IdAt(const TArray<FUWTargetCandidate>& Candidates, int32 Index)
	{
		return Candidates.IsValidIndex(Index) ? Candidates[Index].Id : INDEX_NONE;
	}
}

using namespace UWTargetingScoringTest;

// ─────────────────────────────── Scoring order ───────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWTargetingScoringOrderTest, "UWMechanics.Targeting.Scoring.Order", Flags)
bool FUWTargetingScoringOrderTest::RunTest(const FString& Parameters)
{
	const FUWTargetView View = ForwardView();
	const FUWTargetScoringParams Params;

	// Near and dead ahead, near but 21.8 deg off-axis, far and dead ahead.
	TArray<FUWTargetCandidate> Candidates = {
		Make(10, FVector(1500.0, 0.0, 0.0)),
		Make(11, FVector(500.0, 200.0, 0.0)),
		Make(12, FVector(500.0, 0.0, 0.0)),
	};

	// Hand-computed: weights 0.6/0.4/0.25, range [50, 2000], cone 45.
	const float NearAhead = (0.6f * (1.f - 450.f / 1950.f) + 0.4f * 1.f + 0.25f * 0.5f) / 1.25f;
	TestEqual(TEXT("near/ahead score matches the weighted formula"), FUWTargetScoring::Score(Candidates[2], View, Params), NearAhead, 1e-4f);

	const TArray<int32> Ranked = FUWTargetScoring::Rank(Candidates, View, Params);
	if (!TestEqual(TEXT("all three are eligible"), Ranked.Num(), 3))
	{
		return false;
	}
	TestEqual(TEXT("1st: near and ahead"), Candidates[Ranked[0]].Id, 12);
	TestEqual(TEXT("2nd: near, off-axis"), Candidates[Ranked[1]].Id, 11);
	TestEqual(TEXT("3rd: far"), Candidates[Ranked[2]].Id, 10);
	TestEqual(TEXT("SelectBest agrees with Rank"), FUWTargetScoring::SelectBest(Candidates, View, Params), 2);

	for (const FUWTargetCandidate& Candidate : Candidates)
	{
		const float Score = FUWTargetScoring::Score(Candidate, View, Params);
		TestTrue(TEXT("scores lie in [0,1]"), Score >= 0.f && Score <= 1.f);
	}

	// ExcludeId removes the winner and the runner-up takes over.
	TestEqual(TEXT("excluding the best yields the runner-up"), FUWTargetScoring::SelectBest(Candidates, View, Params, 12), 1);

	// Exact ties: same place, same priority -> lower Id first, independent of input order.
	TArray<FUWTargetCandidate> Tied = { Make(7, FVector(800.0, 0.0, 0.0)), Make(3, FVector(800.0, 0.0, 0.0)) };
	TestEqual(TEXT("ties break on lower Id"), IdAt(Tied, FUWTargetScoring::SelectBest(Tied, View, Params)), 3);

	// Negative controls: nothing to choose from.
	TestEqual(TEXT("empty list -> INDEX_NONE"), FUWTargetScoring::SelectBest(TArray<FUWTargetCandidate>(), View, Params), INDEX_NONE);
	TArray<FUWTargetCandidate> AllBehind = { Make(1, FVector(-500.0, 0.0, 0.0)), Make(2, FVector(-900.0, 50.0, 0.0)) };
	TestEqual(TEXT("everything behind -> INDEX_NONE"), FUWTargetScoring::SelectBest(AllBehind, View, Params), INDEX_NONE);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWTargetingScoringPriorityTest, "UWMechanics.Targeting.Scoring.PriorityBias", Flags)
bool FUWTargetingScoringPriorityTest::RunTest(const FString& Parameters)
{
	const FUWTargetView View = ForwardView();
	FUWTargetScoringParams Params;

	// A boss (priority 1) farther away versus a minion (priority 0) nearer, both dead ahead.
	TArray<FUWTargetCandidate> Candidates = { Make(1, FVector(1000.0, 0.0, 0.0), 1.f), Make(2, FVector(800.0, 0.0, 0.0), 0.f) };
	TestEqual(TEXT("priority outweighs 200cm of distance"), IdAt(Candidates, FUWTargetScoring::SelectBest(Candidates, View, Params)), 1);

	// Negative control: without the priority weight the nearer minion wins.
	Params.PriorityWeight = 0.f;
	TestEqual(TEXT("with PriorityWeight 0 distance decides"), IdAt(Candidates, FUWTargetScoring::SelectBest(Candidates, View, Params)), 2);

	// All weights zero: every eligible candidate scores 0, the nearer wins the tie.
	Params.DistanceWeight = 0.f;
	Params.ViewAngleWeight = 0.f;
	TestEqual(TEXT("zero weights score 0"), FUWTargetScoring::Score(Candidates[0], View, Params), 0.f);
	TestEqual(TEXT("zero weights fall back to distance tie-break"), IdAt(Candidates, FUWTargetScoring::SelectBest(Candidates, View, Params)), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWTargetingScoringRejectTest, "UWMechanics.Targeting.Scoring.Rejections", Flags)
bool FUWTargetingScoringRejectTest::RunTest(const FString& Parameters)
{
	const FUWTargetView View = ForwardView();
	const FUWTargetScoringParams Params;

	auto ReasonFor = [&](const FUWTargetCandidate& Candidate, bool bCheckLOS = true, float Cone = -1.f)
	{
		EUWTargetRejectReason Reason = EUWTargetRejectReason::Self;
		FUWTargetScoring::Score(Candidate, View, Params, &Reason, bCheckLOS, Cone);
		return Reason;
	};

	const FUWTargetCandidate Good = Make(0, FVector(1000.0, 0.0, 0.0));
	TestEqual(TEXT("control: a valid candidate has no reject reason"), ReasonFor(Good), EUWTargetRejectReason::None);

	FUWTargetCandidate C = Good;
	C.bEnabled = false;
	TestEqual(TEXT("disabled"), ReasonFor(C), EUWTargetRejectReason::Disabled);
	TestEqual(TEXT("rejected scores are -1"), FUWTargetScoring::Score(C, View, Params), -1.f);

	C = Good;
	C.bPassesFilter = false;
	TestEqual(TEXT("filtered"), ReasonFor(C), EUWTargetRejectReason::FilteredOut);

	C = Good;
	C.bHasCapacity = false;
	TestEqual(TEXT("at capacity"), ReasonFor(C), EUWTargetRejectReason::AtCapacity);

	TestEqual(TEXT("out of range"), ReasonFor(Make(0, FVector(2500.0, 0.0, 0.0))), EUWTargetRejectReason::OutOfRange);
	TestEqual(TEXT("too close"), ReasonFor(Make(0, FVector(20.0, 0.0, 0.0))), EUWTargetRejectReason::TooClose);
	TestEqual(TEXT("behind the view"), ReasonFor(Make(0, FVector(-1000.0, 0.0, 0.0))), EUWTargetRejectReason::OutsideCone);
	TestEqual(TEXT("outside the 45 deg cone (50 deg)"), ReasonFor(Make(0, FVector(500.0, 596.0, 0.0))), EUWTargetRejectReason::OutsideCone);
	TestEqual(TEXT("...but inside an 80 deg cone override"), ReasonFor(Make(0, FVector(500.0, 596.0, 0.0)), true, 80.f), EUWTargetRejectReason::None);

	C = Good;
	C.bHasLineOfSight = false;
	TestEqual(TEXT("no line of sight"), ReasonFor(C), EUWTargetRejectReason::NoLineOfSight);
	TestEqual(TEXT("LOS skipped when the caller traces later"), ReasonFor(C, false), EUWTargetRejectReason::None);
	FUWTargetScoringParams NoLOS = Params;
	NoLOS.bRequireLineOfSight = false;
	TestTrue(TEXT("LOS ignored when not required"), FUWTargetScoring::Score(C, View, NoLOS) >= 0.f);

	// Order: state rejections come before geometry (a disabled, far target reports Disabled).
	C = Make(0, FVector(5000.0, 0.0, 0.0));
	C.bEnabled = false;
	TestEqual(TEXT("state checks precede range"), ReasonFor(C), EUWTargetRejectReason::Disabled);

	// Per-target override extends range.
	C = Make(0, FVector(2500.0, 0.0, 0.0));
	C.MaxDistanceOverride = 3000.f;
	TestEqual(TEXT("MaxDistanceOverride extends range"), ReasonFor(C), EUWTargetRejectReason::None);

	// Distance is measured from the pivot, angle from the origin.
	const FUWTargetView ThirdPerson = FUWTargetView::Make(FVector(-400.0, 0.0, 0.0), FRotator(0.0, 0.0, 0.0), FVector::ZeroVector);
	EUWTargetRejectReason Reason = EUWTargetRejectReason::None;
	FUWTargetScoring::Score(Make(0, FVector(1900.0, 0.0, 0.0)), ThirdPerson, Params, &Reason);
	TestEqual(TEXT("1900 from the pawn is in range although 2300 from the camera"), Reason, EUWTargetRejectReason::None);
	return true;
}

// ─────────────────────────────── Switching ───────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWTargetingSwitchTest, "UWMechanics.Targeting.Switch.LeftRight", Flags)
bool FUWTargetingSwitchTest::RunTest(const FString& Parameters)
{
	const FUWTargetView View = ForwardView();
	const FUWTargetScoringParams Params;

	TArray<FUWTargetCandidate> Candidates = {
		Make(0, FVector(1000.0, 0.0, 0.0)),     // current, screen centre
		Make(1, FVector(1000.0, 300.0, 0.0)),   // near right
		Make(2, FVector(1000.0, 700.0, 0.0)),   // far right
		Make(3, FVector(1000.0, -500.0, 0.0)),  // left
		Make(4, FVector(1000.0, 0.0, 400.0)),   // above
	};
	const FVector Current = Candidates[0].Location;

	TestEqual(TEXT("right picks the nearest on the right"), FUWTargetScoring::SelectSwitch(Candidates, View, Params, Current, 0, FVector2D(1.0, 0.0)), 1);
	TestEqual(TEXT("left picks the left one"), FUWTargetScoring::SelectSwitch(Candidates, View, Params, Current, 0, FVector2D(-1.0, 0.0)), 3);
	TestEqual(TEXT("up picks the one above"), FUWTargetScoring::SelectSwitch(Candidates, View, Params, Current, 0, FVector2D(0.0, 1.0)), 4);
	TestEqual(TEXT("from near-right, right continues to far-right"),
		FUWTargetScoring::SelectSwitch(Candidates, View, Params, Candidates[1].Location, 1, FVector2D(1.0, 0.0)), 2);
	TestEqual(TEXT("from near-right, left returns to centre"),
		FUWTargetScoring::SelectSwitch(Candidates, View, Params, Candidates[1].Location, 1, FVector2D(-1.0, 0.0)), 0);

	// Negative controls.
	TestEqual(TEXT("nothing right of the rightmost"),
		FUWTargetScoring::SelectSwitch(Candidates, View, Params, Candidates[2].Location, 2, FVector2D(1.0, 0.0)), INDEX_NONE);
	TestEqual(TEXT("nothing below"), FUWTargetScoring::SelectSwitch(Candidates, View, Params, Current, 0, FVector2D(0.0, -1.0)), INDEX_NONE);
	TestEqual(TEXT("zero direction never switches"), FUWTargetScoring::SelectSwitch(Candidates, View, Params, Current, 0, FVector2D::ZeroVector), INDEX_NONE);

	// An ineligible candidate is skipped in favour of the next one that way.
	TArray<FUWTargetCandidate> WithDisabled = Candidates;
	WithDisabled[1].bEnabled = false;
	TestEqual(TEXT("disabled near-right is skipped"), FUWTargetScoring::SelectSwitch(WithDisabled, View, Params, Current, 0, FVector2D(1.0, 0.0)), 2);
	WithDisabled[2].bHasLineOfSight = false;
	TestEqual(TEXT("hidden far-right too -> nothing"), FUWTargetScoring::SelectSwitch(WithDisabled, View, Params, Current, 0, FVector2D(1.0, 0.0)), INDEX_NONE);

	// Direction deviation: a diagonal target (45 deg) counts as "right" at 60 deg tolerance, not at 30.
	TArray<FUWTargetCandidate> Diagonal = { Candidates[0], Make(5, FVector(1000.0, 300.0, 300.0)) };
	TestEqual(TEXT("45 deg diagonal is right within 60 deg"), FUWTargetScoring::SelectSwitch(Diagonal, View, Params, Current, 0, FVector2D(1.0, 0.0)), 1);
	FUWTargetScoringParams Strict = Params;
	Strict.SwitchMaxDirectionDeviation = 30.f;
	TestEqual(TEXT("...but not within 30 deg"), FUWTargetScoring::SelectSwitch(Diagonal, View, Strict, Current, 0, FVector2D(1.0, 0.0)), INDEX_NONE);

	// Deviation penalty: a slightly nearer but diagonal target loses to a straight-right one.
	TArray<FUWTargetCandidate> Penalty = { Candidates[0], Make(6, FVector(1000.0, 200.0, 200.0)), Make(7, FVector(1000.0, 330.0, 0.0)) };
	TestEqual(TEXT("straight-right beats a nearer diagonal"), IdAt(Penalty, FUWTargetScoring::SelectSwitch(Penalty, View, Params, Current, 0, FVector2D(1.0, 0.0))), 7);

	// The switch cone is wider than the acquisition cone: 60 deg off-axis can be switched to.
	TArray<FUWTargetCandidate> Wide = { Candidates[0], Make(8, FVector(600.0, 1039.0, 0.0)) };
	TestEqual(TEXT("60 deg target reachable by switching"), FUWTargetScoring::SelectSwitch(Wide, View, Params, Current, 0, FVector2D(1.0, 0.0)), 1);
	TestEqual(TEXT("...though not by acquisition"), FUWTargetScoring::SelectBest(TArray<FUWTargetCandidate>{ Wide[1] }, View, Params), INDEX_NONE);

	FVector2D Plane;
	TestFalse(TEXT("points behind do not project"), FUWTargetScoring::ProjectToViewPlane(View, FVector(-10.0, 0.0, 0.0), Plane));
	TestTrue(TEXT("points ahead project"), FUWTargetScoring::ProjectToViewPlane(View, FVector(1000.0, 500.0, -250.0), Plane));
	TestEqual(TEXT("projection x = right/depth"), Plane.X, 0.5, 1e-6);
	TestEqual(TEXT("projection y = up/depth"), Plane.Y, -0.25, 1e-6);
	return true;
}

// ─────────────────────────────── Break policy ───────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWTargetingBreakTest, "UWMechanics.Targeting.Break.Policy", Flags)
bool FUWTargetingBreakTest::RunTest(const FString& Parameters)
{
	float Lost = 0.f;
	TestEqual(TEXT("control: valid, near, visible holds"), FUWLockBreakEvaluator::Evaluate(true, true, 1000.f, 2200.f, true, 2.f, 0.1f, Lost), EUWTargetUnlockReason::None);

	TestEqual(TEXT("destroyed"), FUWLockBreakEvaluator::Evaluate(false, true, 0.f, 2200.f, true, 2.f, 0.1f, Lost), EUWTargetUnlockReason::TargetDestroyed);
	TestEqual(TEXT("disabled"), FUWLockBreakEvaluator::Evaluate(true, false, 0.f, 2200.f, true, 2.f, 0.1f, Lost), EUWTargetUnlockReason::TargetDisabled);
	TestEqual(TEXT("out of range"), FUWLockBreakEvaluator::Evaluate(true, true, 2201.f, 2200.f, true, 2.f, 0.1f, Lost), EUWTargetUnlockReason::OutOfRange);
	TestEqual(TEXT("exactly at the limit holds"), FUWLockBreakEvaluator::Evaluate(true, true, 2200.f, 2200.f, true, 2.f, 0.1f, Lost), EUWTargetUnlockReason::None);

	// LOS timeout accumulates and breaks at the timeout.
	Lost = 0.f;
	TestEqual(TEXT("0.5s lost: hold"), FUWLockBreakEvaluator::Evaluate(true, true, 500.f, 2200.f, false, 1.f, 0.5f, Lost), EUWTargetUnlockReason::None);
	TestEqual(TEXT("accumulated 0.5"), Lost, 0.5f, 1e-6f);
	TestEqual(TEXT("0.9s lost: hold"), FUWLockBreakEvaluator::Evaluate(true, true, 500.f, 2200.f, false, 1.f, 0.4f, Lost), EUWTargetUnlockReason::None);
	TestEqual(TEXT("1.0s lost: break"), FUWLockBreakEvaluator::Evaluate(true, true, 500.f, 2200.f, false, 1.f, 0.1f, Lost), EUWTargetUnlockReason::LineOfSightLost);

	// Negative control: regaining sight resets the accumulator, so a later short loss does not break.
	Lost = 0.f;
	FUWLockBreakEvaluator::Evaluate(true, true, 500.f, 2200.f, false, 1.f, 0.9f, Lost);
	TestEqual(TEXT("seen again: hold"), FUWLockBreakEvaluator::Evaluate(true, true, 500.f, 2200.f, true, 1.f, 0.1f, Lost), EUWTargetUnlockReason::None);
	TestEqual(TEXT("accumulator reset"), Lost, 0.f);
	TestEqual(TEXT("fresh 0.5s loss holds"), FUWLockBreakEvaluator::Evaluate(true, true, 500.f, 2200.f, false, 1.f, 0.5f, Lost), EUWTargetUnlockReason::None);

	// Timeout <= 0 is immediate (TargetSystem semantics).
	Lost = 0.f;
	TestEqual(TEXT("zero timeout breaks at once"), FUWLockBreakEvaluator::Evaluate(true, true, 500.f, 2200.f, false, 0.f, 0.016f, Lost), EUWTargetUnlockReason::LineOfSightLost);

	// Precedence: distance beats LOS (more specific cause first in the order destroyed/disabled/range/LOS).
	Lost = 5.f;
	TestEqual(TEXT("range reported before LOS"), FUWLockBreakEvaluator::Evaluate(true, true, 3000.f, 2200.f, false, 1.f, 0.1f, Lost), EUWTargetUnlockReason::OutOfRange);
	return true;
}

// ─────────────────────────────── Switch input gate ───────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWTargetingInputGateTest, "UWMechanics.Targeting.Switch.InputGate", Flags)
bool FUWTargetingInputGateTest::RunTest(const FString& Parameters)
{
	const FUWSwitchInputSettings Settings; // threshold 0.08, window 0.2, cooldown 0.25, dead zone 0.05, release required
	FUWSwitchInputGate Gate;
	FVector2D Dir;

	TestFalse(TEXT("0.05 buffered: below threshold"), Gate.Feed(Settings, FVector2D(1.0, 0.0), 0.05f, Dir));
	if (!TestTrue(TEXT("0.10 buffered: fires"), Gate.Feed(Settings, FVector2D(1.0, 0.0), 0.05f, Dir)))
	{
		return false;
	}
	TestTrue(TEXT("fires to the right"), Dir.Equals(FVector2D(1.0, 0.0), 1e-6));

	// Holding the stick does not repeat.
	bool bRepeated = false;
	for (int32 Frame = 0; Frame < 20; ++Frame)
	{
		bRepeated |= Gate.Feed(Settings, FVector2D(1.0, 0.0), 0.05f, Dir);
	}
	TestFalse(TEXT("one flick, one switch"), bRepeated);

	// Release, then flick left during the cooldown: refused until the cooldown expires.
	FUWSwitchInputGate Cool;
	Cool.Feed(Settings, FVector2D(1.0, 0.0), 0.1f, Dir); // fires (0.1 > 0.08), cooldown 0.25
	Cool.Feed(Settings, FVector2D::ZeroVector, 0.05f, Dir); // release; cooldown 0.2
	TestFalse(TEXT("cooldown blocks an immediate second flick"), Cool.Feed(Settings, FVector2D(-1.0, 0.0), 0.1f, Dir)); // cooldown 0.1
	TestFalse(TEXT("still cooling"), Cool.Feed(Settings, FVector2D(-1.0, 0.0), 0.05f, Dir)); // cooldown 0.05
	bool bFiredLeft = false;
	for (int32 Frame = 0; Frame < 6 && !bFiredLeft; ++Frame)
	{
		bFiredLeft = Cool.Feed(Settings, FVector2D(-1.0, 0.0), 0.05f, Dir);
	}
	TestTrue(TEXT("fires once the cooldown expires"), bFiredLeft);
	TestTrue(TEXT("...to the left"), Dir.Equals(FVector2D(-1.0, 0.0), 1e-6));

	// Negative controls: stick noise in the dead zone and slow drift never switch.
	FUWSwitchInputGate Noise;
	bool bNoiseFired = false;
	for (int32 Frame = 0; Frame < 200; ++Frame)
	{
		bNoiseFired |= Noise.Feed(Settings, FVector2D(0.04, -0.04), 0.05f, Dir);
	}
	TestFalse(TEXT("dead-zone noise never fires"), bNoiseFired);

	FUWSwitchInputGate Drift;
	bool bDriftFired = false;
	for (int32 Frame = 0; Frame < 200; ++Frame)
	{
		bDriftFired |= Drift.Feed(Settings, FVector2D(0.3, 0.0), 0.05f, Dir); // 0.06 per 0.2s window < 0.08
	}
	TestFalse(TEXT("slow camera pan never fires"), bDriftFired);

	// Without the release requirement a held stick repeats after each cooldown.
	FUWSwitchInputSettings Repeat = Settings;
	Repeat.bRequireReleaseBetweenSwitches = false;
	FUWSwitchInputGate Held;
	int32 Fires = 0;
	for (int32 Frame = 0; Frame < 20; ++Frame) // 1 second
	{
		Fires += Held.Feed(Repeat, FVector2D(1.0, 0.0), 0.05f, Dir) ? 1 : 0;
	}
	TestTrue(TEXT("held stick repeats when release is not required"), Fires >= 2 && Fires <= 4);

	Held.Reset();
	TestEqual(TEXT("Reset clears cooldown"), Held.CooldownRemaining, 0.f);
	return true;
}

// ─────────────────────────────── Rotation ───────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWTargetingRotationTest, "UWMechanics.Targeting.Rotation.Math", Flags)
bool FUWTargetingRotationTest::RunTest(const FString& Parameters)
{
	const FRotator Level = FUWLockOnRotationMath::ComputeDesired(FVector::ZeroVector, FVector(1000.0, 0.0, 0.0), -10.f, -50.f, 30.f);
	TestEqual(TEXT("level target: pitch = offset"), Level.Pitch, -10.0, 1e-3);
	TestEqual(TEXT("level target: yaw 0"), Level.Yaw, 0.0, 1e-3);

	const FRotator Side = FUWLockOnRotationMath::ComputeDesired(FVector::ZeroVector, FVector(0.0, 1000.0, 0.0), 0.f, -50.f, 30.f);
	TestEqual(TEXT("target on +Y: yaw 90"), Side.Yaw, 90.0, 1e-3);
	TestEqual(TEXT("roll always 0"), Side.Roll, 0.0);

	const FRotator High = FUWLockOnRotationMath::ComputeDesired(FVector::ZeroVector, FVector(1000.0, 0.0, 1000.0), -10.f, -50.f, 30.f);
	TestEqual(TEXT("45 - 10 = 35 clamps to 30"), High.Pitch, 30.0, 1e-3);
	const FRotator Low = FUWLockOnRotationMath::ComputeDesired(FVector::ZeroVector, FVector(1000.0, 0.0, -2000.0), -10.f, -50.f, 30.f);
	TestEqual(TEXT("-73 clamps to -50"), Low.Pitch, -50.0, 1e-3);

	TestEqual(TEXT("distance pitch at 1000cm"), FUWLockOnRotationMath::DistancePitchOffset(1000.f, -0.02f, 20.f, -50.f, 30.f), 0.f, 1e-4f);
	TestEqual(TEXT("distance pitch at 100cm"), FUWLockOnRotationMath::DistancePitchOffset(100.f, -0.02f, 20.f, -50.f, 30.f), -18.f, 1e-4f);
	TestEqual(TEXT("distance pitch at 5000cm clamps"), FUWLockOnRotationMath::DistancePitchOffset(5000.f, -0.02f, 20.f, -50.f, 30.f), 30.f, 1e-4f);

	const FRotator Current(0.0, 0.0, 0.0);
	const FRotator Near(0.0, 0.3, 0.0);
	TestEqual(TEXT("inside the sleep tolerance nothing moves"), FUWLockOnRotationMath::Interp(Current, Near, 0.016f, 10.f, 0.5f), Current);
	const FRotator Far(0.0, 60.0, 0.0);
	TestEqual(TEXT("speed 0 snaps"), FUWLockOnRotationMath::Interp(Current, Far, 0.016f, 0.f, 0.5f), Far);
	const FRotator Step = FUWLockOnRotationMath::Interp(Current, Far, 0.016f, 10.f, 0.5f);
	TestTrue(TEXT("interpolation moves part of the way"), Step.Yaw > 1.0 && Step.Yaw < 60.0);
	TestTrue(TEXT("interpolation moves toward the target"), FMath::Abs(Step.Yaw - 60.0) < 60.0);
	return true;
}

// ─────────────────────────────── Soft-target cone ───────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWTargetingSoftConeTest, "UWMechanics.Targeting.Scoring.SoftTargetCone", Flags)
bool FUWTargetingSoftConeTest::RunTest(const FString& Parameters)
{
	const FUWTargetView View = ForwardView();
	const FUWTargetScoringParams Params;

	// 21.8 deg and 5 deg off-axis.
	TArray<FUWTargetCandidate> Candidates = { Make(0, FVector(1000.0, 400.0, 0.0)), Make(1, FVector(1143.0, 100.0, 0.0)) };

	const TArray<int32> Narrow = FUWTargetScoring::Rank(Candidates, View, Params, true, INDEX_NONE, 10.f);
	TestEqual(TEXT("10 deg cone keeps only the 5 deg target"), Narrow.Num(), 1);
	if (Narrow.Num() == 1)
	{
		TestEqual(TEXT("...which is the 5 deg one"), Candidates[Narrow[0]].Id, 1);
	}

	const TArray<int32> Wide = FUWTargetScoring::Rank(Candidates, View, Params, true, INDEX_NONE, 30.f);
	TestEqual(TEXT("30 deg cone keeps both"), Wide.Num(), 2);

	const TArray<int32> Tiny = FUWTargetScoring::Rank(Candidates, View, Params, true, INDEX_NONE, 2.f);
	TestEqual(TEXT("negative control: a 2 deg cone keeps none"), Tiny.Num(), 0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
