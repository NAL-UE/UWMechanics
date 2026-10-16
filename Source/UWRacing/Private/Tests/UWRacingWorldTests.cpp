// Copyright NALWorlds Team. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "Engine/World.h"
#include "GameFramework/DefaultPawn.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UWPawnRaceVehicleComponent.h"
#include "UWRaceActors.h"
#include "UWRaceGhost.h"
#include "UWRaceSubsystem.h"
#include "UWRaceTrack.h"
#include "UWRaceVehicle.h"
#include "UWRacingAIComponent.h"
#include "UWRacingLuaExtension.h"
#include "UWRacingTags.h"

namespace UWRacingWorldTest
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter;
	constexpr float Dt = 1.0f / 30.0f;

	/** Game world with actors initialised (TESTING.md: otherwise Execute_* calls are dropped). */
	struct FScopedRaceWorld
	{
		UWorld* World = nullptr;
		UUWRaceSubsystem* Race = nullptr;

		explicit FScopedRaceWorld(const TCHAR* Name)
		{
			World = UWorld::CreateWorld(EWorldType::Game, false, FName(Name));
			if (World)
			{
				World->InitializeActorsForPlay(FURL());
				Race = World->GetSubsystem<UUWRaceSubsystem>();
			}
		}
		~FScopedRaceWorld()
		{
			if (World)
			{
				World->DestroyWorld(false);
			}
		}
	};

	/** A circle of radius R around the origin, clockwise seen from above (+X then +Y). */
	AUWRaceTrack* SpawnCircleTrack(UWorld* World, float Radius, int32 Laps)
	{
		AUWRaceTrack* Track = World->SpawnActor<AUWRaceTrack>(FVector::ZeroVector, FRotator::ZeroRotator);
		TArray<FVector> Points;
		for (int32 i = 0; i < 16; ++i)
		{
			const double A = 2.0 * PI * i / 16.0;
			Points.Add(FVector(FMath::Cos(A) * Radius, FMath::Sin(A) * Radius, 0.0));
		}
		Track->SetTrackPoints(Points, true);
		Track->LapCount = Laps;
		Track->GateHalfWidth = 1200.0f;
		return Track;
	}

	ADefaultPawn* SpawnRacer(UWorld* World, const FVector& At)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ADefaultPawn* Pawn = World->SpawnActor<ADefaultPawn>(At, FRotator::ZeroRotator, Params);
		Pawn->bUseControllerRotationYaw = false;
		return Pawn;
	}

	UUWPawnRaceVehicleComponent* MakeKinematic(AActor* Racer)
	{
		UUWPawnRaceVehicleComponent* V = Racer->FindComponentByClass<UUWPawnRaceVehicleComponent>();
		if (V)
		{
			V->DriveMode = EUWPawnDriveMode::Kinematic;
		}
		return V;
	}

	/** One frame by hand: component ticks never run in a CreateWorld world. */
	void StepFrame(UUWRaceSubsystem* Race, const TArray<AActor*>& Racers)
	{
		for (AActor* A : Racers)
		{
			if (UUWRacingAIComponent* AI = A->FindComponentByClass<UUWRacingAIComponent>())
			{
				AI->StepAI(Dt);
			}
			if (UUWPawnRaceVehicleComponent* V = A->FindComponentByClass<UUWPawnRaceVehicleComponent>())
			{
				V->StepVehicle(Dt);
			}
		}
		Race->StepRace(Dt);
	}
}

using namespace UWRacingWorldTest;

