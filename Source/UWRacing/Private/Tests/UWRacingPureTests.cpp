// Copyright NALWorlds Team. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "Math/RandomStream.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UWCatchUpModel.h"
#include "UWRaceGhost.h"
#include "UWRaceItemTable.h"
#include "UWRaceProgress.h"
#include "UWRaceStateMachine.h"
#include "UWRacingAIComponent.h"
#include "UWRacingTags.h"

namespace UWRacingTest
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter;

	/** L = 1000, gates at 0/250/500/750, half width 100. */
	FUWRaceGateSet MakeLoop()
	{
		return FUWRaceGateSet::MakeEvenlySpaced(1000.0f, 4, true, 100.0f);
	}

	/** Drives a tracker from its current distance forward by Total in Step increments. */
	int32 Drive(FUWLapTracker& T, const FUWRaceGateSet& G, float Total, float Step, float Lateral = 0.0f, TArray<FUWLapEvent>* Events = nullptr)
	{
		int32 Accepted = 0;
		float Travelled = 0.0f;
		while (Travelled < Total - KINDA_SMALL_NUMBER)
		{
			const float D = FMath::Min(Step, Total - Travelled);
			Travelled += D;
			Accepted += T.Update(G, G.WrapForward(T.CurrentDistance + D), Lateral, Events);
		}
		return Accepted;
	}
}

using namespace UWRacingTest;

// ---------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWRacingTagsRegisteredTest, "UWMechanics.Racing.Tags.Registered", UWRacingTest::Flags)
bool FUWRacingTagsRegisteredTest::RunTest(const FString&)
{
	// An unregistered native tag would be EMPTY and silently match everything (TESTING.md §3).
	TestTrue(TEXT("LapCompleted"), UWRacingTags::Message_LapCompleted.GetTag().IsValid());
	TestTrue(TEXT("PositionChanged"), UWRacingTags::Message_PositionChanged.GetTag().IsValid());
	TestTrue(TEXT("Finished"), UWRacingTags::Message_Finished.GetTag().IsValid());
	TestTrue(TEXT("Item.Boost"), UWRacingTags::Item_Boost.GetTag().IsValid());
	TestTrue(TEXT("Item.Storm"), UWRacingTags::Item_Storm.GetTag().IsValid());
	TestTrue(TEXT("Effect.CatchUp"), UWRacingTags::Effect_CatchUp.GetTag().IsValid());
	TestEqual(TEXT("tag name"), UWRacingTags::Message_LapCompleted.GetTag().ToString(), FString(TEXT("UW.Racing.Message.LapCompleted")));
	TestNotEqual(TEXT("distinct tags"), UWRacingTags::Item_Boost.GetTag(), UWRacingTags::Item_TripleBoost.GetTag());
	return true;
}

// ---------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWRacingPositionsOvertakeTest, "UWMechanics.Racing.Positions.Overtake", UWRacingTest::Flags)
bool FUWRacingPositionsOvertakeTest::RunTest(const FString&)
{
	// Rank keys: same gate count -> further past the gate is ahead.
	FUWRankInput A; A.Id = 0; A.GatesPassed = 3; A.DistanceSinceGate = 100.0f;
	FUWRankInput B; B.Id = 1; B.GatesPassed = 3; B.DistanceSinceGate = 200.0f;
	TestTrue(TEXT("B ahead on distance"), UWRaceRanking::IsAhead(B, A));
	TestFalse(TEXT("A not ahead"), UWRaceRanking::IsAhead(A, B));

	// A takes the next gate: one more gate beats any distance.
	A.GatesPassed = 4; A.DistanceSinceGate = 5.0f;
	TestTrue(TEXT("A ahead after gate"), UWRaceRanking::IsAhead(A, B));

	// Finishers by time, then racers, DNF last; exact ties fall back to Id.
	FUWRankInput C; C.Id = 2; C.bFinished = true; C.FinishTime = 50.0f;
	FUWRankInput D; D.Id = 3; D.bFinished = true; D.FinishTime = 49.0f;
	FUWRankInput E; E.Id = 4; E.bDNF = true; E.GatesPassed = 99;
	FUWRankInput F; F.Id = 5; F.GatesPassed = 4; F.DistanceSinceGate = 5.0f; // tie with A
	const TArray<int32> Order = UWRaceRanking::ComputeOrder({A, B, C, D, E, F});
	TestEqual(TEXT("count"), Order.Num(), 6);
	if (Order.Num() == 6)
	{
		TestEqual(TEXT("1st = D (49 s)"), Order[0], 3);
		TestEqual(TEXT("2nd = C (50 s)"), Order[1], 2);
		TestEqual(TEXT("3rd = A (tie, lower id)"), Order[2], 0);
		TestEqual(TEXT("4th = F"), Order[3], 5);
		TestEqual(TEXT("5th = B"), Order[4], 1);
		TestEqual(TEXT("6th = DNF despite most gates"), Order[5], 4);
	}

	// Same thing driven through real trackers on a loop: racer 2 starts behind racer 1 on the
	// grid, is faster, and passes him mid-lap.
	const FUWRaceGateSet G = MakeLoop();
	FUWLapTracker T1, T2;
	T1.SetDistanceNoCount(960.0f); // 40 behind the line
	T2.SetDistanceNoCount(900.0f); // 100 behind the line
	auto Rank = [&]() {
		FUWRankInput R1; R1.Id = 0; R1.GatesPassed = T1.GatesPassed; R1.DistanceSinceGate = T1.GetDistanceSinceLastGate(G);
		FUWRankInput R2; R2.Id = 1; R2.GatesPassed = T2.GatesPassed; R2.DistanceSinceGate = T2.GetDistanceSinceLastGate(G);
		return UWRaceRanking::IsAhead(R1, R2) ? 1 : 2;
	};
	TestEqual(TEXT("grid: distance behind the line is negative"), T2.GetDistanceSinceLastGate(G), -100.0f);
	TestEqual(TEXT("grid: racer 1 leads"), Rank(), 1);

	int32 OvertakeStep = INDEX_NONE;
	for (int32 Step = 0; Step < 100; ++Step)
	{
		T1.Update(G, G.WrapForward(T1.CurrentDistance + 5.0f), 0.0f, nullptr);
		T2.Update(G, G.WrapForward(T2.CurrentDistance + 8.0f), 0.0f, nullptr);
		if (OvertakeStep == INDEX_NONE && Rank() == 2)
		{
			OvertakeStep = Step;
		}
	}
	// Gap 60 closed at 3 per step: equal after 20 steps, ahead from step 20 (0-based) on.
	TestEqual(TEXT("overtake happens exactly when the gap closes"), OvertakeStep, 20);
	TestEqual(TEXT("race distance of racer 2"), T2.GetRaceDistance(G), -100.0f + 800.0f, 0.01f);
	return true;
}

