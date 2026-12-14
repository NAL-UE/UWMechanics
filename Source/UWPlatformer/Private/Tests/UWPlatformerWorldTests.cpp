// Copyright NALWorlds Team. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/CollisionProfile.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/AutomationTest.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UWPlatformerComponent.h"
#include "UWPlatformerLuaExtension.h"
#include "UWPlatformerTags.h"

/**
 * World tests: a real ACharacter with the stock UCharacterMovementComponent standing on real
 * collision. UWorld::CreateWorld worlds do not tick (docs/TESTING.md), so each frame is driven by
 * hand in the production order: platformer step, then the movement component's tick.
 */
namespace UWPlatformerWorldTest
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter;
	constexpr float Dt = 1.f / 60.f;

	struct FScopedWorld
	{
		UWorld* World = nullptr;

		explicit FScopedWorld(const TCHAR* Name)
		{
			World = UWorld::CreateWorld(EWorldType::Game, false, FName(Name));
			World->InitializeActorsForPlay(FURL());
		}
		~FScopedWorld()
		{
			if (World)
			{
				// Tests that flip begun-play (see the coyote test) flip it back; nothing ran BeginPlay
				// through the world, so there is no EndPlay to route.
				World->SetBegunPlay(false);
				World->DestroyWorld(false);
			}
		}
	};

	/** A static collision box; the actor gets the box as root so its transform is real. */
	AActor* SpawnBlock(UWorld* World, const FVector& Center, const FVector& Extent)
	{
		AActor* Block = World->SpawnActor<AActor>();
		UBoxComponent* Box = NewObject<UBoxComponent>(Block, TEXT("Box"));
		Box->SetMobility(EComponentMobility::Static);
		Box->SetBoxExtent(Extent, false);
		Box->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
		Block->SetRootComponent(Box);
		Box->SetWorldLocation(Center);
		Box->RegisterComponent();
		return Block;
	}

	/** An uncontrolled character (movement runs via bRunPhysicsWithNoController) with a platformer on it. */
	ACharacter* SpawnPlatformer(UWorld* World, const FVector& Location, FName Preset, UUWPlatformerComponent*& OutComp)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ACharacter* Character = World->SpawnActor<ACharacter>(ACharacter::StaticClass(), Location, FRotator::ZeroRotator, Params);
		Character->GetCharacterMovement()->bRunPhysicsWithNoController = true;

		OutComp = NewObject<UUWPlatformerComponent>(Character, TEXT("Platformer"));
		OutComp->PresetName = Preset;
		Character->AddInstanceComponent(OutComp);
		OutComp->RegisterComponent();
		Character->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
		Character->DispatchBeginPlay();
		return Character;
	}

	void Frame(ACharacter* Character, UUWPlatformerComponent* Comp)
	{
		Comp->StepPlatformer(Dt);
		Character->GetCharacterMovement()->TickComponent(Dt, LEVELTICK_All, nullptr);
	}

	/** Steps until grounded; returns frames taken or -1. */
	int32 RunUntilGrounded(ACharacter* Character, UUWPlatformerComponent* Comp, int32 MaxFrames)
	{
		for (int32 i = 0; i < MaxFrames; ++i)
		{
			if (Character->GetCharacterMovement()->IsMovingOnGround())
			{
				return i;
			}
			Frame(Character, Comp);
		}
		return Character->GetCharacterMovement()->IsMovingOnGround() ? MaxFrames : -1;
	}
}

using namespace UWPlatformerWorldTest;