// ---------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWRacingWorldAIRaceTest, "UWMechanics.Racing.World.AIRaceOnSplineTrack", UWRacingWorldTest::Flags)
bool FUWRacingWorldAIRaceTest::RunTest(const FString&)
{
	FScopedRaceWorld Scope(TEXT("UWRacingAIRaceWorld"));
	if (!TestNotNull(TEXT("world"), Scope.World) || !TestNotNull(TEXT("race subsystem"), Scope.Race))
	{
		return false;
	}
	UWorld* World = Scope.World;
	UUWRaceSubsystem* Race = Scope.Race;

	AUWRaceTrack* Track = SpawnCircleTrack(World, 3000.0f, 2);
	TestEqual(TEXT("circle length ~ 2 pi r"), Track->GetTrackLength(), 2.0f * PI * 3000.0f, 2.0f * PI * 3000.0f * 0.02f);
	TestTrue(TEXT("gates"), Track->BuildGateSet().IsValid());

	// Negative paths below log warnings on purpose.
	AddExpectedMessage(TEXT("StartRace: needs a track"), EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessage(TEXT("racers can only join during Setup"), EAutomationExpectedMessageFlags::Contains, 1);

	// Negative: no race without a track.
	TestFalse(TEXT("start without anything fails"), Race->StartRace(true));

	TestTrue(TEXT("create race"), Race->CreateRace(Track, 2));
	ADefaultPawn* Easy = SpawnRacer(World, FVector(0, 0, 5000));
	ADefaultPawn* Normal = SpawnRacer(World, FVector(500, 0, 5000));
	ADefaultPawn* Expert = SpawnRacer(World, FVector(1000, 0, 5000));
	// Grid order Easy (pole), Normal, Expert: the fastest starts last and must overtake.
	TestTrue(TEXT("add easy"), Race->AddParticipant(Easy, true, TEXT("Easy")));
	TestTrue(TEXT("add normal"), Race->AddParticipant(Normal, true, TEXT("Normal")));
	TestTrue(TEXT("add expert"), Race->AddParticipant(Expert, true, TEXT("Expert")));
	TestFalse(TEXT("no duplicate entry"), Race->AddParticipant(Easy, true));
	const TArray<AActor*> Racers = {Easy, Normal, Expert};

	for (AActor* A : Racers)
	{
		TestNotNull(TEXT("adapter added"), MakeKinematic(A));
		TestNotNull(TEXT("IUWRaceVehicle resolves"), UWRaceVehicle::Resolve(A));
		TestNotNull(TEXT("AI added"), A->FindComponentByClass<UUWRacingAIComponent>());
	}
	Easy->FindComponentByClass<UUWRacingAIComponent>()->ApplyDifficulty(EUWRaceAIDifficulty::Easy);
	Normal->FindComponentByClass<UUWRacingAIComponent>()->ApplyDifficulty(EUWRaceAIDifficulty::Normal);
	Expert->FindComponentByClass<UUWRacingAIComponent>()->ApplyDifficulty(EUWRaceAIDifficulty::Expert);
	Race->SetCatchUp(false, 0.0f, true); // raw pace decides the order

	int32 LapMessages = 0;
	TArray<FString> FinishOrder;
	TArray<EUWRaceState> States;
	Race->OnLapCompletedNative.AddLambda([&](const FUWRaceLapMessage&) { ++LapMessages; });
	Race->OnRacerFinishedNative.AddLambda([&](const FUWRaceFinishedMessage& M) { FinishOrder.Add(M.Racer ? M.Racer->GetName() : FString()); });
	Race->OnRaceStateChangedNative.AddLambda([&](EUWRaceState, EUWRaceState New) { States.Add(New); });

	TestTrue(TEXT("start"), Race->StartRace(true));
	TestTrue(TEXT("countdown"), Race->GetRaceState() == EUWRaceState::Countdown);
	TestFalse(TEXT("no late entries"), Race->AddParticipant(SpawnRacer(World, FVector(0, 0, 8000)), true));

	// Placed on the grid: behind the line, pole first, on the ground plane + spawn height.
	const FVector PoleLoc = Easy->GetActorLocation();
	TestTrue(TEXT("pole near the start line"), FVector::Dist2D(PoleLoc, Track->GetLocationAtDistance(0.0f)) < 1500.0f);
	TestEqual(TEXT("pole is P1 on the grid"), Race->GetPosition(Easy), 1);
	TestEqual(TEXT("expert starts P3"), Race->GetPosition(Expert), 3);

	// Countdown: inputs locked, nobody moves.
	for (int32 i = 0; i < 60; ++i)
	{
		StepFrame(Race, Racers);
	}
	TestTrue(TEXT("still counting down at 2 s"), Race->GetRaceState() == EUWRaceState::Countdown);
	TestTrue(TEXT("no creep during the countdown"), FVector::Dist(PoleLoc, Easy->GetActorLocation()) < 1.0f);

	bool bExpertLedOnce = false;
	int32 Frames = 0;
	while (Race->GetRaceState() != EUWRaceState::Finished && Frames < 30 * 120)
	{
		StepFrame(Race, Racers);
		++Frames;
		bExpertLedOnce |= Race->GetPosition(Expert) == 1;
	}

	TestTrue(TEXT("race finished"), Race->GetRaceState() == EUWRaceState::Finished);
	TestEqual(TEXT("three state changes"), States.Num(), 3);
	TestTrue(TEXT("state flow Countdown -> Racing -> Finished"), States.Num() == 3 && States[0] == EUWRaceState::Countdown
		&& States[1] == EUWRaceState::Racing && States[2] == EUWRaceState::Finished);
	TestTrue(TEXT("expert overtook from P3"), bExpertLedOnce);
	TestEqual(TEXT("6 lap messages (3 racers x 2 laps)"), LapMessages, 6);
	TestEqual(TEXT("3 finishers"), FinishOrder.Num(), 3);

	const TArray<FUWRaceResult> Results = Race->GetResults();
	TestEqual(TEXT("3 results"), Results.Num(), 3);
	if (Results.Num() == 3)
	{
		TestTrue(TEXT("P1 expert"), Results[0].Racer == Expert);
		TestTrue(TEXT("P2 normal"), Results[1].Racer == Normal);
		TestTrue(TEXT("P3 easy"), Results[2].Racer == Easy);
		TestTrue(TEXT("times ascend"), Results[0].TotalTime < Results[1].TotalTime && Results[1].TotalTime < Results[2].TotalTime);
		TestEqual(TEXT("two lap times"), Results[0].LapTimes.Num(), 2);
		if (Results[0].LapTimes.Num() == 2)
		{
			TestEqual(TEXT("lap times add up to the race time"), Results[0].LapTimes[0] + Results[0].LapTimes[1], Results[0].TotalTime, 0.05f);
			TestTrue(TEXT("flying lap 2 is quicker than the standing lap 1"), Results[0].LapTimes[1] < Results[0].LapTimes[0]);
		}
		// Plausibility from physics: even cutting 200 cm inside the centre line, 2 laps
		// (2 * 2 pi * 2800 cm) at the expert's top speed 2400 * 1.1 cm/s take >= 13.3 s.
		TestTrue(*FString::Printf(TEXT("winner time %.2f s is physically plausible"), Results[0].TotalTime),
			Results[0].TotalTime > 2.0f * 2.0f * PI * 2800.0f / (2400.0f * 1.1f) && Results[0].TotalTime < 40.0f);
		TestFalse(TEXT("no DNF"), Results[0].bDNF || Results[1].bDNF || Results[2].bDNF);
	}
	if (FinishOrder.Num() == 3)
	{
		TestEqual(TEXT("finish broadcast order"), FinishOrder[0], Expert->GetName());
		TestEqual(TEXT("finish broadcast order 3"), FinishOrder[2], Easy->GetName());
	}

	// The standings JSON reflects the same result.
	TSharedPtr<FJsonObject> Json;
	TestTrue(TEXT("standings json parses"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Race->StandingsToJson()), Json) && Json.IsValid());
	if (Json.IsValid())
	{
		TestEqual(TEXT("json state"), Json->GetStringField(TEXT("state")), FString(TEXT("Finished")));
		const TArray<TSharedPtr<FJsonValue>>& Rows = Json->GetArrayField(TEXT("standings"));
		TestEqual(TEXT("json rows"), Rows.Num(), 3);
		if (Rows.Num() == 3)
		{
			TestEqual(TEXT("json P1"), Rows[0]->AsObject()->GetStringField(TEXT("name")), FString(TEXT("Expert")));
			TestEqual(TEXT("json laps"), (int32)Rows[0]->AsObject()->GetNumberField(TEXT("laps")), 2);
		}
	}
	return true;
}