// ---------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWRacingLapsInOrderTest, "UWMechanics.Racing.Laps.InOrder", UWRacingTest::Flags)
bool FUWRacingLapsInOrderTest::RunTest(const FString&)
{
	const FUWRaceGateSet G = MakeLoop();
	TestTrue(TEXT("gate set valid"), G.IsValid());
	TestEqual(TEXT("4 gates"), G.Num(), 4);

	FUWLapTracker T;
	T.SetDistanceNoCount(950.0f);
	TArray<FUWLapEvent> Events;
	// 50 to the line + 3 laps.
	Drive(T, G, 3050.0f, 20.0f, 0.0f, &Events);

	TestEqual(TEXT("3 laps"), T.LapsCompleted, 3);
	TestEqual(TEXT("12 gates (crossing the start line at the start does not count)"), T.GatesPassed, 12);
	int32 LapEvents = 0;
	for (const FUWLapEvent& E : Events)
	{
		LapEvents += E.Type == EUWLapEventType::LapCompleted ? 1 : 0;
	}
	TestEqual(TEXT("3 lap events"), LapEvents, 3);
	if (Events.Num() == 12)
	{
		TestEqual(TEXT("first event is gate 1"), Events[0].Gate, 1);
		TestEqual(TEXT("4th event is the lap at gate 0"), Events[3].Gate, 0);
		TestTrue(TEXT("4th event is a lap"), Events[3].Type == EUWLapEventType::LapCompleted);
	}
	TestEqual(TEXT("race distance = 3 laps"), T.GetRaceDistance(G), 3000.0f, 0.01f);

	// Crossing interpolation: from 240 to 260 crosses gate 250 halfway.
	FUWLapTracker H;
	H.SetDistanceNoCount(940.0f);
	Drive(H, G, 300.0f, 20.0f); // to 240
	TArray<FUWLapEvent> One;
	H.Update(G, 260.0f, 0.0f, &One);
	TestEqual(TEXT("one gate"), One.Num(), 1);
	if (One.Num() == 1)
	{
		TestEqual(TEXT("step fraction 0.5"), One[0].StepFraction, 0.5f, 1.e-4f);
	}

	// Backing over the line and driving forward again never double counts.
	const int32 LapsBefore = T.LapsCompleted;
	const int32 GatesBefore = T.GatesPassed;
	T.Update(G, 990.0f, 0.0f, nullptr);   // reverse over gate 0
	T.Update(G, 10.0f, 0.0f, nullptr);    // forward over it again
	TestEqual(TEXT("no extra lap"), T.LapsCompleted, LapsBefore);
	TestEqual(TEXT("no extra gate"), T.GatesPassed, GatesBefore);

	// Point-to-point: last gate at L finishes the single lap.
	const FUWRaceGateSet P = FUWRaceGateSet::MakeEvenlySpaced(1000.0f, 4, false, 100.0f);
	TestEqual(TEXT("p2p gates"), P.Num(), 5);
	TestEqual(TEXT("p2p finish gate"), P.FinishGate(), 4);
	FUWLapTracker PT;
	PT.SetDistanceNoCount(10.0f);
	for (float D = 30.0f; D <= 1000.0f; D += 20.0f)
	{
		PT.Update(P, FMath::Min(D, 1000.0f), 0.0f, nullptr);
	}
	PT.Update(P, 1000.0f, 0.0f, nullptr);
	TestEqual(TEXT("p2p finished"), PT.LapsCompleted, 1);
	TestEqual(TEXT("p2p no next gate"), PT.GetNextGate(P), (int32)INDEX_NONE);
	TestEqual(TEXT("p2p race distance"), PT.GetRaceDistance(P), 1000.0f, 0.01f);
	return true;
}