// ---------------------------------------------------------------------------------------------
// The fixture itself: collision queries must work in this world, or every test below measures nothing.
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWPlatformerWorldFixtureTest, "UWMechanics.Platformer.World.Fixture", UWPlatformerWorldTest::Flags)
bool FUWPlatformerWorldFixtureTest::RunTest(const FString& Parameters)
{
	FScopedWorld W(TEXT("UWPlatformerFixture"));
	SpawnBlock(W.World, FVector(0.0, 0.0, -50.0), FVector(2000.0, 2000.0, 50.0));

	FHitResult Hit;
	const bool bHit = W.World->LineTraceSingleByChannel(Hit, FVector(0.0, 0.0, 500.0), FVector(0.0, 0.0, -500.0), ECC_Pawn);
	TestTrue(TEXT("trace hits the floor"), bHit);
	TestEqual(TEXT("floor top at z=0"), Hit.ImpactPoint.Z, 0.0, 0.5);

	UUWPlatformerComponent* Comp = nullptr;
	ACharacter* Character = SpawnPlatformer(W.World, FVector(0.0, 0.0, 200.0), TEXT("Classic3D"), Comp);
	TestEqual(TEXT("character spawned at its location"), Character->GetActorLocation().Z, 200.0, 0.01);
	TestTrue(TEXT("character has authority (standalone)"), Character->HasAuthority());
	TestTrue(TEXT("platformer enabled by BeginPlay"), Comp->IsPlatformerEnabled());
	TestEqual(TEXT("starts airborne"), Comp->GetPlatformerState(), EUWPlatformerState::Airborne);

	const int32 Frames = RunUntilGrounded(Character, Comp, 240);
	TestTrue(TEXT("falls and lands on the floor"), Frames > 0);
	const float HalfHeight = Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	TestEqual(TEXT("rests on the floor"), Character->GetActorLocation().Z, static_cast<double>(HalfHeight), 3.0);
	return true;
}

// ---------------------------------------------------------------------------------------------
// Buffered jump: pressed in the air, fires on landing.
// ---------------------------------------------------------------------------------------------

namespace UWPlatformerWorldTest
{
	struct FBufferRun
	{
		bool bAirborneAtPress = false;
		bool bFiredBeforeLanding = false;
		int32 LandFrame = -1;
		double RestZ = 0.0;
		double PeakZAfterLanding = 0.0;
		double MaxUpSpeedAfterLanding = 0.0;
		EUWPlatformerState StateAfter = EUWPlatformerState::Inactive;
		bool bMoveTagJump = false;
	};