// ---------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWRacingWorldItemsTest, "UWMechanics.Racing.World.ItemEffects", UWRacingWorldTest::Flags)
bool FUWRacingWorldItemsTest::RunTest(const FString&)
{
	FScopedRaceWorld Scope(TEXT("UWRacingItemsWorld"));
	if (!TestNotNull(TEXT("race subsystem"), Scope.Race))
	{
		return false;
	}
	UWorld* World = Scope.World;
	UUWRaceSubsystem* Race = Scope.Race;
	Race->CountdownSeconds = 0.0f;

	AUWRaceTrack* Track = SpawnCircleTrack(World, 4000.0f, 3);
	Race->CreateRace(Track, 3);
	ADefaultPawn* Leader = SpawnRacer(World, FVector(0, 0, 5000));
	ADefaultPawn* Chaser = SpawnRacer(World, FVector(500, 0, 5000));
	Race->AddParticipant(Leader, false, TEXT("Leader"));
	Race->AddParticipant(Chaser, false, TEXT("Chaser"));
	UUWPawnRaceVehicleComponent* LeaderCar = MakeKinematic(Leader);
	UUWPawnRaceVehicleComponent* ChaserCar = MakeKinematic(Chaser);
	const TArray<AActor*> Racers = {Leader, Chaser};

	// Negative: an item can be handed out in Setup but not fired before the start.
	TestTrue(TEXT("give in Setup"), Race->GiveItem(Leader, UWRacingTags::Item_Shield));
	TestFalse(TEXT("no use in Setup"), Race->UseItem(Leader));
	TestFalse(TEXT("non-participant gets nothing"), Race->GiveItem(Track, UWRacingTags::Item_Boost));
	TestTrue(TEXT("start"), Race->StartRace(true));
	TestFalse(TEXT("start clears held items"), Race->GetHeldItem(Leader).IsValid());
	TestTrue(TEXT("no countdown -> racing"), Race->GetRaceState() == EUWRaceState::Racing);
	StepFrame(Race, Racers);

	// Boost: speed multiplier through IUWRaceVehicle for BoostDuration.
	TestTrue(TEXT("give shield"), Race->GiveItem(Leader, UWRacingTags::Item_Shield));
	TestTrue(TEXT("give boost"), Race->GiveItem(Leader, UWRacingTags::Item_Boost));
	TestEqual(TEXT("one slot: the boost replaced the shield"), Race->GetHeldItem(Leader), UWRacingTags::Item_Boost.GetTag());
	TestTrue(TEXT("use boost"), Race->UseItem(Leader));
	TestFalse(TEXT("slot empty"), Race->GetHeldItem(Leader).IsValid());
	TestEqual(TEXT("boost multiplier"), LeaderCar->GetSpeedMultiplier(), Race->BoostMultiplier, 1.e-3f);
	TestEqual(TEXT("chaser unaffected"), ChaserCar->GetSpeedMultiplier(), 1.0f, 1.e-3f);
	const int32 BoostFrames = FMath::CeilToInt(Race->BoostDuration / Dt) + 2;
	for (int32 i = 0; i < BoostFrames; ++i)
	{
		StepFrame(Race, Racers);
	}
	TestEqual(TEXT("boost expired"), LeaderCar->GetSpeedMultiplier(), 1.0f, 1.e-3f);
	TestFalse(TEXT("nothing to use"), Race->UseItem(Leader));

	// Triple boost: three uses.
	TestTrue(TEXT("give triple"), Race->GiveItem(Chaser, UWRacingTags::Item_TripleBoost, 3));
	TestTrue(TEXT("use 1"), Race->UseItem(Chaser));
	TestEqual(TEXT("still held after 1"), Race->GetHeldItem(Chaser), UWRacingTags::Item_TripleBoost.GetTag());
	TestTrue(TEXT("use 2"), Race->UseItem(Chaser));
	TestTrue(TEXT("use 3"), Race->UseItem(Chaser));
	TestFalse(TEXT("used up"), Race->GetHeldItem(Chaser).IsValid());

	// Shield absorbs one seeker hit; the second seeker spins the leader out.
	TestTrue(TEXT("give shield"), Race->GiveItem(Leader, UWRacingTags::Item_Shield));
	TestTrue(TEXT("raise shield"), Race->UseItem(Leader));
	TestTrue(TEXT("shielded"), Race->IsShielded(Leader));

	const AActor* Ahead = Race->GetRacerAhead(Chaser);
	TestTrue(TEXT("leader is ahead of chaser"), Ahead == Leader);
	TestTrue(TEXT("seeker 1"), Race->GiveItem(Chaser, UWRacingTags::Item_Seeker));
	TestTrue(TEXT("fire seeker 1"), Race->UseItem(Chaser));
	for (int32 i = 0; i < 30 * 6 && Race->IsShielded(Leader); ++i)
	{
		StepFrame(Race, Racers);
	}
	TestFalse(TEXT("shield consumed by the seeker"), Race->IsShielded(Leader));
	TestFalse(TEXT("shield blocked the spin-out"), LeaderCar->IsSpinningOut());

	TestTrue(TEXT("seeker 2"), Race->GiveItem(Chaser, UWRacingTags::Item_Seeker));
	TestTrue(TEXT("fire seeker 2"), Race->UseItem(Chaser));
	bool bSpun = false;
	for (int32 i = 0; i < 30 * 6 && !bSpun; ++i)
	{
		StepFrame(Race, Racers);
		bSpun = LeaderCar->IsSpinningOut();
	}
	TestTrue(TEXT("unshielded leader spins out"), bSpun);
	TestFalse(TEXT("chaser never spun"), ChaserCar->IsSpinningOut());

	// Banana: dropped behind the user as a hazard.
	const int32 HazardsBefore = Race->GetNumActiveHazards();
	TestTrue(TEXT("give banana"), Race->GiveItem(Leader, UWRacingTags::Item_Banana));
	TestTrue(TEXT("drop banana"), Race->UseItem(Leader));
	TestEqual(TEXT("one hazard on track"), Race->GetNumActiveHazards(), HazardsBefore + 1);

	// Storm hits only racers ahead of the user.
	for (int32 i = 0; i < 30 * 3; ++i)
	{
		StepFrame(Race, Racers);
	}
	AActor* Back = Race->GetPosition(Leader) == 2 ? static_cast<AActor*>(Leader) : static_cast<AActor*>(Chaser);
	AActor* Front = Back == Leader ? static_cast<AActor*>(Chaser) : static_cast<AActor*>(Leader);
	UUWPawnRaceVehicleComponent* FrontCar = Front->FindComponentByClass<UUWPawnRaceVehicleComponent>();
	UUWPawnRaceVehicleComponent* BackCar = Back->FindComponentByClass<UUWPawnRaceVehicleComponent>();
	TestTrue(TEXT("give storm"), Race->GiveItem(Back, UWRacingTags::Item_Storm));
	TestTrue(TEXT("call storm"), Race->UseItem(Back));
	TestEqual(TEXT("front slowed by storm"), FrontCar->GetSpeedMultiplier(), Race->StormMultiplier, 1.e-3f);
	TestEqual(TEXT("user not slowed"), BackCar->GetSpeedMultiplier(), 1.0f, 1.e-3f);

	// Item boxes: a respawning pickup rolls from the table.
	AUWItemBox* Box = World->SpawnActor<AUWItemBox>(Back->GetActorLocation(), FRotator::ZeroRotator);
	Race->RegisterItemBox(Box);
	TestTrue(TEXT("box available"), Box->IsAvailable());
	FGameplayTag Rolled;
	for (int32 i = 0; i < 3 && !Rolled.IsValid(); ++i)
	{
		Box->SetActorLocation(Back->GetActorLocation());
		StepFrame(Race, Racers);
		Rolled = Race->GetHeldItem(Back);
	}
	TestTrue(TEXT("box gave an item"), Rolled.IsValid());
	TestFalse(TEXT("box consumed"), Box->IsAvailable());
	for (int32 i = 0; i < FMath::CeilToInt(Box->RespawnTime / Dt) + 2; ++i)
	{
		Box->SetActorLocation(FVector(0, 0, -100000)); // keep it out of reach while it respawns
		StepFrame(Race, Racers);
	}
	TestTrue(TEXT("box respawned"), Box->IsAvailable());
	return true;
}