// ---------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWRacingLapsSkippedGateTest, "UWMechanics.Racing.Laps.SkippedGateNotCounted", UWRacingTest::Flags)
bool FUWRacingLapsSkippedGateTest::RunTest(const FString&)
{
	const FUWRaceGateSet G = MakeLoop();

	// 1) Going round gate 1 outside its width: nothing after it counts, no lap.
	FUWLapTracker T;
	T.SetDistanceNoCount(950.0f);
	Drive(T, G, 280.0f, 20.0f);                 // to 230 on the centre line
	T.Update(G, 270.0f, 500.0f, nullptr);       // past gate 250, 500 cm off line (> 100)
	TestEqual(TEXT("gate 1 missed"), T.GatesPassed, 0);
	Drive(T, G, 1000.0f, 20.0f);                // a full loop on the line: 2, 3, 0 out of order
	TestEqual(TEXT("out-of-order gates not counted"), T.GatesPassed, 1); // gate 1 taken on this loop
	TestEqual(TEXT("no lap from the skipped loop"), T.LapsCompleted, 0);
	Drive(T, G, 1000.0f, 20.0f);
	TestEqual(TEXT("lap only after a full legal loop"), T.LapsCompleted, 1);

	// 2) A projection jump / teleport over a gate is not a crossing.
	FUWLapTracker J;
	J.MaxStepDistance = 200.0f;
	J.SetDistanceNoCount(950.0f);
	Drive(J, G, 150.0f, 20.0f);                 // to 100
	J.Update(G, 600.0f, 0.0f, nullptr);         // +500 in one sample, over gate 250
	TestEqual(TEXT("teleport took no gate"), J.GatesPassed, 0);
	TestEqual(TEXT("tracker still follows the position"), J.CurrentDistance, 600.0f);
	TestEqual(TEXT("next gate is still 1"), J.GetNextGate(G), 1);
	// Ranking cannot profit from the skip either: progress is clamped to the missed segment.
	TestTrue(TEXT("no ranking credit past the missed gate"), J.GetDistanceSinceLastGate(G) <= G.SegmentLengthAfter(0));

	// 3) Positive control: the same path without the jump counts gate 1.
	FUWLapTracker K;
	K.MaxStepDistance = 200.0f;
	K.SetDistanceNoCount(950.0f);
	Drive(K, G, 650.0f, 20.0f);
	TestEqual(TEXT("control: gates 1 and 2"), K.GatesPassed, 2);
	return true;
}

// ---------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWRacingWrongWayTest, "UWMechanics.Racing.Laps.WrongWay", UWRacingTest::Flags)
bool FUWRacingWrongWayTest::RunTest(const FString&)
{
	FUWWrongWayDetector W; // HoldTime 1, MinSpeed 150, Threshold 0.25
	TestFalse(TEXT("0.25 s"), W.Update(-1.0f, 1000.0f, 0.25f));
	TestFalse(TEXT("0.50 s"), W.Update(-1.0f, 1000.0f, 0.25f));
	TestFalse(TEXT("0.75 s"), W.Update(-1.0f, 1000.0f, 0.25f));
	TestFalse(TEXT("not yet flagged"), W.bWrongWay);
	TestTrue(TEXT("1.00 s raises"), W.Update(-1.0f, 1000.0f, 0.25f));
	TestTrue(TEXT("flagged"), W.bWrongWay);
	TestFalse(TEXT("slow: state held"), W.Update(1.0f, 50.0f, 0.25f));
	TestTrue(TEXT("still flagged when slow"), W.bWrongWay);
	TestFalse(TEXT("dead band holds"), W.Update(0.1f, 1000.0f, 0.25f));
	TestTrue(TEXT("forward clears"), W.Update(0.9f, 1000.0f, 0.25f));
	TestFalse(TEXT("cleared"), W.bWrongWay);

	// Negative: a brief reverse wobble shorter than the hold never raises.
	FUWWrongWayDetector N;
	for (int32 i = 0; i < 20; ++i)
	{
		N.Update(-1.0f, 1000.0f, 0.1f * (i % 2 == 0 ? 1.0f : 0.0f) + 0.0f);
		N.Update(1.0f, 1000.0f, 0.1f);
	}
	TestFalse(TEXT("wobble never flagged"), N.bWrongWay);
	return true;
}