	FBufferRun RunBufferedDrop(FAutomationTestBase& Test, const FString& BufferTime)
	{
		FBufferRun Run;
		FScopedWorld W(TEXT("UWPlatformerBuffer"));
		SpawnBlock(W.World, FVector(0.0, 0.0, -50.0), FVector(2000.0, 2000.0, 50.0));
		UUWPlatformerComponent* Comp = nullptr;
		// Drop from 30 cm: Classic3D gravity x2 (1960 cm/s^2) lands in about 0.17 s.
		ACharacter* Character = SpawnPlatformer(W.World, FVector(0.0, 0.0, 88.0 + 30.0), TEXT("Classic3D"), Comp);
		UCharacterMovementComponent* Move = Character->GetCharacterMovement();
		FString Err;
		Test.TestTrue(TEXT("set buffer time"), Comp->SetParam(TEXT("JumpBufferTime"), BufferTime, Err));

		Run.RestZ = Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		Run.bAirborneAtPress = Move->IsFalling() && !Move->IsMovingOnGround();
		Comp->RequestJump();
		Comp->ReleaseJump();

		for (int32 i = 0; i < 120; ++i)
		{
			const bool bGroundedBefore = Move->IsMovingOnGround();
			Frame(Character, Comp);
			if (Run.LandFrame < 0)
			{
				if (Move->Velocity.Z > 1.0)
				{
					Run.bFiredBeforeLanding = true;
				}
				if (Move->IsMovingOnGround() && !bGroundedBefore)
				{
					Run.LandFrame = i;
				}
				continue;
			}
			Run.PeakZAfterLanding = FMath::Max(Run.PeakZAfterLanding, Character->GetActorLocation().Z);
			Run.MaxUpSpeedAfterLanding = FMath::Max(Run.MaxUpSpeedAfterLanding, Move->Velocity.Z);
			Run.bMoveTagJump |= Comp->GetStateTags().HasTagExact(UWPlatformerTags::Move_Jump);
		}
		Run.StateAfter = Comp->GetPlatformerState();
		return Run;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWPlatformerBufferedJumpWorldTest, "UWMechanics.Platformer.World.BufferedJumpLeavesGround", UWPlatformerWorldTest::Flags)
bool FUWPlatformerBufferedJumpWorldTest::RunTest(const FString& Parameters)
{
	// Window 0.3 s covers the 0.17 s fall.
	const FBufferRun Run = RunBufferedDrop(*this, TEXT("0.3"));
	TestTrue(TEXT("press happened in the air"), Run.bAirborneAtPress);
	TestFalse(TEXT("no jump before touching down"), Run.bFiredBeforeLanding);
	TestTrue(TEXT("landed"), Run.LandFrame >= 0);
	TestTrue(TEXT("left the ground with upward speed after landing"), Run.MaxUpSpeedAfterLanding > 500.0);
	TestTrue(FString::Printf(TEXT("rose well above rest height (peak %.1f, rest %.1f)"), Run.PeakZAfterLanding, Run.RestZ),
		Run.PeakZAfterLanding > Run.RestZ + 50.0);
	TestTrue(TEXT("tagged as a plain jump"), Run.bMoveTagJump);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWPlatformerExpiredBufferWorldTest, "UWMechanics.Platformer.World.ExpiredBufferStaysGrounded", UWPlatformerWorldTest::Flags)
bool FUWPlatformerExpiredBufferWorldTest::RunTest(const FString& Parameters)
{
	// Negative control: window 0.05 s expires long before the 0.17 s fall ends.
	const FBufferRun Run = RunBufferedDrop(*this, TEXT("0.05"));
	TestTrue(TEXT("press happened in the air"), Run.bAirborneAtPress);
	TestTrue(TEXT("landed"), Run.LandFrame >= 0);
	TestTrue(FString::Printf(TEXT("no upward speed after landing (%.1f)"), Run.MaxUpSpeedAfterLanding), Run.MaxUpSpeedAfterLanding < 1.0);
	TestTrue(TEXT("stayed at rest height"), Run.PeakZAfterLanding < Run.RestZ + 3.0);
	TestEqual(TEXT("ends grounded"), Run.StateAfter, EUWPlatformerState::Grounded);
	return true;
}

// ---------------------------------------------------------------------------------------------
// Disable restores every value the layer changed.
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWPlatformerRestoreWorldTest, "UWMechanics.Platformer.World.DisableRestoresMovement", UWPlatformerWorldTest::Flags)
bool FUWPlatformerRestoreWorldTest::RunTest(const FString& Parameters)
{
	FScopedWorld W(TEXT("UWPlatformerRestore"));
	SpawnBlock(W.World, FVector(0.0, 0.0, -50.0), FVector(2000.0, 2000.0, 50.0));

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ACharacter* Character = W.World->SpawnActor<ACharacter>(ACharacter::StaticClass(), FVector(0.0, 0.0, 400.0), FRotator::ZeroRotator, Params);
	UCharacterMovementComponent* Move = Character->GetCharacterMovement();
	Move->bRunPhysicsWithNoController = true;
	Move->GravityScale = 1.3f;
	Move->AirControl = 0.11f;
	Move->MaxFlySpeed = 777.f;
	Move->SetMovementMode(MOVE_Falling);

	UUWPlatformerComponent* Comp = NewObject<UUWPlatformerComponent>(Character, TEXT("Platformer"));
	Comp->PresetName = TEXT("Classic3D");
	Character->AddInstanceComponent(Comp);
	Comp->RegisterComponent();
	Character->DispatchBeginPlay();

	TestEqual(TEXT("captured base gravity"), Comp->GetBaseGravityScale(), 1.3f, 1e-5f);
	TestEqual(TEXT("Classic3D overrides air control"), Move->AirControl, 0.6f, 1e-5f);
	Frame(Character, Comp);
	// x2 profile gravity, x0.7 apex hang at rest: 1.3 * 1.4 = 1.82.
	TestEqual(TEXT("airborne gravity scaled by the profile"), Move->GravityScale, 1.3f * 2.f * 0.7f, 1e-4f);

	Comp->SetPlatformerEnabled(false);
	TestFalse(TEXT("disabled"), Comp->IsPlatformerEnabled());
	TestEqual(TEXT("gravity restored"), Move->GravityScale, 1.3f, 1e-5f);
	TestEqual(TEXT("air control restored"), Move->AirControl, 0.11f, 1e-5f);
	TestEqual(TEXT("fly speed restored"), Move->MaxFlySpeed, 777.f, 1e-5f);
	TestEqual(TEXT("inactive state"), Comp->GetPlatformerState(), EUWPlatformerState::Inactive);
	TestEqual(TEXT("no state tags"), Comp->GetStateTags().Num(), 0);

	// Negative control: a disabled layer ignores input entirely.
	const double ZBefore = Move->Velocity.Z;
	Comp->RequestJump();
	TestEqual(TEXT("disabled: RequestJump does nothing"), Move->Velocity.Z, ZBefore, 0.001);

	Comp->SetPlatformerEnabled(true);
	TestTrue(TEXT("re-enabled"), Comp->IsPlatformerEnabled());
	TestEqual(TEXT("re-enable re-captures the (restored) base"), Comp->GetBaseGravityScale(), 1.3f, 1e-5f);
	return true;
}

