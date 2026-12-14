// Copyright NALWorlds Team. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "UWBlastZone.h"
#include "UWFighterComponent.h"
#include "UWFighterMatchSubsystem.h"
#include "UWFighterRuleset.h"

#include "Core/IUWLuaExtension.h"
#include "Core/UWLuaExtensionRegistry.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"

namespace UWFighterWorldTest
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter;

	/** A throwaway game world, destroyed with the scope. */
	struct FTestWorld
	{
		UWorld* World = nullptr;

		FTestWorld()
		{
			World = UWorld::CreateWorld(EWorldType::Game, false, FName(TEXT("UWFighterTestWorld")));
			World->InitializeActorsForPlay(FURL());
		}

		~FTestWorld()
		{
			if (World)
			{
				World->DestroyWorld(false);
			}
		}

		UUWFighterMatchSubsystem* Match() const { return World->GetSubsystem<UUWFighterMatchSubsystem>(); }

		/** An ACharacter with a fighter component on the Melee-like ruleset, begun play. */
		UUWFighterComponent* SpawnFighter(const FVector& Location, UUWFighterRuleset* Ruleset, bool bWithFighter = true, ACharacter** OutCharacter = nullptr)
		{
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			ACharacter* Character = World->SpawnActor<ACharacter>(ACharacter::StaticClass(), Location, FRotator::ZeroRotator, Params);
			UUWFighterComponent* Fighter = nullptr;
			if (bWithFighter)
			{
				Fighter = NewObject<UUWFighterComponent>(Character, TEXT("Fighter"));
				Fighter->Ruleset = Ruleset;
				Fighter->RegisterComponent();
			}
			Character->DispatchBeginPlay();
			if (OutCharacter)
			{
				*OutCharacter = Character;
			}
			return Fighter;
		}
	};

	UUWFighterRuleset* MeleeRuleset()
	{
		return UUWFighterRuleset::CreateFromPreset(GetTransientPackage(), EUWFighterRulesetPreset::MeleeLike);
	}

	FUWFighterHitbox BasicHitbox(float Damage, float Angle, float BKB, float KBG)
	{
		FUWFighterHitbox Hitbox;
		Hitbox.MoveId = TEXT("TestMove");
		Hitbox.Damage = Damage;
		Hitbox.AngleDeg = Angle;
		Hitbox.BaseKnockback = BKB;
		Hitbox.KnockbackGrowth = KBG;
		return Hitbox;
	}

	void StepBoth(UUWFighterComponent* A, UUWFighterComponent* B, int32 Frames)
	{
		for (int32 Index = 0; Index < Frames; ++Index)
		{
			if (A) { A->AdvanceFrames(1); }
			if (B) { B->AdvanceFrames(1); }
		}
	}

	/** Independent model of the launch: move, then decay the launch magnitude by 0.051 and
	 *  apply gravity on the separate fall channel. Returns (horizontal, vertical) displacement
	 *  in cm after Frames frames. */
	FVector2D ReferenceLaunchDisplacement(double AngleDeg, double KB, int32 Frames, double UnitToCm, double Gravity, double MaxFall)
	{
		const double Rad = FMath::DegreesToRadians(AngleDeg);
		double Speed = KB * 0.03;
		const double Cx = FMath::Cos(Rad), Cy = FMath::Sin(Rad);
		double Fall = 0.0;
		FVector2D Pos(0.0, 0.0);
		for (int32 Frame = 0; Frame < Frames; ++Frame)
		{
			Pos.X += Speed * Cx * UnitToCm;
			Pos.Y += (Speed * Cy + Fall) * UnitToCm;
			Speed = Speed <= 0.051 ? 0.0 : Speed - 0.051;
			Fall = FMath::Max(Fall - Gravity, -MaxFall);
		}
		return Pos;
	}
}