// ---------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWRacingItemDistributionTest, "UWMechanics.Racing.Items.Distribution", UWRacingTest::Flags)
bool FUWRacingItemDistributionTest::RunTest(const FString&)
{
	UUWRaceItemTable* Table = UUWRaceItemTable::CreateDefaultTable(GetTransientPackage());
	TestEqual(TEXT("6 entries"), Table->Entries.Num(), 6);

	TestEqual(TEXT("band P1/8"), Table->GetBandForPosition(1, 8), 0);
	TestEqual(TEXT("band P2/8"), Table->GetBandForPosition(2, 8), 0);
	TestEqual(TEXT("band P3/8"), Table->GetBandForPosition(3, 8), 1);
	TestEqual(TEXT("band P5/8"), Table->GetBandForPosition(5, 8), 2);
	TestEqual(TEXT("band P8/8"), Table->GetBandForPosition(8, 8), 3);
	TestEqual(TEXT("band solo"), Table->GetBandForPosition(1, 1), 0);

	constexpr int32 Rolls = 10000;
	auto Measure = [&](int32 Position, TMap<FGameplayTag, int32>& Counts)
	{
		FRandomStream Stream(42 + Position);
		for (int32 i = 0; i < Rolls; ++i)
		{
			int32 Uses = 0;
			const FGameplayTag Item = Table->RollItem(Position, 8, Stream, Uses);
			Counts.FindOrAdd(Item)++;
			if (Item == UWRacingTags::Item_TripleBoost && Uses != 3)
			{
				AddError(TEXT("TripleBoost must come with 3 uses"));
				return;
			}
		}
	};

	for (int32 Position : {1, 8})
	{
		TMap<FGameplayTag, int32> Counts;
		Measure(Position, Counts);
		const TArray<float> Expected = Table->GetProbabilities(Position, 8);
		float Sum = 0.0f;
		for (int32 e = 0; e < Table->Entries.Num(); ++e)
		{
			const FGameplayTag Item = Table->Entries[e].Item;
			const float Observed = Counts.FindRef(Item) / static_cast<float>(Rolls);
			Sum += Expected[e];
			// Binomial sigma <= 0.005 at n = 10k; 0.02 is a 4-sigma band.
			TestEqual(*FString::Printf(TEXT("P%d %s frequency"), Position, *Item.ToString()), Observed, Expected[e], 0.02f);
			if (Expected[e] == 0.0f)
			{
				TestEqual(*FString::Printf(TEXT("P%d never draws %s"), Position, *Item.ToString()), Counts.FindRef(Item), 0);
			}
		}
		TestEqual(TEXT("probabilities sum to 1"), Sum, 1.0f, 1.e-4f);
	}

	// The design intent, as numbers: the back draws strong items far more often than the front.
	const TArray<float> Front = Table->GetProbabilities(1, 8);
	const TArray<float> Back = Table->GetProbabilities(8, 8);
	const int32 TripleIdx = Table->Entries.IndexOfByPredicate([](const FUWRaceItemEntry& E) { return E.Item == UWRacingTags::Item_TripleBoost; });
	const int32 BananaIdx = Table->Entries.IndexOfByPredicate([](const FUWRaceItemEntry& E) { return E.Item == UWRacingTags::Item_Banana; });
	TestEqual(TEXT("front triple boost 5%"), Front[TripleIdx], 0.05f, 1.e-4f);
	TestEqual(TEXT("back triple boost 35%"), Back[TripleIdx], 0.35f, 1.e-4f);
	TestTrue(TEXT("front gets more bananas"), Front[BananaIdx] > Back[BananaIdx]);

	// Determinism: same seed -> same sequence; different seed -> a different one.
	FRandomStream S1(7), S2(7), S3(8);
	bool bSame = true, bDifferent = false;
	for (int32 i = 0; i < 200; ++i)
	{
		int32 U = 0;
		const FGameplayTag A = Table->RollItem(5, 8, S1, U);
		const FGameplayTag B = Table->RollItem(5, 8, S2, U);
		const FGameplayTag C = Table->RollItem(5, 8, S3, U);
		bSame &= A == B;
		bDifferent |= A != C;
	}
	TestTrue(TEXT("same seed replays"), bSame);
	TestTrue(TEXT("other seed differs"), bDifferent);

	// Negative: an all-zero band yields nothing.
	UUWRaceItemTable* Empty = NewObject<UUWRaceItemTable>(GetTransientPackage());
	FUWRaceItemEntry& Only = Empty->Entries.AddDefaulted_GetRef();
	Only.Item = UWRacingTags::Item_Boost;
	Only.WeightsByBand = {0.0f, 0.0f, 0.0f, 0.0f};
	FRandomStream S4(1);
	int32 Uses = -1;
	TestFalse(TEXT("zero weights roll nothing"), Empty->RollItem(1, 4, S4, Uses).IsValid());
	TestEqual(TEXT("zero uses"), Uses, 0);
	return true;
}