// ---------------------------------------------------------------------------------------------
// Ledge grab and climb against real collision.
// ---------------------------------------------------------------------------------------------

namespace UWPlatformerWorldTest
{
	/** Floor at z=0, a block whose face is at x=100 and whose top is at TopZ; character falls beside it facing +X. */
	ACharacter* SetupLedge(UWorld* World, double TopZ, UUWPlatformerComponent*& OutComp)
	{
		SpawnBlock(World, FVector(0.0, 0.0, -50.0), FVector(2000.0, 2000.0, 50.0));
		SpawnBlock(World, FVector(300.0, 0.0, TopZ * 0.5), FVector(200.0, 400.0, TopZ * 0.5));
		// Centre 80 below a 200 top; bottom of the capsule is 32 above the floor, so it is airborne.
		return SpawnPlatformer(World, FVector(56.0, 0.0, 120.0), TEXT("Classic3D"), OutComp);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWPlatformerLedgeWorldTest, "UWMechanics.Platformer.World.LedgeGrabAndClimb", UWPlatformerWorldTest::Flags)
bool FUWPlatformerLedgeWorldTest::RunTest(const FString& Parameters)
{
	FScopedWorld W(TEXT("UWPlatformerLedge"));
	UUWPlatformerComponent* Comp = nullptr;
	ACharacter* Character = SetupLedge(W.World, 200.0, Comp);
	UCharacterMovementComponent* Move = Character->GetCharacterMovement();
	const float Radius = Character->GetCapsuleComponent()->GetScaledCapsuleRadius();
	const float HalfHeight = Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const float OriginalFlySpeed = Move->MaxFlySpeed;

	Frame(Character, Comp);
	TestEqual(TEXT("grabbed the ledge"), Comp->GetPlatformerState(), EUWPlatformerState::LedgeHang);
	TestTrue(TEXT("state tag LedgeHang"), Comp->GetStateTags().HasTagExact(UWPlatformerTags::State_LedgeHang));
	TestEqual(TEXT("held in flying mode"), Move->MovementMode.GetValue(), MOVE_Flying);
	const FVector Hang = Character->GetActorLocation();
	TestEqual(TEXT("hang X: radius + gap off the wall face"), Hang.X, 100.0 - Radius - 2.0, 0.5);
	TestEqual(TEXT("hang Z: 70 below the top"), Hang.Z, 130.0, 0.5);

	for (int32 i = 0; i < 30; ++i)
	{
		Frame(Character, Comp);
	}
	TestTrue(TEXT("still hanging half a second later, not sliding"), Character->GetActorLocation().Equals(Hang, 0.5));

	Comp->RequestJump();
	TestEqual(TEXT("jump while hanging climbs"), Comp->GetPlatformerState(), EUWPlatformerState::LedgeClimb);
	for (int32 i = 0; i < 40; ++i)
	{
		Frame(Character, Comp);
	}
	const FVector Top = Character->GetActorLocation();
	TestTrue(FString::Printf(TEXT("stands past the edge (x=%.1f)"), Top.X), Top.X > 100.0 + Radius);
	TestEqual(TEXT("stands on the top"), Top.Z, 200.0 + HalfHeight, 3.0);
	TestTrue(TEXT("movement component walking on the ledge"), Move->IsMovingOnGround());
	TestEqual(TEXT("fly speed restored after the climb"), Move->MaxFlySpeed, OriginalFlySpeed, 1e-4f);
	TestEqual(TEXT("platformer grounded"), Comp->GetPlatformerState(), EUWPlatformerState::Grounded);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWPlatformerLedgeTooHighWorldTest, "UWMechanics.Platformer.World.LedgeOutOfReachIgnored", UWPlatformerWorldTest::Flags)
bool FUWPlatformerLedgeTooHighWorldTest::RunTest(const FString& Parameters)
{
	// Negative control: the same wall with its top 180 above the capsule centre (band ends at 120).
	FScopedWorld W(TEXT("UWPlatformerLedgeHigh"));
	UUWPlatformerComponent* Comp = nullptr;
	ACharacter* Character = SetupLedge(W.World, 300.0, Comp);
	Frame(Character, Comp);
	TestNotEqual(TEXT("no grab"), Comp->GetPlatformerState(), EUWPlatformerState::LedgeHang);
	TestEqual(TEXT("still falling"), Character->GetCharacterMovement()->MovementMode.GetValue(), MOVE_Falling);

	FString Err;
	TestTrue(TEXT("raise the reach band"), Comp->SetParam(TEXT("LedgeMaxHeightAboveCenter"), TEXT("200"), Err));
	Character->SetActorLocation(FVector(56.0, 0.0, 220.0));
	Character->GetCharacterMovement()->Velocity = FVector::ZeroVector;
	Frame(Character, Comp);
	TestEqual(TEXT("in reach now (80 below the top): grabbed"), Comp->GetPlatformerState(), EUWPlatformerState::LedgeHang);

	Comp->RequestLedgeDrop();
	TestEqual(TEXT("drop lets go"), Comp->GetPlatformerState(), EUWPlatformerState::Airborne);
	TestEqual(TEXT("drop returns to falling"), Character->GetCharacterMovement()->MovementMode.GetValue(), MOVE_Falling);
	Frame(Character, Comp);
	TestNotEqual(TEXT("regrab cooldown prevents an instant regrab"), Comp->GetPlatformerState(), EUWPlatformerState::LedgeHang);
	return true;
}

// ---------------------------------------------------------------------------------------------
// Coyote time against a real edge.
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWPlatformerCoyoteWorldTest, "UWMechanics.Platformer.World.CoyoteJumpAfterEdge", UWPlatformerWorldTest::Flags)
bool FUWPlatformerCoyoteWorldTest::RunTest(const FString& Parameters)
{
	for (int32 Pass = 0; Pass < 2; ++Pass)
	{
		const bool bLate = (Pass == 1);
		FScopedWorld W(bLate ? TEXT("UWPlatformerCoyoteLate") : TEXT("UWPlatformerCoyote"));
		// Platform ends at x=0; the character stands near the edge and is pushed off at 600 cm/s.
		SpawnBlock(W.World, FVector(-1000.0, 0.0, -50.0), FVector(1000.0, 1000.0, 50.0));
		UUWPlatformerComponent* Comp = nullptr;
		ACharacter* Character = SpawnPlatformer(W.World, FVector(-10.0, 0.0, 90.0), TEXT("Classic3D"), Comp);
		UCharacterMovementComponent* Move = Character->GetCharacterMovement();
		AddInfo(FString::Printf(TEXT("pass %d"), Pass));
		// Trap: in the editor, UCharacterMovementComponent::StartFalling refuses to leave a walkable
		// floor until the world has begun play and its clock reads >= 1 s (a PIE first-frame guard).
		// A CreateWorld world has done neither, so walking off an edge would perch on it for ever.
		W.World->SetBegunPlay(true);
		W.World->TimeSeconds = 10.0;
		TestTrue(TEXT("settles on the platform"), RunUntilGrounded(Character, Comp, 60) >= 0);
		Frame(Character, Comp);

		Move->GroundFriction = 0.f;
		Move->BrakingDecelerationWalking = 0.f;
		int32 AirFrames = 0;
		for (int32 i = 0; i < 120 && AirFrames == 0; ++i)
		{
			Move->Velocity = FVector(600.0, 0.0, Move->Velocity.Z);
			Frame(Character, Comp);

			if (!Move->IsMovingOnGround())
			{
				AirFrames = 1;
			}
		}
		TestEqual(TEXT("walked off the edge"), AirFrames, 1);

		// Coyote time is 0.1 s: 3 frames (0.05 s) is inside, 9 frames (0.15 s) is outside.
		const int32 Wait = bLate ? 9 : 3;
		for (int32 i = 0; i < Wait; ++i)
		{
			Frame(Character, Comp);
		}
		const double VzBefore = Move->Velocity.Z;
		TestTrue(TEXT("falling before the press"), VzBefore < 0.0);
		Comp->RequestJump();
		if (bLate)
		{
			TestEqual(TEXT("late press: no jump"), Move->Velocity.Z, VzBefore, 0.001);
		}
		else
		{
			TestEqual(TEXT("coyote press: full ground jump speed"), Move->Velocity.Z, 1000.0, 0.5);
			TestEqual(TEXT("coyote jump is chain stage 0"), Comp->GetJumpStage(), 0);
		}
	}
	return true;
}