using namespace UWFighterWorldTest;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWFighterApplyHitMovesTest, "UWMechanics.Fighter.World.ApplyHitLaunchesCharacter", UWFighterWorldTest::Flags)
bool FUWFighterApplyHitMovesTest::RunTest(const FString& Parameters)
{
	FTestWorld TW;
	UUWFighterRuleset* Rules = MeleeRuleset();
	ACharacter* AttackerChar = nullptr;
	ACharacter* VictimChar = nullptr;
	UUWFighterComponent* Attacker = TW.SpawnFighter(FVector(0, 0, 0), Rules, true, &AttackerChar);
	UUWFighterComponent* Victim = TW.SpawnFighter(FVector(200, 0, 0), Rules, true, &VictimChar);
	if (!TestNotNull(TEXT("attacker"), Attacker) || !TestNotNull(TEXT("victim"), Victim))
	{
		return false;
	}
	TestTrue(TEXT("fixture: server authority"), VictimChar->HasAuthority());
	TestTrue(TEXT("fixture: both registered with the match"), TW.Match() && TW.Match()->GetFighters().Num() == 2);

	const FVector Start = VictimChar->GetActorLocation();
	const FUWHitResult R = Victim->ApplyHit(AttackerChar, BasicHitbox(10, 45, 30, 100), FVector2D::ZeroVector);

	TestTrue(TEXT("hit connected"), R.bHit);
	TestEqual(TEXT("percent 10"), Victim->GetPercent(), 10.f, 1e-4f);
	TestEqual(TEXT("knockback 56.4"), R.Knockback, 56.4f, 1e-3f);
	TestEqual(TEXT("hitlag floor(10/3 + 3)"), R.HitlagFrames, 6);
	TestEqual(TEXT("hitstun floor(56.4 * 0.4)"), R.HitstunFrames, 22);
	TestFalse(TEXT("below tumble threshold"), R.bTumble);
	TestEqual(TEXT("state hitlag"), Victim->GetFighterState(), EUWFighterState::Hitlag);
	TestTrue(TEXT("victim frozen"), VictimChar->CustomTimeDilation < 0.01f);
	TestTrue(TEXT("attacker frozen"), AttackerChar->CustomTimeDilation < 0.01f);
	TestFalse(TEXT("cannot act in hitlag"), Victim->CanAct());
	TestEqual(TEXT("victim movement handed over"), VictimChar->GetCharacterMovement()->MovementMode.GetValue(), MOVE_None);

	StepBoth(Attacker, Victim, 5);
	TestEqual(TEXT("still in hitlag after 5 frames"), Victim->GetFighterState(), EUWFighterState::Hitlag);
	TestTrue(TEXT("no movement during hitlag"), VictimChar->GetActorLocation().Equals(Start, 0.01));

	StepBoth(Attacker, Victim, 1);
	TestEqual(TEXT("hitstun after hitlag"), Victim->GetFighterState(), EUWFighterState::Hitstun);
	TestEqual(TEXT("victim unfrozen"), VictimChar->CustomTimeDilation, 1.f, 1e-6f);
	TestEqual(TEXT("attacker unfrozen"), AttackerChar->CustomTimeDilation, 1.f, 1e-6f);
	TestTrue(TEXT("launched"), Victim->IsLaunched());

	// Hitstun: 21 frames still stunned, the 22nd frees the fighter.
	StepBoth(Attacker, Victim, 21);
	TestFalse(TEXT("cannot act at hitstun frame 21"), Victim->CanAct());
	StepBoth(Attacker, Victim, 1);
	TestTrue(TEXT("can act after 22 hitstun frames"), Victim->CanAct());

	const FVector Moved = VictimChar->GetActorLocation() - Start;
	const FVector2D Expected = ReferenceLaunchDisplacement(45.0, 56.4, 22, Rules->Rules.UnitToCm, Victim->Gravity, Victim->FallSpeed);
	TestEqual(TEXT("moved away from the attacker (+X)"), Moved.X, Expected.X, 1.0);
	TestEqual(TEXT("vertical displacement"), Moved.Z, Expected.Y, 1.0);
	TestTrue(TEXT("travelled a real distance"), Moved.X > 100.0);
	TestEqual(TEXT("no sideways drift"), Moved.Y, 0.0, 0.01);

	// The launch keeps decaying after hitstun; once it stops, character movement gets the body back.
	StepBoth(Attacker, Victim, 40);
	TestFalse(TEXT("launch ended"), Victim->IsLaunched());
	TestEqual(TEXT("movement restored as falling"), VictimChar->GetCharacterMovement()->MovementMode.GetValue(), MOVE_Falling);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWFighterDirectionTest, "UWMechanics.Fighter.World.LaunchDirectionAndDI", UWFighterWorldTest::Flags)