// ---------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWRacingCatchUpCurveTest, "UWMechanics.Racing.CatchUp.CurveAndCaps", UWRacingTest::Flags)
bool FUWRacingCatchUpCurveTest::RunTest(const FString&)
{
	FUWCatchUpSettings S;
	S.bEnabled = true;
	S.Strength = 1.0f;
	S.DeadZone = 500.0f;
	S.FullEffectGap = 10500.0f; // span 10000
	S.MaxBoost = 0.2f;
	S.MaxSlowdown = 0.1f;
	S.Exponent = 1.0f;

	TestEqual(TEXT("no gap"), FUWCatchUpModel::ComputeMultiplier(S, 0.0f), 1.0f, 1.e-5f);
	TestEqual(TEXT("dead zone edge"), FUWCatchUpModel::ComputeMultiplier(S, 500.0f), 1.0f, 1.e-5f);
	TestEqual(TEXT("half way behind"), FUWCatchUpModel::ComputeMultiplier(S, 5500.0f), 1.1f, 1.e-4f);
	TestEqual(TEXT("full effect"), FUWCatchUpModel::ComputeMultiplier(S, 10500.0f), 1.2f, 1.e-4f);
	TestEqual(TEXT("cap far behind"), FUWCatchUpModel::ComputeMultiplier(S, 100000.0f), 1.2f, 1.e-4f);
	TestEqual(TEXT("half way ahead"), FUWCatchUpModel::ComputeMultiplier(S, -5500.0f), 0.95f, 1.e-4f);
	TestEqual(TEXT("cap far ahead"), FUWCatchUpModel::ComputeMultiplier(S, -100000.0f), 0.9f, 1.e-4f);

	// Monotonic in the gap.
	float Prev = 0.0f;
	bool bMonotonic = true;
	for (float Gap = -20000.0f; Gap <= 20000.0f; Gap += 250.0f)
	{
		const float M = FUWCatchUpModel::ComputeMultiplier(S, Gap);
		bMonotonic &= M >= Prev - 1.e-6f;
		Prev = M;
	}
	TestTrue(TEXT("monotonic"), bMonotonic);

	// Strength scales but never exceeds the caps.
	FUWCatchUpSettings Strong = S;
	Strong.Strength = 3.0f;
	TestEqual(TEXT("strength 3 hits the cap early"), FUWCatchUpModel::ComputeMultiplier(Strong, 5500.0f), 1.2f, 1.e-4f);
	FUWCatchUpSettings Weak = S;
	Weak.Strength = 0.5f;
	TestEqual(TEXT("strength 0.5 halves"), FUWCatchUpModel::ComputeMultiplier(Weak, 5500.0f), 1.05f, 1.e-4f);

	// Shape: exponent and curve.
	FUWCatchUpSettings Square = S;
	Square.Exponent = 2.0f;
	TestEqual(TEXT("exponent 2 at half"), FUWCatchUpModel::ComputeMultiplier(Square, 5500.0f), 1.05f, 1.e-4f);
	FUWCatchUpSettings Curved = S;
	FRichCurve* Rich = Curved.Curve.GetRichCurve();
	Rich->SetKeyInterpMode(Rich->AddKey(0.0f, 0.0f), RCIM_Linear);
	Rich->SetKeyInterpMode(Rich->AddKey(0.5f, 0.8f), RCIM_Linear);
	Rich->SetKeyInterpMode(Rich->AddKey(1.0f, 1.0f), RCIM_Linear);
	TestEqual(TEXT("curve overrides exponent"), FUWCatchUpModel::ComputeMultiplier(Curved, 5500.0f), 1.16f, 1.e-3f);

	// Negative controls: disabled, zero strength, and the human default.
	FUWCatchUpSettings Off = S;
	Off.bEnabled = false;
	TestEqual(TEXT("disabled"), FUWCatchUpModel::ComputeMultiplier(Off, 50000.0f), 1.0f, 1.e-6f);
	FUWCatchUpSettings Zero = S;
	Zero.Strength = 0.0f;
	TestEqual(TEXT("zero strength"), FUWCatchUpModel::ComputeMultiplier(Zero, 50000.0f), 1.0f, 1.e-6f);
	const FUWCatchUpSettings Human = FUWCatchUpSettings::MakeHumanDefault();
	TestFalse(TEXT("human default off"), Human.bEnabled);
	FUWCatchUpSettings HumanOn = Human;
	HumanOn.bEnabled = true;
	TestTrue(TEXT("human catch-up is subtle"), FUWCatchUpModel::ComputeMultiplier(HumanOn, 1.e6f) <= 1.04f + 1.e-5f);
	TestEqual(TEXT("leading human is never slowed"), FUWCatchUpModel::ComputeMultiplier(HumanOn, -1.e6f), 1.0f, 1.e-6f);

	// AI presets get monotonically harder.
	const FUWRaceAIProfile Easy = FUWRaceAIProfile::ForDifficulty(EUWRaceAIDifficulty::Easy);
	const FUWRaceAIProfile Normal = FUWRaceAIProfile::ForDifficulty(EUWRaceAIDifficulty::Normal);
	const FUWRaceAIProfile Hard = FUWRaceAIProfile::ForDifficulty(EUWRaceAIDifficulty::Hard);
	const FUWRaceAIProfile Expert = FUWRaceAIProfile::ForDifficulty(EUWRaceAIDifficulty::Expert);
	TestTrue(TEXT("top speed rises"), Easy.TopSpeedScale < Normal.TopSpeedScale && Normal.TopSpeedScale < Hard.TopSpeedScale && Hard.TopSpeedScale < Expert.TopSpeedScale);
	TestTrue(TEXT("item delay falls"), Easy.ItemUseDelay > Normal.ItemUseDelay && Normal.ItemUseDelay > Hard.ItemUseDelay && Hard.ItemUseDelay > Expert.ItemUseDelay);
	TestTrue(TEXT("corner throttle rises"), Easy.CornerThrottle < Normal.CornerThrottle && Normal.CornerThrottle < Hard.CornerThrottle && Hard.CornerThrottle < Expert.CornerThrottle);
	return true;
}