// ---------------------------------------------------------------------------------------------
// Lua surface.
// ---------------------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWPlatformerLuaTest, "UWMechanics.Platformer.Lua.Surface", UWPlatformerWorldTest::Flags)
bool FUWPlatformerLuaTest::RunTest(const FString& Parameters)
{
	FScopedWorld W(TEXT("UWPlatformerLua"));
	SpawnBlock(W.World, FVector(0.0, 0.0, -50.0), FVector(2000.0, 2000.0, 50.0));
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Params.Name = TEXT("LuaHero");
	ACharacter* Character = W.World->SpawnActor<ACharacter>(ACharacter::StaticClass(), FVector(0.0, 0.0, 300.0), FRotator::ZeroRotator, Params);
	Character->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
	Character->DispatchBeginPlay();

	UWorld* TestWorld = W.World;
	FUWPlatformerLuaExtension Lua([TestWorld]() { return TestWorld; });
	TestEqual(TEXT("table name"), Lua.GetTableName(), FString(TEXT("platformer")));
	TestTrue(TEXT("API reference mentions set_profile"), FString::Join(Lua.GetApiReferenceLines(), TEXT("\n")).Contains(TEXT("set_profile")));

	FString Out;
	TestTrue(TEXT("list_presets"), Lua.CallFunction(TEXT("list_presets"), {}, Out));
	TestEqual(TEXT("presets"), Out, FString(TEXT("Classic3D,Precision2D,Floaty")));

	TestFalse(TEXT("get_state before set_profile fails"), Lua.CallFunction(TEXT("get_state"), { TEXT("LuaHero") }, Out));
	TestTrue(TEXT("error says to call set_profile"), Out.Contains(TEXT("set_profile")));

	TestTrue(TEXT("set_profile adds the component"), Lua.CallFunction(TEXT("set_profile"), { TEXT("LuaHero"), TEXT("floaty") }, Out));
	TestEqual(TEXT("canonical preset name returned"), Out, FString(TEXT("Floaty")));
	UUWPlatformerComponent* Comp = UUWPlatformerComponent::FindPlatformerComponent(Character);
	TestNotNull(TEXT("component exists"), Comp);
	if (!Comp)
	{
		return false;
	}
	TestTrue(TEXT("component enabled"), Comp->IsPlatformerEnabled());
	TestEqual(TEXT("Floaty air jumps"), Comp->ActiveSettings.MaxAirJumps, 2);

	TestTrue(TEXT("set_param"), Lua.CallFunction(TEXT("set_param"), { TEXT("LuaHero"), TEXT("maxairjumps"), TEXT("4") }, Out));
	TestEqual(TEXT("set_param returns the value in effect"), Out, FString(TEXT("4")));
	TestEqual(TEXT("override applied"), Comp->ActiveSettings.MaxAirJumps, 4);
	TestTrue(TEXT("get_param"), Lua.CallFunction(TEXT("get_param"), { TEXT("LuaHero"), TEXT("MaxAirJumps") }, Out));
	TestEqual(TEXT("get_param value"), Out, FString(TEXT("4")));

	TestTrue(TEXT("get_state"), Lua.CallFunction(TEXT("get_state"), { TEXT("LuaHero") }, Out));
	TSharedPtr<FJsonObject> Json;
	TestTrue(TEXT("get_state is JSON"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Out), Json) && Json.IsValid());
	if (Json.IsValid())
	{
		TestEqual(TEXT("json preset"), Json->GetStringField(TEXT("preset")), FString(TEXT("Floaty")));
		TestEqual(TEXT("json state"), Json->GetStringField(TEXT("state")), FString(TEXT("Airborne")));
		TestEqual(TEXT("json air_jumps_max"), static_cast<int32>(Json->GetNumberField(TEXT("air_jumps_max"))), 4);
		TestTrue(TEXT("json enabled"), Json->GetBoolField(TEXT("enabled")));
	}

	// Negative controls.
	TestFalse(TEXT("unknown preset"), Lua.CallFunction(TEXT("set_profile"), { TEXT("LuaHero"), TEXT("Wobbly") }, Out));
	TestFalse(TEXT("unknown param"), Lua.CallFunction(TEXT("set_param"), { TEXT("LuaHero"), TEXT("Nope"), TEXT("1") }, Out));
	TestFalse(TEXT("bad value"), Lua.CallFunction(TEXT("set_param"), { TEXT("LuaHero"), TEXT("MaxAirJumps"), TEXT("many") }, Out));
	TestEqual(TEXT("bad value left the override alone"), Comp->ActiveSettings.MaxAirJumps, 4);
	TestFalse(TEXT("unknown actor"), Lua.CallFunction(TEXT("get_state"), { TEXT("NobodyHere") }, Out));

	TestTrue(TEXT("enable false"), Lua.CallFunction(TEXT("enable"), { TEXT("LuaHero"), TEXT("false") }, Out));
	TestEqual(TEXT("reports disabled"), Out, FString(TEXT("false")));
	TestFalse(TEXT("component disabled"), Comp->IsPlatformerEnabled());

	TestTrue(TEXT("set_profile back to Classic3D"), Lua.CallFunction(TEXT("set_profile"), { TEXT("LuaHero"), TEXT("Classic3D") }, Out));
	TestEqual(TEXT("preset change clears overrides"), Comp->GetParamOverrides().Num(), 0);
	TestEqual(TEXT("Classic3D air jumps"), Comp->ActiveSettings.MaxAirJumps, 0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