bool FUWFighterDirectionTest::RunTest(const FString& Parameters)
{
	FTestWorld TW;
	UUWFighterRuleset* Rules = MeleeRuleset();
	ACharacter* AttackerChar = nullptr;
	ACharacter* LeftChar = nullptr;
	ACharacter* PlainChar = nullptr;
	ACharacter* DIChar = nullptr;
	TW.SpawnFighter(FVector(0, 0, 0), Rules, /*bWithFighter*/ false, &AttackerChar); // a non-fighter attacker
	UUWFighterComponent* Left = TW.SpawnFighter(FVector(-300, 0, 0), Rules, true, &LeftChar);
	UUWFighterComponent* Plain = TW.SpawnFighter(FVector(0, 1000, 0), Rules, true, &PlainChar);
	UUWFighterComponent* WithDI = TW.SpawnFighter(FVector(0, 2000, 0), Rules, true, &DIChar);

	// Negative control on direction: an attacker on the right sends the victim left.
	const FVector LeftStart = LeftChar->GetActorLocation();
	const FUWHitResult RL = Left->ApplyHit(AttackerChar, BasicHitbox(10, 45, 30, 100), FVector2D::ZeroVector);
	TestTrue(TEXT("non-fighter attacker frozen for hitlag"), AttackerChar->CustomTimeDilation < 0.01f);
	Left->AdvanceFrames(RL.HitlagFrames);
	TestEqual(TEXT("non-fighter attacker released after hitlag"), AttackerChar->CustomTimeDilation, 1.f, 1e-6f);
	Left->AdvanceFrames(10);
	TestTrue(TEXT("knocked to -X"), LeftChar->GetActorLocation().X < LeftStart.X - 20.0);

	// DI: a 0-degree launch, one victim holds up (perpendicular), the other does nothing.
	// Attackers placed so both are sent along +X; the stick's +Y is up in the fighter plane.
	AActor* AttackerForPlain = AttackerChar;
	AttackerChar->SetActorLocation(FVector(-200, 1000, 0));
	const FUWHitResult RP = Plain->ApplyHit(AttackerForPlain, BasicHitbox(12, 0, 50, 100), FVector2D::ZeroVector);
	Plain->AdvanceFrames(RP.HitlagFrames);
	const FVector PlainVelocity = Plain->GetLaunchVelocity();

	AttackerChar->SetActorLocation(FVector(-200, 2000, 0));
	const FUWHitResult RD = WithDI->ApplyHit(AttackerChar, BasicHitbox(12, 0, 50, 100), FVector2D(0, 1));
	TestEqual(TEXT("DI preview at impact"), RD.FinalAngleDeg, 18.f, 1e-3f);
	WithDI->AdvanceFrames(RD.HitlagFrames);
	const FVector DIVelocity = WithDI->GetLaunchVelocity();

	const double PlainAngle = FMath::RadiansToDegrees(FMath::Atan2(PlainVelocity.Z, PlainVelocity.X));
	const double DIAngle = FMath::RadiansToDegrees(FMath::Atan2(DIVelocity.Z, DIVelocity.X));
	TestEqual(TEXT("no DI: flat launch"), PlainAngle, 0.0, 1e-2);
	TestEqual(TEXT("full perpendicular DI: 18 degrees"), DIAngle, 18.0, 1e-2);
	TestEqual(TEXT("DI does not change speed"), DIVelocity.Size(), PlainVelocity.Size(), 1e-2);

	// The stick is re-read at the end of hitlag: change it mid-hitlag and the launch follows.
	AttackerChar->SetActorLocation(FVector(-200, 1000, 0));
	Plain->ResetForMatch(3);
	PlainChar->SetActorLocation(FVector(0, 1000, 0));
	const FUWHitResult RS = Plain->ApplyHit(AttackerChar, BasicHitbox(12, 0, 50, 100), FVector2D(0, 1));
	Plain->SetStickInput(FVector2D(0, -1));
	Plain->AdvanceFrames(RS.HitlagFrames);
	const FVector Late = Plain->GetLaunchVelocity();
	TestEqual(TEXT("DI read at end of hitlag"), FMath::RadiansToDegrees(FMath::Atan2(Late.Z, Late.X)), -18.0, 1e-2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWFighterShieldWorldTest, "UWMechanics.Fighter.World.ShieldAndBreak", UWFighterWorldTest::Flags)
bool FUWFighterShieldWorldTest::RunTest(const FString& Parameters)
{
	FTestWorld TW;
	UUWFighterRuleset* Rules = MeleeRuleset(); // shield 60
	ACharacter* AttackerChar = nullptr;
	UUWFighterComponent* Attacker = TW.SpawnFighter(FVector(0, 0, 0), Rules, true, &AttackerChar);
	UUWFighterComponent* Victim = TW.SpawnFighter(FVector(200, 0, 0), Rules);

	Victim->SetShieldHeld(true);
	TestEqual(TEXT("shielding"), Victim->GetFighterState(), EUWFighterState::Shield);

	const FUWHitResult R = Victim->ApplyHit(AttackerChar, BasicHitbox(10, 45, 30, 100), FVector2D::ZeroVector);
	TestTrue(TEXT("shielded"), R.bShielded);
	TestFalse(TEXT("not a body hit"), R.bHit);
	TestEqual(TEXT("no percent through shield"), Victim->GetPercent(), 0.f, 1e-6f);
	TestEqual(TEXT("shield took the damage"), Victim->GetShieldHealth(), 50.f, 1e-3f);
	TestEqual(TEXT("melee shieldstun floor((10+4.45)/2.235)"), R.ShieldstunFrames, 6);
	TestFalse(TEXT("cannot act in shieldstun"), Victim->CanAct());
	TestFalse(TEXT("not launched"), Victim->IsLaunched());

	// Releasing during shieldstun keeps the shield up until the stun ends.
	Victim->SetShieldHeld(false);
	StepBoth(Attacker, Victim, 5);
	TestEqual(TEXT("still shielding in stun"), Victim->GetFighterState(), EUWFighterState::Shield);
	StepBoth(Attacker, Victim, 1);
	TestEqual(TEXT("dropped after stun"), Victim->GetFighterState(), EUWFighterState::Idle);
	TestTrue(TEXT("actionable"), Victim->CanAct());

	// Big hit breaks the shield.
	Victim->SetShieldHeld(true);
	const FUWHitResult Big = Victim->ApplyHit(AttackerChar, BasicHitbox(70, 45, 30, 100), FVector2D::ZeroVector);
	TestTrue(TEXT("shield broke"), Big.bShieldBroken);
	TestEqual(TEXT("shield break state"), Victim->GetFighterState(), EUWFighterState::ShieldBreak);
	TestFalse(TEXT("helpless"), Victim->CanAct());
	Victim->AdvanceFrames(Rules->Rules.ShieldBreakFrames - 1);
	TestEqual(TEXT("still broken one frame early"), Victim->GetFighterState(), EUWFighterState::ShieldBreak);
	Victim->AdvanceFrames(1);
	TestEqual(TEXT("recovered"), Victim->GetFighterState(), EUWFighterState::Idle);
	TestEqual(TEXT("recover health"), Victim->GetShieldHealth(), Rules->Rules.ShieldBreakRecoverHealth, 1e-3f);

	// Negative control: an unblockable hitbox ignores the shield.
	Victim->SetShieldHeld(true);
	FUWFighterHitbox Grab = BasicHitbox(8, 45, 30, 100);
	Grab.bUnblockable = true;
	Grab.MoveId = TEXT("Grab"); // TestMove was staled twice by the shield hits above
	TestEqual(TEXT("shield hits entered the stale queue"), Attacker->GetStaleMultiplier(TEXT("TestMove")), 1.f - 0.09f - 0.08f, 1e-4f);
	const FUWHitResult G = Victim->ApplyHit(AttackerChar, Grab, FVector2D::ZeroVector);
	TestTrue(TEXT("unblockable hits the body"), G.bHit && !G.bShielded);
	TestEqual(TEXT("percent from unblockable"), Victim->GetPercent(), 8.f, 1e-4f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWFighterStalingWorldTest, "UWMechanics.Fighter.World.StalingAcrossHits", UWFighterWorldTest::Flags)
bool FUWFighterStalingWorldTest::RunTest(const FString& Parameters)
{
	FTestWorld TW;
	UUWFighterRuleset* Rules = MeleeRuleset();
	ACharacter* AttackerChar = nullptr;
	UUWFighterComponent* Attacker = TW.SpawnFighter(FVector(0, 0, 0), Rules, true, &AttackerChar);
	UUWFighterComponent* Victim = TW.SpawnFighter(FVector(200, 0, 0), Rules);

	const FUWHitResult First = Victim->ApplyHit(AttackerChar, BasicHitbox(10, 45, 30, 100), FVector2D::ZeroVector);
	TestEqual(TEXT("fresh hit full damage"), First.Damage, 10.f, 1e-4f);
	StepBoth(Attacker, Victim, 120);
	const FUWHitResult Second = Victim->ApplyHit(AttackerChar, BasicHitbox(10, 45, 30, 100), FVector2D::ZeroVector);
	TestEqual(TEXT("second use staled x0.91"), Second.Damage, 9.1f, 1e-4f);
	TestEqual(TEXT("percent accumulates"), Victim->GetPercent(), 19.1f, 1e-3f);
	TestEqual(TEXT("attacker's next use"), Attacker->GetStaleMultiplier(TEXT("TestMove")), 1.f - 0.09f - 0.08f, 1e-4f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWFighterBlastZoneTest, "UWMechanics.Fighter.World.BlastZoneKOAndMatch", UWFighterWorldTest::Flags)
bool FUWFighterBlastZoneTest::RunTest(const FString& Parameters)
{
	FTestWorld TW;
	UUWFighterRuleset* Rules = MeleeRuleset();
	AUWBlastZone* Zone = TW.World->SpawnActor<AUWBlastZone>(AUWBlastZone::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator);
	Zone->bPollFighters = false; // the test drives evaluation explicitly
	Zone->DispatchBeginPlay();

	ACharacter* AttackerChar = nullptr;
	ACharacter* VictimChar = nullptr;
	UUWFighterComponent* Attacker = TW.SpawnFighter(FVector(-200, 0, 0), Rules, true, &AttackerChar);
	UUWFighterComponent* Victim = TW.SpawnFighter(FVector(200, 0, 0), Rules, true, &VictimChar);
	UUWFighterMatchSubsystem* Match = TW.Match();
	if (!TestNotNull(TEXT("match subsystem"), Match))
	{
		return false;
	}

	TestFalse(TEXT("start without stocks or time is refused"), Match->StartMatch(0, 0.f));
	TestTrue(TEXT("stock match starts"), Match->StartMatch(2, 0.f));
	TestEqual(TEXT("2 stocks"), Victim->GetStocks(), 2);

	// Negative control: inside the zone nothing happens.
	TestEqual(TEXT("nobody outside"), Zone->EvaluateFighters(), 0);

	Victim->ApplyHit(AttackerChar, BasicHitbox(10, 45, 30, 100), FVector2D::ZeroVector);
	Victim->AdvanceFrames(10);
	VictimChar->SetActorLocation(FVector(10000, 0, 0));
	TestEqual(TEXT("one KO"), Zone->EvaluateFighters(), 1);
	TestEqual(TEXT("state KO"), Victim->GetFighterState(), EUWFighterState::KO);
	TestEqual(TEXT("stock taken"), Victim->GetStocks(), 1);
	TestEqual(TEXT("fall counted"), Victim->GetFallCount(), 1);
	TestEqual(TEXT("KO credited to the attacker"), Attacker->GetKOCount(), 1);
	TestTrue(TEXT("match still running"), Match->IsMatchActive());
	TestEqual(TEXT("KO'd fighter not KO'd twice"), Zone->EvaluateFighters(), 0);

	// Respawn after the delay, at the zone's default respawn point, invincible.
	const int32 RespawnFrames = FUWFighterMath::SecondsToFrames(Rules->Rules.RespawnDelaySeconds);
	Victim->AdvanceFrames(RespawnFrames - 1);
	TestEqual(TEXT("still KO one frame early"), Victim->GetFighterState(), EUWFighterState::KO);
	Victim->AdvanceFrames(1);
	TestEqual(TEXT("respawned invincible"), Victim->GetFighterState(), EUWFighterState::Invincible);
	TestTrue(TEXT("at respawn point"), VictimChar->GetActorLocation().Equals(Zone->DefaultRespawnOffset, 1.0));
	TestEqual(TEXT("percent reset"), Victim->GetPercent(), 0.f, 1e-6f);

	const FUWHitResult Ignored = Victim->ApplyHit(AttackerChar, BasicHitbox(10, 45, 30, 100), FVector2D::ZeroVector);
	TestTrue(TEXT("invincible ignores hits"), Ignored.bIgnored);
	TestEqual(TEXT("no percent while invincible"), Victim->GetPercent(), 0.f, 1e-6f);

	Victim->AdvanceFrames(FUWFighterMath::SecondsToFrames(Rules->Rules.RespawnInvincibilitySeconds));
	TestEqual(TEXT("invincibility over"), Victim->GetFighterState(), EUWFighterState::Idle);
	TestTrue(TEXT("hittable again"), Victim->ApplyHit(AttackerChar, BasicHitbox(10, 45, 30, 100), FVector2D::ZeroVector).bHit);

	// Last stock: elimination ends the match and the attacker wins.
	VictimChar->SetActorLocation(FVector(0, 0, -50000));
	TestEqual(TEXT("second KO"), Zone->EvaluateFighters(), 1);
	TestEqual(TEXT("no stocks"), Victim->GetStocks(), 0);
	TestTrue(TEXT("eliminated"), Victim->IsEliminated());
	TestFalse(TEXT("match over"), Match->IsMatchActive());
	TestEqual(TEXT("winner"), Match->GetWinner(), static_cast<AActor*>(AttackerChar));
	Victim->AdvanceFrames(600);
	TestEqual(TEXT("eliminated fighter never respawns"), Victim->GetFighterState(), EUWFighterState::KO);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWFighterTimeMatchTest, "UWMechanics.Fighter.World.TimeMatch", UWFighterWorldTest::Flags)
bool FUWFighterTimeMatchTest::RunTest(const FString& Parameters)
{
	FTestWorld TW;
	UUWFighterRuleset* Rules = MeleeRuleset();
	ACharacter* AttackerChar = nullptr;
	UUWFighterComponent* Attacker = TW.SpawnFighter(FVector(-200, 0, 0), Rules, true, &AttackerChar);
	UUWFighterComponent* Victim = TW.SpawnFighter(FVector(200, 0, 0), Rules);
	UUWFighterMatchSubsystem* Match = TW.Match();

	TestTrue(TEXT("time match starts"), Match->StartMatch(0, 10.f));
	TestEqual(TEXT("time mode"), Match->GetMatchMode(), EUWFighterMatchMode::Time);
	TestEqual(TEXT("infinite stocks"), Victim->GetStocks(), static_cast<int32>(INDEX_NONE));

	Victim->ApplyHit(AttackerChar, BasicHitbox(10, 45, 30, 100), FVector2D::ZeroVector);
	Victim->KnockOut(nullptr);
	TestEqual(TEXT("stocks stay infinite"), Victim->GetStocks(), static_cast<int32>(INDEX_NONE));
	TestEqual(TEXT("victim score -1"), UUWFighterMatchSubsystem::GetScore(Victim), -1);
	TestEqual(TEXT("attacker score +1"), UUWFighterMatchSubsystem::GetScore(Attacker), 1);

	Match->AdvanceMatchTime(9.f);
	TestTrue(TEXT("running at 9 s"), Match->IsMatchActive());
	Match->AdvanceMatchTime(1.5f);
	TestFalse(TEXT("over at 10 s"), Match->IsMatchActive());
	TestEqual(TEXT("best score wins"), Match->GetWinner(), static_cast<AActor*>(AttackerChar));

	// Negative control: an even score is a draw.
	TestTrue(TEXT("rematch"), Match->StartMatch(0, 5.f));
	Match->AdvanceMatchTime(6.f);
	TestNull(TEXT("draw has no winner"), Match->GetWinner());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWFighterLuaTest, "UWMechanics.Fighter.Lua.Surface", UWFighterWorldTest::Flags)
bool FUWFighterLuaTest::RunTest(const FString& Parameters)
{
	FTestWorld TW;
	UUWFighterRuleset* Rules = MeleeRuleset();
	ACharacter* AttackerChar = nullptr;
	ACharacter* VictimChar = nullptr;
	TW.SpawnFighter(FVector(-200, 0, 0), Rules, true, &AttackerChar);
	UUWFighterComponent* Victim = TW.SpawnFighter(FVector(200, 0, 0), Rules, true, &VictimChar);

	IUWLuaExtension* Ext = nullptr;
	for (IUWLuaExtension* Candidate : FUWLuaExtensionRegistry::Get())
	{
		if (Candidate->GetTableName() == TEXT("fighter"))
		{
			Ext = Candidate;
		}
	}
	if (!TestNotNull(TEXT("uw.fighter registered"), Ext))
	{
		return false;
	}
	TestTrue(TEXT("api reference mentions hit"), FString::Join(Ext->GetApiReferenceLines(), TEXT("\n")).Contains(TEXT("uw.fighter.hit(")));

	FString Out;
	TestTrue(TEXT("start_match"), Ext->CallFunction(TEXT("start_match"), { TEXT("3"), TEXT("0") }, Out));
	TestEqual(TEXT("two participants"), Out, FString(TEXT("2")));

	TestTrue(TEXT("get_stocks"), Ext->CallFunction(TEXT("get_stocks"), { VictimChar->GetName() }, Out));
	TestEqual(TEXT("3 stocks"), Out, FString(TEXT("3")));

	TestTrue(TEXT("hit"), Ext->CallFunction(TEXT("hit"), { AttackerChar->GetName(), VictimChar->GetName(), TEXT("10"), TEXT("45"), TEXT("30"), TEXT("100") }, Out));
	TestTrue(TEXT("hit json reports knockback"), Out.Contains(TEXT("\"knockback\":56.400")));
	TestEqual(TEXT("percent applied"), Victim->GetPercent(), 10.f, 1e-4f);

	TestTrue(TEXT("get_state"), Ext->CallFunction(TEXT("get_state"), { VictimChar->GetName() }, Out));
	TestEqual(TEXT("in hitlag"), Out, FString(TEXT("hitlag")));

	TestTrue(TEXT("set_percent"), Ext->CallFunction(TEXT("set_percent"), { VictimChar->GetName(), TEXT("120") }, Out));
	TestTrue(TEXT("get_percent"), Ext->CallFunction(TEXT("get_percent"), { VictimChar->GetName() }, Out));
	TestEqual(TEXT("120 percent"), FCString::Atof(*Out), 120.f, 1e-3f);

	// Negative controls: bad actor, bad number, unknown function.
	TestFalse(TEXT("unknown actor fails"), Ext->CallFunction(TEXT("get_percent"), { TEXT("NoSuchActor") }, Out));
	TestTrue(TEXT("error names the actor"), Out.Contains(TEXT("NoSuchActor")));
	TestFalse(TEXT("non-numeric damage fails"), Ext->CallFunction(TEXT("hit"), { AttackerChar->GetName(), VictimChar->GetName(), TEXT("lots"), TEXT("45"), TEXT("30"), TEXT("100") }, Out));
	TestFalse(TEXT("unknown function fails"), Ext->CallFunction(TEXT("explode"), { VictimChar->GetName() }, Out));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