// ---------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWRacingGhostRoundTripTest, "UWMechanics.Racing.Ghost.RoundTrip", UWRacingTest::Flags)
bool FUWRacingGhostRoundTripTest::RunTest(const FString&)
{
	FUWGhostTrack Ghost;
	Ghost.SampleRate = 20.0f;
	Ghost.TotalTime = 4.95f;
	for (int32 i = 0; i < 100; ++i)
	{
		FUWGhostFrame& F = Ghost.Frames.AddDefaulted_GetRef();
		F.Location = FVector(i * 37.3, FMath::Sin(i * 0.1) * 500.0, 100.0 + i * 0.25);
		if (i >= 50)
		{
			F.Location.X += 100000.0; // a jump no int16 delta can hold -> absolute escape
		}
		F.Rotation = FRotator(FMath::Sin(i * 0.2) * 10.0, FRotator::NormalizeAxis(i * 5.0), 0.0);
	}

	const TArray<uint8> Bytes = Ghost.ToBytes();
	// header 18 + frame0 18 + 98 delta frames * 12 + 1 escaped frame (marker 2 + 12 + rot 6)
	TestEqual(TEXT("compact size"), Bytes.Num(), 18 + 18 + 98 * 12 + 20);
	TestTrue(TEXT("over 3.5x smaller than raw doubles"), Bytes.Num() * 3.5 < 100 * 48);

	FUWGhostTrack Back;
	TestTrue(TEXT("decode"), FUWGhostTrack::FromBytes(Bytes, Back));
	TestEqual(TEXT("frame count"), Back.Frames.Num(), 100);
	TestEqual(TEXT("rate"), Back.SampleRate, 20.0f);
	TestEqual(TEXT("total time"), Back.TotalTime, 4.95f);
	double MaxPosErr = 0.0, MaxRotErr = 0.0;
	for (int32 i = 0; i < FMath::Min(Back.Frames.Num(), 100); ++i)
	{
		MaxPosErr = FMath::Max(MaxPosErr, FVector::Dist(Back.Frames[i].Location, Ghost.Frames[i].Location));
		const FRotator Delta = (Back.Frames[i].Rotation - Ghost.Frames[i].Rotation).GetNormalized();
		MaxRotErr = FMath::Max(MaxRotErr, FMath::Max3(FMath::Abs(Delta.Pitch), FMath::Abs(Delta.Yaw), FMath::Abs(Delta.Roll)));
	}
	// Per axis <= 0.5 cm -> <= 0.87 cm in 3D; and it does not drift over 100 frames.
	TestTrue(*FString::Printf(TEXT("position error %.3f cm <= 0.87"), MaxPosErr), MaxPosErr <= 0.87);
	TestTrue(*FString::Printf(TEXT("rotation error %.4f deg <= 0.006"), MaxRotErr), MaxRotErr <= 0.006);

	// Text forms.
	FUWGhostTrack FromB64, FromJson;
	TestTrue(TEXT("base64 decode"), FUWGhostTrack::FromBase64(Ghost.ToBase64(), FromB64));
	TestEqual(TEXT("base64 frames"), FromB64.Frames.Num(), 100);
	TestTrue(TEXT("json decode"), FUWGhostTrack::FromJson(Ghost.ToJson(), FromJson));
	TestEqual(TEXT("json frames"), FromJson.Frames.Num(), 100);
	TestTrue(TEXT("json == bytes"), FromJson.Frames.Last().Location.Equals(Back.Frames.Last().Location, 1.e-6));

	// Negative: corrupt input is rejected, not half-read.
	TArray<uint8> BadMagic = Bytes;
	BadMagic[0] ^= 0xFF;
	FUWGhostTrack Junk;
	TestFalse(TEXT("bad magic"), FUWGhostTrack::FromBytes(BadMagic, Junk));
	TArray<uint8> Truncated = Bytes;
	Truncated.SetNum(Bytes.Num() / 2);
	TestFalse(TEXT("truncated"), FUWGhostTrack::FromBytes(Truncated, Junk));
	TestFalse(TEXT("not base64"), FUWGhostTrack::FromBase64(TEXT("@@@@"), Junk));
	{
		TSharedPtr<FJsonObject> Root;
		FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Ghost.ToJson()), Root);
		Root->SetNumberField(TEXT("frames"), 99);
		FString Tampered;
		FJsonSerializer::Serialize(Root.ToSharedRef(), TJsonWriterFactory<>::Create(&Tampered));
		TestTrue(TEXT("tampered json still parses"), Tampered.Contains(TEXT("99")));
		TestFalse(TEXT("frame count mismatch in json"), FUWGhostTrack::FromJson(Tampered, Junk));
	}

	// Interpolated playback from the decoded data.
	const FTransform Mid = Back.Evaluate(10.5f / 20.0f); // halfway between frames 10 and 11
	const FVector Expected = (Ghost.Frames[10].Location + Ghost.Frames[11].Location) * 0.5;
	TestTrue(TEXT("midpoint location"), Mid.GetLocation().Equals(Expected, 1.0));
	TestTrue(TEXT("clamped past the end"), Back.Evaluate(1000.0f).GetLocation().Equals(Back.Frames.Last().Location, 1.e-3));
	TestEqual(TEXT("duration"), Back.GetDuration(), 99.0f / 20.0f, 1.e-4f);

	// Yaw across the +-180 seam turns the short way.
	FUWGhostTrack Seam;
	Seam.SampleRate = 10.0f;
	Seam.Frames.SetNum(2);
	Seam.Frames[0].Rotation = FRotator(0.0, 179.0, 0.0);
	Seam.Frames[1].Rotation = FRotator(0.0, -179.0, 0.0);
	const double SeamYaw = Seam.Evaluate(0.05f).Rotator().Yaw;
	TestTrue(*FString::Printf(TEXT("seam yaw %.2f is near 180, not 0"), SeamYaw), FMath::Abs(FMath::Abs(SeamYaw) - 180.0) < 0.1);
	return true;
}