// ---------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWRacingWorldLuaTest, "UWMechanics.Racing.World.LuaApi", UWRacingWorldTest::Flags)
bool FUWRacingWorldLuaTest::RunTest(const FString&)
{
	FScopedRaceWorld Scope(TEXT("UWRacingLuaWorld"));
	if (!TestNotNull(TEXT("race subsystem"), Scope.Race))
	{
		return false;
	}
	FUWRacingLuaExtension* Lua = FUWRacingLuaExtension::Get();
	if (!TestNotNull(TEXT("lua extension registered"), Lua))
	{
		return false;
	}
	TestEqual(TEXT("table"), Lua->GetTableName(), FString(TEXT("racing")));
	for (const TCHAR* Fn : {TEXT("create_race"), TEXT("add_racer"), TEXT("start"), TEXT("standings"), TEXT("give_item"), TEXT("set_catchup")})
	{
		TestTrue(*FString::Printf(TEXT("exports %s"), Fn), Lua->GetFunctionNames().Contains(Fn));
	}

	UWorld* World = Scope.World;
	AUWRaceTrack* Track = SpawnCircleTrack(World, 3000.0f, 3);
	ADefaultPawn* Human = SpawnRacer(World, FVector(0, 0, 5000));
	ADefaultPawn* Bot = SpawnRacer(World, FVector(500, 0, 5000));

	FString Out;
	TestFalse(TEXT("unknown actor rejected"), Lua->CallFunction(TEXT("add_racer"), {TEXT("NoSuchActor"), TEXT("true")}, Out));
	TestTrue(TEXT("create_race"), Lua->CallFunction(TEXT("create_race"), {Track->GetName(), TEXT("2")}, Out));
	TestTrue(TEXT("create_race reply"), Out.Contains(TEXT("\"laps\":2")));
	TestTrue(TEXT("add human"), Lua->CallFunction(TEXT("add_racer"), {Human->GetName(), TEXT("false")}, Out));
	TestTrue(TEXT("add bot"), Lua->CallFunction(TEXT("add_racer"), {Bot->GetName(), TEXT("true")}, Out));
	TestTrue(TEXT("bot got an AI"), Bot->FindComponentByClass<UUWRacingAIComponent>() != nullptr);
	TestNull(TEXT("human got no AI"), Human->FindComponentByClass<UUWRacingAIComponent>());
	TestTrue(TEXT("set_catchup"), Lua->CallFunction(TEXT("set_catchup"), {TEXT("true"), TEXT("0.5")}, Out));
	TestEqual(TEXT("AI catch-up strength"), Scope.Race->AICatchUp.Strength, 0.5f);
	TestTrue(TEXT("AI catch-up on"), Scope.Race->AICatchUp.bEnabled);
	TestFalse(TEXT("humans stay off"), Scope.Race->HumanCatchUp.bEnabled);
	TestTrue(TEXT("start"), Lua->CallFunction(TEXT("start"), {}, Out));
	TestTrue(TEXT("give_item by short name"), Lua->CallFunction(TEXT("give_item"), {Human->GetName(), TEXT("Banana")}, Out));
	TestEqual(TEXT("held via Lua"), Scope.Race->GetHeldItem(Human), UWRacingTags::Item_Banana.GetTag());
	TestFalse(TEXT("bogus item rejected"), Lua->CallFunction(TEXT("give_item"), {Bot->GetName(), TEXT("NotAnItem")}, Out));

	TestTrue(TEXT("standings"), Lua->CallFunction(TEXT("standings"), {}, Out));
	TSharedPtr<FJsonObject> Json;
	TestTrue(TEXT("standings is json"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Out), Json) && Json.IsValid());
	if (Json.IsValid())
	{
		TestEqual(TEXT("countdown state"), Json->GetStringField(TEXT("state")), FString(TEXT("Countdown")));
		TestEqual(TEXT("total laps"), (int32)Json->GetNumberField(TEXT("totalLaps")), 2);
		TestEqual(TEXT("two rows"), Json->GetArrayField(TEXT("standings")).Num(), 2);
	}
	TestTrue(TEXT("reference lines"), Lua->GetApiReferenceLines().Num() >= 6);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