// ---------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWRacingStateMachineTest, "UWMechanics.Racing.State.Machine", UWRacingTest::Flags)
bool FUWRacingStateMachineTest::RunTest(const FString&)
{
	FUWRaceStateMachine M;
	M.CountdownDuration = 3.0f;
	M.DNFTimeoutAfterFirstFinish = 30.0f;
	TestTrue(TEXT("starts in Setup"), M.State == EUWRaceState::Setup);
	TestFalse(TEXT("cannot finish from Setup"), M.Finish());
	TestTrue(TEXT("begin countdown"), M.BeginCountdown());
	TestTrue(TEXT("Countdown"), M.State == EUWRaceState::Countdown);
	TestFalse(TEXT("no double begin"), M.BeginCountdown());
	TestFalse(TEXT("1 s"), M.Tick(1.0f));
	TestFalse(TEXT("2 s"), M.Tick(1.0f));
	TestEqual(TEXT("1 s left"), M.CountdownRemaining, 1.0f, 1.e-5f);
	TestTrue(TEXT("signal at 3 s"), M.Tick(1.5f));
	TestTrue(TEXT("Racing"), M.State == EUWRaceState::Racing);
	TestEqual(TEXT("overshoot carried into race time"), M.RaceTime, 0.5f, 1.e-5f);

	M.Tick(10.0f);
	TestFalse(TEXT("no DNF before anyone finishes"), M.IsDNFDue());
	M.NotifyRacerFinished();
	TestEqual(TEXT("DNF deadline"), M.DNFDeadline, 40.5f, 1.e-4f);
	M.NotifyRacerFinished(); // second finisher must not extend the window
	TestEqual(TEXT("deadline fixed by the first finisher"), M.DNFDeadline, 40.5f, 1.e-4f);
	M.Tick(29.9f);
	TestFalse(TEXT("just before the deadline"), M.IsDNFDue());
	M.Tick(0.2f);
	TestTrue(TEXT("deadline reached"), M.IsDNFDue());
	TestTrue(TEXT("finish"), M.Finish());
	TestTrue(TEXT("Finished"), M.State == EUWRaceState::Finished);
	TestFalse(TEXT("clock stops"), M.Tick(5.0f));
	TestEqual(TEXT("race time frozen"), M.RaceTime, 40.6f, 1.e-3f);
	TestFalse(TEXT("cannot restart without reset"), M.BeginCountdown());
	M.Reset();
	TestTrue(TEXT("reset to Setup"), M.State == EUWRaceState::Setup);

	FUWRaceStateMachine Instant;
	Instant.CountdownDuration = 0.0f;
	Instant.MaxRaceTime = 5.0f;
	Instant.BeginCountdown();
	TestTrue(TEXT("no countdown -> Racing"), Instant.State == EUWRaceState::Racing);
	Instant.Tick(4.9f);
	TestFalse(TEXT("under cap"), Instant.IsDNFDue());
	Instant.Tick(0.2f);
	TestTrue(TEXT("race-time cap"), Instant.IsDNFDue());
	return true;
}

// ---------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWRacingAISteerTest, "UWMechanics.Racing.AI.SteerSign", UWRacingTest::Flags)
bool FUWRacingAISteerTest::RunTest(const FString&)
{
	const FVector Fwd = FVector::ForwardVector;
	TestEqual(TEXT("target right = +90"), UWRacingAI::HeadingErrorDegrees(Fwd, FVector(0, 100, 0)), 90.0f, 1.e-3f);
	TestTrue(TEXT("ahead-right steers right"), UWRacingAI::ComputeSteer(Fwd, FVector(100, 50, 0), 35.0f) > 0.0f);
	TestTrue(TEXT("ahead-left steers left"), UWRacingAI::ComputeSteer(Fwd, FVector(100, -50, 0), 35.0f) < 0.0f);
	TestEqual(TEXT("straight ahead"), UWRacingAI::ComputeSteer(Fwd, FVector(100, 0, 0), 35.0f), 0.0f, 1.e-5f);
	TestEqual(TEXT("proportional: 17.5 of 35 deg"), UWRacingAI::ComputeSteer(Fwd, FVector(FMath::Cos(FMath::DegreesToRadians(17.5)), FMath::Sin(FMath::DegreesToRadians(17.5)), 0), 35.0f), 0.5f, 1.e-3f);
	TestEqual(TEXT("saturates"), UWRacingAI::ComputeSteer(Fwd, FVector(10, 100, 0), 35.0f), 1.0f, 1.e-5f);
	TestEqual(TEXT("height ignored"), UWRacingAI::ComputeSteer(Fwd, FVector(100, 0, 5000), 35.0f), 0.0f, 1.e-5f);

	// The sign also holds for a rotated car. UE is left-handed (X fwd, Y right, Z up): yawed 90
	// degrees to face +Y, the car's right is -X and its left is +X.
	TestTrue(TEXT("rotated frame: -X is right"), UWRacingAI::ComputeSteer(FVector(0, 1, 0), FVector(-50, 100, 0), 35.0f) > 0.0f);
	TestTrue(TEXT("rotated frame: +X is left"), UWRacingAI::ComputeSteer(FVector(0, 1, 0), FVector(50, 100, 0), 35.0f) < 0.0f);
	TestEqual(TEXT("rotated frame agrees with the rotator's right vector"),
		FMath::Sign(UWRacingAI::ComputeSteer(FVector(0, 1, 0), FRotator(0.0, 90.0, 0.0).Vector() + FRotationMatrix(FRotator(0.0, 90.0, 0.0)).GetScaledAxis(EAxis::Y) * 0.3, 35.0f)), 1.0f);

	const FUWRaceAIProfile Profile = FUWRaceAIProfile::ForDifficulty(EUWRaceAIDifficulty::Normal);
	const FUWDriverCommand Straight = UWRacingAI::ComputeCommand(Fwd, FVector(1000, 0, 0), Fwd, Fwd, 2000.0f, Profile);
	TestEqual(TEXT("full throttle on a straight"), Straight.Throttle, 1.0f);
	TestEqual(TEXT("no brake on a straight"), Straight.Brake, 0.0f);
	const FUWDriverCommand Corner = UWRacingAI::ComputeCommand(Fwd, FVector(1000, 100, 0), Fwd, FVector(0, 1, 0), 2000.0f, Profile);
	TestEqual(TEXT("lifts for a 90 deg corner"), Corner.Throttle, Profile.CornerThrottle);
	const FUWDriverCommand Behind = UWRacingAI::ComputeCommand(Fwd, FVector(-1000, -10, 0), Fwd, Fwd, 100.0f, Profile);
	TestEqual(TEXT("target behind: full lock toward it"), Behind.Steer, -1.0f);
	TestEqual(TEXT("target behind: keeps rolling"), Behind.Throttle, 0.5f);

	// Item rules.
	const FGameplayTag Shield = UWRacingTags::Item_Shield;
	TestFalse(TEXT("waits ItemUseDelay"), UWRacingAI::ShouldUseItem(Shield, Profile.ItemUseDelay * 0.5f, Profile, -1, -1, 0));
	TestTrue(TEXT("shield after delay"), UWRacingAI::ShouldUseItem(Shield, Profile.ItemUseDelay + 0.1f, Profile, -1, -1, 0));
	TestFalse(TEXT("no boost into a corner"), UWRacingAI::ShouldUseItem(UWRacingTags::Item_Boost, 10.0f, Profile, -1, -1, 80.0f));
	TestTrue(TEXT("boost on a straight"), UWRacingAI::ShouldUseItem(UWRacingTags::Item_Boost, 10.0f, Profile, -1, -1, 0.0f));
	TestTrue(TEXT("banana with a chaser close"), UWRacingAI::ShouldUseItem(UWRacingTags::Item_Banana, 2.0f, Profile, -1, 800.0f, 0.0f));
	TestFalse(TEXT("banana with nobody behind"), UWRacingAI::ShouldUseItem(UWRacingTags::Item_Banana, 2.0f, Profile, -1, -1.0f, 0.0f));
	TestTrue(TEXT("seeker with a target in range"), UWRacingAI::ShouldUseItem(UWRacingTags::Item_Seeker, 2.0f, Profile, 2000.0f, -1, 0.0f));
	TestFalse(TEXT("seeker target out of range"), UWRacingAI::ShouldUseItem(UWRacingTags::Item_Seeker, 2.0f, Profile, 9000.0f, -1, 0.0f));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
