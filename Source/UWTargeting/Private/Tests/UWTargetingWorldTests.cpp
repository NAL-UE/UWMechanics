// Copyright NALWorlds Team. All Rights Reserved.
//
// World tests: real actors with UUWTargetableComponent / UUWLockOnComponent in a headless game
// world. Test worlds never tick, so the lock-on is stepped with UpdateLockOn(dt).

#include "UWLockOnComponent.h"
#include "UWTargetableComponent.h"
#include "UWTargetingLuaExtension.h"
#include "UWTargetingSubsystem.h"
#include "UWTargetingTags.h"
#include "UWTargetingTestListener.h"

#include "Components/BoxComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UWTargetingWorldTest
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter;

	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_TestEnemy, "UW.Targeting.Test.Enemy");

	/** A headless game world with a world context, actors initialised for play, BeginPlay dispatched. */
	struct FTestWorld
	{
		UWorld* World = nullptr;

		FTestWorld()
		{
			World = UWorld::CreateWorld(EWorldType::Game, false);
			if (World && GEngine)
			{
				FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
				Context.SetCurrentWorld(World);
				World->InitializeActorsForPlay(FURL());
				World->BeginPlay();
			}
		}

		~FTestWorld()
		{
			if (World)
			{
				if (GEngine)
				{
					GEngine->DestroyWorldContext(World);
				}
				World->DestroyWorld(false);
			}
		}

		/** A plain actor with a scene root at Location facing Rotation. */
		AActor* SpawnActorAt(const TCHAR* Name, const FVector& Location, const FRotator& Rotation = FRotator(0.0, 0.0, 0.0)) const
		{
			FActorSpawnParameters Params;
			Params.Name = MakeUniqueObjectName(World->PersistentLevel, AActor::StaticClass(), FName(Name));
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			AActor* Actor = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
			if (!Actor)
			{
				return nullptr;
			}
			USceneComponent* Root = NewObject<USceneComponent>(Actor, TEXT("Root"));
			Actor->SetRootComponent(Root);
			Root->RegisterComponent();
			Actor->SetActorLocationAndRotation(Location, Rotation);
			return Actor;
		}

		static void BeginPlayIfNeeded(AActor* Actor)
		{
			if (Actor && !Actor->HasActorBegunPlay())
			{
				Actor->DispatchBeginPlay();
			}
		}

		UUWTargetableComponent* SpawnTarget(const TCHAR* Name, const FVector& Location, int32 MaxLockers = 0, float Priority = 0.5f) const
		{
			AActor* Actor = SpawnActorAt(Name, Location);
			if (!Actor)
			{
				return nullptr;
			}
			UUWTargetableComponent* Targetable = NewObject<UUWTargetableComponent>(Actor, TEXT("Targetable"));
			Targetable->MaxLockers = MaxLockers;
			Targetable->Priority = Priority;
			Targetable->RegisterComponent();
			BeginPlayIfNeeded(Actor);
			return Targetable;
		}

		UUWLockOnComponent* SpawnLocker(const TCHAR* Name, const FVector& Location, const FRotator& Rotation = FRotator(0.0, 0.0, 0.0)) const
		{
			AActor* Actor = SpawnActorAt(Name, Location, Rotation);
			if (!Actor)
			{
				return nullptr;
			}
			UUWLockOnComponent* LockOn = NewObject<UUWLockOnComponent>(Actor, TEXT("LockOn"));
			LockOn->RegisterComponent();
			BeginPlayIfNeeded(Actor);
			return LockOn;
		}

		/** A blocking box (Visibility blocked) centred at Location. */
		UBoxComponent* SpawnBlocker(const FVector& Location, const FVector& Extent) const
		{
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			AActor* Actor = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
			if (!Actor)
			{
				return nullptr;
			}
			UBoxComponent* Box = NewObject<UBoxComponent>(Actor, TEXT("Blocker"));
			Box->SetBoxExtent(Extent, false);
			Box->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
			Box->SetMobility(EComponentMobility::Movable);
			Actor->SetRootComponent(Box);
			Box->RegisterComponent();
			Actor->SetActorLocation(Location);
			BeginPlayIfNeeded(Actor);
			return Box;
		}

		/** True when a Visibility trace From -> To hits something (verifies the test world's physics answers queries). */
		bool TraceBlocked(const FVector& From, const FVector& To) const
		{
			FHitResult Hit;
			return World->LineTraceSingleByChannel(Hit, From, To, ECC_Visibility, FCollisionQueryParams(SCENE_QUERY_STAT(UWTargetingTest), false));
		}
	};
}

using namespace UWTargetingWorldTest;

// ─────────────────────────────── Registry ───────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWTargetingWorldRegistryTest, "UWMechanics.Targeting.World.Registry", UWTargetingWorldTest::Flags)
bool FUWTargetingWorldRegistryTest::RunTest(const FString& Parameters)
{
	FTestWorld Test;
	if (!TestNotNull(TEXT("world"), Test.World))
	{
		return false;
	}
	UUWTargetingSubsystem* Subsystem = Test.World->GetSubsystem<UUWTargetingSubsystem>();
	if (!TestNotNull(TEXT("targeting subsystem exists in a game world"), Subsystem))
	{
		return false;
	}
	TestEqual(TEXT("starts empty"), Subsystem->GetNumRegistered(), 0);

	UUWTargetableComponent* A = Test.SpawnTarget(TEXT("UWTgtReg_A"), FVector(500.0, 0.0, 0.0));
	UUWTargetableComponent* B = Test.SpawnTarget(TEXT("UWTgtReg_B"), FVector(900.0, 0.0, 0.0));
	if (!TestNotNull(TEXT("A"), A) || !TestNotNull(TEXT("B"), B))
	{
		return false;
	}
	TestEqual(TEXT("both registered on BeginPlay"), Subsystem->GetNumRegistered(), 2);
	TestTrue(TEXT("A registered"), Subsystem->IsRegistered(A));
	TestTrue(TEXT("owner carries the targetable actor tag"), A->GetOwner()->ActorHasTag(UUWTargetableComponent::TargetableActorTag));
	TestTrue(TEXT("target tags contain UW.Targeting.Targetable"), A->GetTargetTags().HasTagExact(UWTargetingTags::Targetable));
	TestEqual(TEXT("no points configured -> one implicit point"), A->GetNumTargetPoints(), 1);
	TestTrue(TEXT("implicit point is the root location"), A->GetTargetPointLocation(0).Equals(FVector(500.0, 0.0, 0.0), 0.01));

	// Explicit points with offsets.
	A->TargetPoints = { FUWTargetPoint(), FUWTargetPoint() };
	A->TargetPoints[1].Offset = FVector(0.0, 0.0, 80.0);
	TestEqual(TEXT("two configured points"), A->GetNumTargetPoints(), 2);
	TestTrue(TEXT("offset point"), A->GetTargetPointLocation(1).Equals(FVector(500.0, 0.0, 80.0), 0.01));

	B->GetOwner()->Destroy();
	TestEqual(TEXT("destroyed targetable unregisters"), Subsystem->GetNumRegistered(), 1);
	TestFalse(TEXT("B gone"), Subsystem->GetTargetables().Contains(B));
	return true;
}

// ─────────────────────────────── Acquire / switch / break ───────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWTargetingWorldAcquireSwitchBreakTest, "UWMechanics.Targeting.World.AcquireSwitchBreak", UWTargetingWorldTest::Flags)
bool FUWTargetingWorldAcquireSwitchBreakTest::RunTest(const FString& Parameters)
{
	FTestWorld Test;
	if (!TestNotNull(TEXT("world"), Test.World))
	{
		return false;
	}

	UUWTargetableComponent* Center = Test.SpawnTarget(TEXT("UWTgt_Center"), FVector(1000.0, 0.0, 0.0));
	UUWTargetableComponent* Right = Test.SpawnTarget(TEXT("UWTgt_Right"), FVector(1000.0, 400.0, 0.0));
	UUWTargetableComponent* Left = Test.SpawnTarget(TEXT("UWTgt_Left"), FVector(1000.0, -400.0, 0.0));
	UUWLockOnComponent* LockOn = Test.SpawnLocker(TEXT("UWTgt_Player"), FVector::ZeroVector);
	if (!TestNotNull(TEXT("center"), Center) || !TestNotNull(TEXT("right"), Right) || !TestNotNull(TEXT("left"), Left) || !TestNotNull(TEXT("lock-on"), LockOn))
	{
		return false;
	}

	UUWTargetingTestListener* Listener = NewObject<UUWTargetingTestListener>();
	Listener->AddToRoot();
	ON_SCOPE_EXIT { Listener->RemoveFromRoot(); };
	Listener->Bind(LockOn);
	Listener->BindTargetable(Center);

	TestTrue(TEXT("standalone owner has local control"), LockOn->HasLocalControl());
	TestFalse(TEXT("starts unlocked"), LockOn->IsLocked());

	// Acquire: dead-ahead target wins.
	if (!TestTrue(TEXT("ToggleLock acquires"), LockOn->ToggleLock()))
	{
		return false;
	}
	TestEqual(TEXT("acquires the centre target"), LockOn->GetTargetComponent(), Center);
	TestEqual(TEXT("OnTargetLocked fired once"), Listener->LockedCount, 1);
	TestEqual(TEXT("...with the centre actor"), Listener->LastLocked.Get(), Center->GetOwner());
	TestEqual(TEXT("targetable OnLocked fired"), Listener->TargetableLockedCount, 1);
	TestEqual(TEXT("centre counts one locker"), Center->GetLockerCount(), 1);
	TestTrue(TEXT("lock state tag"), LockOn->GetLockStateTags().HasTagExact(UWTargetingTags::State_Locked));
	TestTrue(TEXT("targeted state tag on the target"), Center->GetTargetTags().HasTagExact(UWTargetingTags::State_Targeted));

	// Switch right, then nothing further right, then back left twice.
	TestTrue(TEXT("SwitchRight"), LockOn->SwitchRight());
	TestEqual(TEXT("now on the right target"), LockOn->GetTargetComponent(), Right);
	TestEqual(TEXT("OnTargetSwitched fired"), Listener->SwitchedCount, 1);
	TestEqual(TEXT("...from centre"), Listener->LastSwitchedFrom.Get(), Center->GetOwner());
	TestEqual(TEXT("...to right"), Listener->LastSwitchedTo.Get(), Right->GetOwner());
	TestEqual(TEXT("centre released"), Center->GetLockerCount(), 0);
	TestEqual(TEXT("centre told it was switched away (reason None)"), Listener->LastTargetableUnlockReason, EUWTargetUnlockReason::None);
	TestEqual(TEXT("switching is not an unlock"), Listener->UnlockedCount, 0);

	TestFalse(TEXT("negative control: nothing right of the rightmost"), LockOn->SwitchRight());
	TestEqual(TEXT("still on the right target"), LockOn->GetTargetComponent(), Right);

	TestTrue(TEXT("SwitchLeft"), LockOn->SwitchLeft());
	TestEqual(TEXT("back to centre"), LockOn->GetTargetComponent(), Center);
	TestTrue(TEXT("SwitchLeft again"), LockOn->SwitchLeft());
	TestEqual(TEXT("left target"), LockOn->GetTargetComponent(), Left);

	// Analog flick through the input gate: 0.1s of full right deflection crosses the 0.08 threshold.
	LockOn->AddSwitchInput(FVector2D(1.0, 0.0));
	LockOn->UpdateLockOn(0.05f);
	TestEqual(TEXT("half a flick does not switch"), LockOn->GetTargetComponent(), Left);
	LockOn->AddSwitchInput(FVector2D(1.0, 0.0));
	LockOn->UpdateLockOn(0.05f);
	TestEqual(TEXT("a full flick switches right"), LockOn->GetTargetComponent(), Center);

	// Hold while in range: nothing breaks.
	LockOn->UpdateLockOn(0.1f);
	TestTrue(TEXT("held in range"), LockOn->IsLocked());

	// Break on distance: 2000 * 1.1 hysteresis = 2200 allowed.
	Center->GetOwner()->SetActorLocation(FVector(2100.0, 0.0, 0.0));
	LockOn->UpdateLockOn(0.1f);
	TestTrue(TEXT("hysteresis keeps a target at 2100"), LockOn->IsLocked());
	Center->GetOwner()->SetActorLocation(FVector(3000.0, 0.0, 0.0));
	LockOn->UpdateLockOn(0.1f);
	TestFalse(TEXT("breaks beyond 2200"), LockOn->IsLocked());
	TestEqual(TEXT("reason OutOfRange"), LockOn->GetLastUnlockReason(), EUWTargetUnlockReason::OutOfRange);
	TestEqual(TEXT("OnTargetUnlocked reason"), Listener->LastUnlockReason, EUWTargetUnlockReason::OutOfRange);
	TestEqual(TEXT("...with the centre actor"), Listener->LastUnlocked.Get(), Center->GetOwner());
	TestEqual(TEXT("targetable told OutOfRange"), Listener->LastTargetableUnlockReason, EUWTargetUnlockReason::OutOfRange);
	TestEqual(TEXT("centre released"), Center->GetLockerCount(), 0);
	TestNull(TEXT("no target"), LockOn->GetTargetActor());

	// ToggleLock again picks the next best (centre is now out of range); toggling again unlocks.
	TestTrue(TEXT("re-acquire"), LockOn->ToggleLock());
	TestTrue(TEXT("re-acquired a side target"), LockOn->GetTargetComponent() == Left || LockOn->GetTargetComponent() == Right);
	TestFalse(TEXT("toggle releases"), LockOn->ToggleLock());
	TestEqual(TEXT("manual reason"), LockOn->GetLastUnlockReason(), EUWTargetUnlockReason::Manual);

	// Auto-lock-next chains to the next target when the held one is lost.
	LockOn->bAutoLockNextOnTargetLost = true;
	TestTrue(TEXT("LockOnto right"), LockOn->LockOnto(Right->GetOwner()));
	Right->GetOwner()->SetActorLocation(FVector(4000.0, 400.0, 0.0));
	LockOn->UpdateLockOn(0.1f);
	TestEqual(TEXT("auto-locked the left target after losing the right"), LockOn->GetTargetComponent(), Left);

	// Lock disabled: releases and refuses.
	LockOn->SetLockEnabled(false);
	TestFalse(TEXT("disabling releases"), LockOn->IsLocked());
	TestEqual(TEXT("reason LockDisabled"), LockOn->GetLastUnlockReason(), EUWTargetUnlockReason::LockDisabled);
	TestFalse(TEXT("disabled lock-on refuses"), LockOn->TryLockBest());
	LockOn->SetLockEnabled(true);
	TestTrue(TEXT("re-enabled lock-on acquires"), LockOn->TryLockBest());
	return true;
}

// ─────────────────────────────── Line of sight ───────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWTargetingWorldLineOfSightTest, "UWMechanics.Targeting.World.LineOfSight", UWTargetingWorldTest::Flags)
bool FUWTargetingWorldLineOfSightTest::RunTest(const FString& Parameters)
{
	FTestWorld Test;
	if (!TestNotNull(TEXT("world"), Test.World))
	{
		return false;
	}

	UUWTargetableComponent* Hidden = Test.SpawnTarget(TEXT("UWTgtLos_Hidden"), FVector(1000.0, 0.0, 0.0));
	UUWTargetableComponent* Visible = Test.SpawnTarget(TEXT("UWTgtLos_Visible"), FVector(1000.0, 500.0, 0.0));
	UUWLockOnComponent* LockOn = Test.SpawnLocker(TEXT("UWTgtLos_Player"), FVector::ZeroVector);
	if (!TestNotNull(TEXT("hidden"), Hidden) || !TestNotNull(TEXT("visible"), Visible) || !TestNotNull(TEXT("lock-on"), LockOn))
	{
		return false;
	}
	LockOn->LostSightTimeout = 0.5f;

	// Lock the centre target while nothing is in the way.
	TestTrue(TEXT("acquires the unobstructed best"), LockOn->TryLockBest());
	TestEqual(TEXT("centre target"), LockOn->GetTargetComponent(), Hidden);
	LockOn->UpdateLockOn(0.2f);
	TestEqual(TEXT("visible: no lost time"), LockOn->GetLostSightTime(), 0.f);

	// A wall between the player and the centre target only (the side target stays visible).
	UBoxComponent* Wall = Test.SpawnBlocker(FVector(500.0, 0.0, 0.0), FVector(20.0, 100.0, 200.0));
	if (!TestNotNull(TEXT("wall"), Wall))
	{
		return false;
	}
	if (!TestTrue(TEXT("precondition: the test world answers traces against the wall"), Test.TraceBlocked(FVector::ZeroVector, FVector(1000.0, 0.0, 0.0))))
	{
		return false;
	}
	TestFalse(TEXT("precondition: the side target is not behind the wall"), Test.TraceBlocked(FVector::ZeroVector, FVector(1000.0, 500.0, 0.0)));

	LockOn->UpdateLockOn(0.2f);
	TestTrue(TEXT("0.2s hidden: still locked"), LockOn->IsLocked());
	TestEqual(TEXT("lost time accumulates"), LockOn->GetLostSightTime(), 0.2f, 1e-4f);

	// Negative control: the wall goes away before the timeout -> the accumulator resets.
	Wall->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	TestFalse(TEXT("precondition: wall no longer blocks"), Test.TraceBlocked(FVector::ZeroVector, FVector(1000.0, 0.0, 0.0)));
	LockOn->UpdateLockOn(0.2f);
	TestTrue(TEXT("seen again: still locked"), LockOn->IsLocked());
	TestEqual(TEXT("accumulator reset on regained sight"), LockOn->GetLostSightTime(), 0.f);

	// Wall back: 0.2 + 0.2 holds, the third step reaches 0.6 >= 0.5 and breaks.
	Wall->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	LockOn->UpdateLockOn(0.2f);
	LockOn->UpdateLockOn(0.2f);
	TestTrue(TEXT("0.4s hidden: still locked"), LockOn->IsLocked());
	LockOn->UpdateLockOn(0.2f);
	TestFalse(TEXT("0.6s hidden: lock broken"), LockOn->IsLocked());
	TestEqual(TEXT("reason LineOfSightLost"), LockOn->GetLastUnlockReason(), EUWTargetUnlockReason::LineOfSightLost);

	// Acquisition skips the hidden (better-scoring) target in favour of the visible one.
	TestTrue(TEXT("acquires something visible"), LockOn->TryLockBest());
	TestEqual(TEXT("the visible side target, not the hidden centre"), LockOn->GetTargetComponent(), Visible);
	LockOn->Unlock();

	// Scripted locks ignore sight (LockOnto checks range, not LOS) ...
	TestTrue(TEXT("LockOnto ignores sight"), LockOn->LockOnto(Hidden->GetOwner()));
	// ... and with sight not required the lock is held behind the wall indefinitely.
	LockOn->Scoring.bRequireLineOfSight = false;
	for (int32 Step = 0; Step < 10; ++Step)
	{
		LockOn->UpdateLockOn(0.2f);
	}
	TestTrue(TEXT("no LOS requirement: held behind the wall"), LockOn->IsLocked());

	// Soft target respects the wall unless asked not to.
	LockOn->Scoring.bRequireLineOfSight = true;
	TestEqual(TEXT("soft target with LOS skips the hidden one"), LockOn->FindSoftTarget(45.f, 1500.f, true), Visible->GetOwner());
	TestEqual(TEXT("soft target without LOS takes the centre"), LockOn->FindSoftTarget(45.f, 1500.f, false), Hidden->GetOwner());
	return true;
}

// ─────────────────────────────── Capacity ───────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWTargetingWorldCapacityTest, "UWMechanics.Targeting.World.Capacity", UWTargetingWorldTest::Flags)
bool FUWTargetingWorldCapacityTest::RunTest(const FString& Parameters)
{
	FTestWorld Test;
	if (!TestNotNull(TEXT("world"), Test.World))
	{
		return false;
	}

	UUWTargetableComponent* Duelist = Test.SpawnTarget(TEXT("UWTgtCap_Duelist"), FVector(1000.0, 0.0, 0.0), /*MaxLockers*/ 1);
	UUWTargetableComponent* Spare = Test.SpawnTarget(TEXT("UWTgtCap_Spare"), FVector(1000.0, 600.0, 0.0));
	UUWLockOnComponent* First = Test.SpawnLocker(TEXT("UWTgtCap_P1"), FVector::ZeroVector);
	UUWLockOnComponent* Second = Test.SpawnLocker(TEXT("UWTgtCap_P2"), FVector(0.0, 50.0, 0.0));
	if (!TestNotNull(TEXT("duelist"), Duelist) || !TestNotNull(TEXT("spare"), Spare) || !TestNotNull(TEXT("p1"), First) || !TestNotNull(TEXT("p2"), Second))
	{
		return false;
	}

	TestTrue(TEXT("first locks the duelist"), First->LockOnto(Duelist->GetOwner()));
	TestEqual(TEXT("duelist full"), Duelist->GetLockerCount(), 1);
	TestTrue(TEXT("the holder itself still has capacity (re-lock is not blocked by itself)"), Duelist->HasCapacityFor(First));
	TestFalse(TEXT("no capacity for a second locker"), Duelist->HasCapacityFor(Second));

	TestEqual(TEXT("second is refused with AtCapacity"), Second->CanLockOnto(Duelist->GetOwner()), EUWTargetRejectReason::AtCapacity);
	TestFalse(TEXT("LockOnto refused"), Second->LockOnto(Duelist->GetOwner()));
	TestTrue(TEXT("TryLockBest falls back to a target with capacity"), Second->TryLockBest());
	TestEqual(TEXT("...the spare"), Second->GetTargetComponent(), Spare);
	TestFalse(TEXT("switching onto a full target is refused"), Second->SwitchLeft());
	TestEqual(TEXT("still on the spare"), Second->GetTargetComponent(), Spare);
	TestEqual(TEXT("duelist still has exactly one locker"), Duelist->GetLockerCount(), 1);

	// Unlimited capacity (0) accepts both.
	TestTrue(TEXT("first switches to the spare"), First->LockOnto(Spare->GetOwner()));
	TestEqual(TEXT("unlimited spare holds two lockers"), Spare->GetLockerCount(), 2);
	TestEqual(TEXT("duelist freed"), Duelist->GetLockerCount(), 0);

	// Once freed, the second can take the duelist.
	TestEqual(TEXT("freed duelist accepts the second"), Second->CanLockOnto(Duelist->GetOwner()), EUWTargetRejectReason::None);
	TestTrue(TEXT("second locks the duelist"), Second->LockOnto(Duelist->GetOwner()));
	TestEqual(TEXT("now the first is refused"), First->CanLockOnto(Duelist->GetOwner()), EUWTargetRejectReason::AtCapacity);
	return true;
}

// ─────────────────────────────── Disable / destroy / filter / self ───────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWTargetingWorldInvalidationTest, "UWMechanics.Targeting.World.InvalidationAndFilter", UWTargetingWorldTest::Flags)
bool FUWTargetingWorldInvalidationTest::RunTest(const FString& Parameters)
{
	if (!TestTrue(TEXT("test tag registered"), FGameplayTag(TAG_TestEnemy).IsValid()))
	{
		return false;
	}

	FTestWorld Test;
	if (!TestNotNull(TEXT("world"), Test.World))
	{
		return false;
	}

	UUWTargetableComponent* Enemy = Test.SpawnTarget(TEXT("UWTgtInv_Enemy"), FVector(800.0, 0.0, 0.0));
	UUWTargetableComponent* Friend = Test.SpawnTarget(TEXT("UWTgtInv_Friend"), FVector(600.0, 0.0, 0.0));
	UUWLockOnComponent* LockOn = Test.SpawnLocker(TEXT("UWTgtInv_Player"), FVector::ZeroVector);
	if (!TestNotNull(TEXT("enemy"), Enemy) || !TestNotNull(TEXT("friend"), Friend) || !TestNotNull(TEXT("lock-on"), LockOn))
	{
		return false;
	}
	Enemy->TargetTags.AddTag(TAG_TestEnemy);

	// Control: without a filter the nearer friend wins.
	TestTrue(TEXT("unfiltered acquire"), LockOn->TryLockBest());
	TestEqual(TEXT("unfiltered: the nearer friend"), LockOn->GetTargetComponent(), Friend);
	LockOn->Unlock();

	// Filter on the enemy tag.
	FGameplayTagContainer Required;
	Required.AddTag(TAG_TestEnemy);
	LockOn->TargetFilter = FGameplayTagQuery::MakeQuery_MatchAnyTags(Required);
	TestTrue(TEXT("filtered acquire"), LockOn->TryLockBest());
	TestEqual(TEXT("filtered: the enemy"), LockOn->GetTargetComponent(), Enemy);
	TestEqual(TEXT("friend is filtered out"), LockOn->CanLockOnto(Friend->GetOwner()), EUWTargetRejectReason::FilteredOut);
	TestEqual(TEXT("self is refused"), LockOn->CanLockOnto(LockOn->GetOwner()), EUWTargetRejectReason::Self);
	TestEqual(TEXT("an actor without a targetable is refused"), LockOn->CanLockOnto(Test.SpawnActorAt(TEXT("UWTgtInv_Prop"), FVector(300.0, 0.0, 0.0))), EUWTargetRejectReason::Disabled);
	TestEqual(TEXT("null is refused"), LockOn->CanLockOnto(nullptr), EUWTargetRejectReason::Disabled);

	// Disabling the held target releases it at once (event, not polling).
	Enemy->SetTargetable(false);
	TestFalse(TEXT("disabled target releases the lock"), LockOn->IsLocked());
	TestEqual(TEXT("reason TargetDisabled"), LockOn->GetLastUnlockReason(), EUWTargetUnlockReason::TargetDisabled);
	TestEqual(TEXT("disabled target is refused"), LockOn->CanLockOnto(Enemy->GetOwner()), EUWTargetRejectReason::Disabled);
	TestFalse(TEXT("nothing else passes the filter"), LockOn->TryLockBest());

	// Re-enable, lock, destroy: TargetDestroyed.
	Enemy->SetTargetable(true);
	TestTrue(TEXT("re-enabled enemy can be locked"), LockOn->TryLockBest());
	Enemy->GetOwner()->Destroy();
	TestFalse(TEXT("destroyed target releases the lock"), LockOn->IsLocked());
	TestEqual(TEXT("reason TargetDestroyed"), LockOn->GetLastUnlockReason(), EUWTargetUnlockReason::TargetDestroyed);
	LockOn->UpdateLockOn(0.1f);
	TestFalse(TEXT("update after destruction stays unlocked"), LockOn->IsLocked());

	// Out-of-range scripted lock.
	LockOn->TargetFilter = FGameplayTagQuery();
	UUWTargetableComponent* Far = Test.SpawnTarget(TEXT("UWTgtInv_Far"), FVector(5000.0, 0.0, 0.0));
	TestEqual(TEXT("far target refused OutOfRange"), LockOn->CanLockOnto(Far->GetOwner()), EUWTargetRejectReason::OutOfRange);
	Far->MaxLockDistanceOverride = 6000.f;
	TestEqual(TEXT("per-target override admits it"), LockOn->CanLockOnto(Far->GetOwner()), EUWTargetRejectReason::None);
	return true;
}

// ─────────────────────────────── Soft target ───────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWTargetingWorldSoftTargetTest, "UWMechanics.Targeting.World.SoftTarget", UWTargetingWorldTest::Flags)
bool FUWTargetingWorldSoftTargetTest::RunTest(const FString& Parameters)
{
	FTestWorld Test;
	if (!TestNotNull(TEXT("world"), Test.World))
	{
		return false;
	}

	UUWTargetableComponent* Ahead = Test.SpawnTarget(TEXT("UWTgtSoft_Ahead"), FVector(1000.0, 0.0, 0.0), /*MaxLockers*/ 1);
	UUWTargetableComponent* Side = Test.SpawnTarget(TEXT("UWTgtSoft_Side"), FVector(1000.0, 400.0, 0.0));
	UUWLockOnComponent* LockOn = Test.SpawnLocker(TEXT("UWTgtSoft_Player"), FVector::ZeroVector);
	UUWLockOnComponent* Other = Test.SpawnLocker(TEXT("UWTgtSoft_Other"), FVector(0.0, -100.0, 0.0));
	if (!TestNotNull(TEXT("ahead"), Ahead) || !TestNotNull(TEXT("side"), Side) || !TestNotNull(TEXT("lock-on"), LockOn) || !TestNotNull(TEXT("other"), Other))
	{
		return false;
	}

	TestEqual(TEXT("10 deg cone: the target dead ahead"), LockOn->FindSoftTarget(10.f, 1500.f), Ahead->GetOwner());
	TestFalse(TEXT("soft targeting does not lock"), LockOn->IsLocked());
	TestEqual(TEXT("...nor occupy the target"), Ahead->GetLockerCount(), 0);

	// Capacity is ignored by soft targeting: someone else holding the duelist does not hide it.
	TestTrue(TEXT("other locks the single-capacity target"), Other->LockOnto(Ahead->GetOwner()));
	TestEqual(TEXT("soft target ignores capacity"), LockOn->FindSoftTarget(10.f, 1500.f), Ahead->GetOwner());

	// Turn the player 22 deg right: now only the side target is inside a 10 deg cone.
	LockOn->GetOwner()->SetActorRotation(FRotator(0.0, 22.0, 0.0));
	TestEqual(TEXT("turned: the side target"), LockOn->FindSoftTarget(10.f, 1500.f), Side->GetOwner());

	AActor* Target = nullptr;
	FVector Point;
	TestTrue(TEXT("FindSoftTargetPoint succeeds"), LockOn->FindSoftTargetPoint(10.f, 1500.f, true, Target, Point));
	TestTrue(TEXT("...with the side point"), Point.Equals(FVector(1000.0, 400.0, 0.0), 0.01));

	// Negative controls: range too short, cone too narrow, degenerate input.
	TestNull(TEXT("range 500 finds nothing"), LockOn->FindSoftTarget(10.f, 500.f));
	LockOn->GetOwner()->SetActorRotation(FRotator(0.0, 11.0, 0.0)); // both ~11 deg off-axis
	TestNull(TEXT("5 deg cone between the two finds nothing"), LockOn->FindSoftTarget(5.f, 1500.f));
	TestNull(TEXT("zero cone"), LockOn->FindSoftTarget(0.f, 1500.f));
	TestNull(TEXT("zero range"), LockOn->FindSoftTarget(10.f, 0.f));

	// Per-target lock distance does not limit soft targeting; the caller's range does.
	Side->MaxLockDistanceOverride = 100.f;
	LockOn->GetOwner()->SetActorRotation(FRotator(0.0, 22.0, 0.0));
	TestEqual(TEXT("soft range overrides the per-target lock distance"), LockOn->FindSoftTarget(10.f, 1500.f), Side->GetOwner());
	return true;
}

// ─────────────────────────────── Strafe mode on a character ───────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWTargetingWorldStrafeTest, "UWMechanics.Targeting.World.StrafeRestore", UWTargetingWorldTest::Flags)
bool FUWTargetingWorldStrafeTest::RunTest(const FString& Parameters)
{
	FTestWorld Test;
	if (!TestNotNull(TEXT("world"), Test.World))
	{
		return false;
	}

	UUWTargetableComponent* Target = Test.SpawnTarget(TEXT("UWTgtStrafe_Target"), FVector(1000.0, 0.0, 0.0));
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ACharacter* Character = Test.World->SpawnActor<ACharacter>(ACharacter::StaticClass(), FTransform(FVector(0.0, 0.0, 0.0)), Params);
	if (!TestNotNull(TEXT("target"), Target) || !TestNotNull(TEXT("character"), Character))
	{
		return false;
	}
	UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
	if (!TestNotNull(TEXT("movement"), Movement))
	{
		return false;
	}

	Movement->bOrientRotationToMovement = true;
	Movement->bUseControllerDesiredRotation = false;
	Character->bUseControllerRotationYaw = true;

	UUWLockOnComponent* LockOn = NewObject<UUWLockOnComponent>(Character, TEXT("LockOn"));
	LockOn->RegisterComponent();
	FTestWorld::BeginPlayIfNeeded(Character);

	TestEqual(TEXT("owner pawn is the character"), static_cast<APawn*>(LockOn->GetOwnerPawn()), static_cast<APawn*>(Character));
	if (!TestTrue(TEXT("character acquires"), LockOn->TryLockBest()))
	{
		return false;
	}
	TestFalse(TEXT("locked: no orient-to-movement"), Movement->bOrientRotationToMovement);
	TestTrue(TEXT("locked: faces controller desired rotation"), Movement->bUseControllerDesiredRotation);
	TestFalse(TEXT("locked: no hard controller yaw"), Character->bUseControllerRotationYaw);

	// Switching or re-locking does not re-save the strafe flags (they must not be captured as "original").
	TestTrue(TEXT("re-lock the same target is a no-op"), LockOn->LockOnto(Target->GetOwner()));

	LockOn->Unlock();
	TestTrue(TEXT("restored orient-to-movement"), Movement->bOrientRotationToMovement);
	TestFalse(TEXT("restored desired-rotation flag"), Movement->bUseControllerDesiredRotation);
	TestTrue(TEXT("restored controller yaw"), Character->bUseControllerRotationYaw);

	// Negative control: with strafing off the flags are never touched.
	LockOn->bStrafeWhileLocked = false;
	TestTrue(TEXT("locks again"), LockOn->TryLockBest());
	TestTrue(TEXT("strafe off: orient-to-movement untouched"), Movement->bOrientRotationToMovement);
	TestTrue(TEXT("strafe off: controller yaw untouched"), Character->bUseControllerRotationYaw);
	LockOn->Unlock();
	return true;
}

// ─────────────────────────────── Lua extension ───────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUWTargetingWorldLuaTest, "UWMechanics.Targeting.World.Lua", UWTargetingWorldTest::Flags)
bool FUWTargetingWorldLuaTest::RunTest(const FString& Parameters)
{
	FTestWorld Test;
	if (!TestNotNull(TEXT("world"), Test.World))
	{
		return false;
	}

	UUWTargetableComponent* Goblin = Test.SpawnTarget(TEXT("UWTgtLua_Goblin"), FVector(800.0, 0.0, 0.0));
	UUWTargetableComponent* Dragon = Test.SpawnTarget(TEXT("UWTgtLua_Dragon"), FVector(9000.0, 0.0, 0.0));
	UUWLockOnComponent* LockOn = Test.SpawnLocker(TEXT("UWTgtLua_Hero"), FVector::ZeroVector);
	if (!TestNotNull(TEXT("goblin"), Goblin) || !TestNotNull(TEXT("dragon"), Dragon) || !TestNotNull(TEXT("lock-on"), LockOn))
	{
		return false;
	}
	const FString GoblinId = Goblin->GetOwner()->GetName();
	const FString DragonId = Dragon->GetOwner()->GetName();
	const FString HeroId = LockOn->GetOwner()->GetName();

	UWorld* World = Test.World;
	const FUWTargetingLuaExtension Lua([World]() { return World; });
	TestEqual(TEXT("table name"), Lua.GetTableName(), FString(TEXT("targeting")));
	for (const TCHAR* Name : { TEXT("list_targetables"), TEXT("lock"), TEXT("unlock"), TEXT("get_target"), TEXT("set_targetable") })
	{
		TestTrue(FString::Printf(TEXT("exposes %s"), Name), Lua.GetFunctionNames().Contains(Name));
	}

	FString Out;
	TestTrue(TEXT("list_targetables"), Lua.CallFunction(TEXT("list_targetables"), {}, Out));
	TestTrue(TEXT("list contains the goblin"), Out.Contains(FString::Printf(TEXT("\"id\":\"%s\""), *GoblinId)));
	TestTrue(TEXT("list contains the dragon"), Out.Contains(DragonId));
	TestTrue(TEXT("list is a JSON array"), Out.StartsWith(TEXT("[")) && Out.EndsWith(TEXT("]")));

	// Locker resolution falls back to the only lock-on in a world without players.
	TestEqual(TEXT("default locker resolves to the hero"), FUWTargetingLuaExtension::FindLockOn(World, FString()), LockOn);
	TestEqual(TEXT("explicit locker"), FUWTargetingLuaExtension::FindLockOn(World, HeroId), LockOn);

	TestTrue(TEXT("lock goblin"), Lua.CallFunction(TEXT("lock"), { GoblinId, HeroId }, Out));
	TestEqual(TEXT("lock returns the target id"), Out, GoblinId);
	TestEqual(TEXT("component agrees"), LockOn->GetTargetComponent(), Goblin);
	TestTrue(TEXT("get_target"), Lua.CallFunction(TEXT("get_target"), {}, Out));
	TestEqual(TEXT("get_target returns the goblin"), Out, GoblinId);

	// Negative controls with readable messages.
	TestFalse(TEXT("dragon is out of range"), Lua.CallFunction(TEXT("lock"), { DragonId }, Out));
	TestTrue(TEXT("...message says so"), Out.Contains(TEXT("out of lock range")));
	TestFalse(TEXT("unknown actor"), Lua.CallFunction(TEXT("lock"), { TEXT("NoSuchActor_123") }, Out));
	TestTrue(TEXT("...message names it"), Out.Contains(TEXT("NoSuchActor_123")));
	TestFalse(TEXT("unknown locker"), Lua.CallFunction(TEXT("get_target"), { GoblinId }, Out));
	TestFalse(TEXT("set_targetable needs a bool"), Lua.CallFunction(TEXT("set_targetable"), { GoblinId, TEXT("maybe") }, Out));
	TestFalse(TEXT("soft_target needs numbers"), Lua.CallFunction(TEXT("soft_target"), { TEXT("wide"), TEXT("far") }, Out));
	TestFalse(TEXT("unknown function"), Lua.CallFunction(TEXT("explode"), {}, Out));
	TestEqual(TEXT("failed calls left the lock alone"), LockOn->GetTargetComponent(), Goblin);

	TestTrue(TEXT("soft_target"), Lua.CallFunction(TEXT("soft_target"), { TEXT("15"), TEXT("1500") }, Out));
	TestEqual(TEXT("soft_target finds the goblin"), Out, GoblinId);

	TestTrue(TEXT("set_targetable false"), Lua.CallFunction(TEXT("set_targetable"), { GoblinId, TEXT("false") }, Out));
	TestEqual(TEXT("returns the new state"), Out, FString(TEXT("false")));
	TestFalse(TEXT("disabling released the lock"), LockOn->IsLocked());
	TestTrue(TEXT("get_target when unlocked"), Lua.CallFunction(TEXT("get_target"), {}, Out));
	TestEqual(TEXT("empty when unlocked"), Out, FString());
	TestFalse(TEXT("disabled goblin cannot be locked"), Lua.CallFunction(TEXT("lock"), { GoblinId }, Out));

	TestTrue(TEXT("set_targetable true"), Lua.CallFunction(TEXT("set_targetable"), { GoblinId, TEXT("true") }, Out));
	TestTrue(TEXT("lock again"), Lua.CallFunction(TEXT("lock"), { GoblinId }, Out));
	TestTrue(TEXT("unlock"), Lua.CallFunction(TEXT("unlock"), {}, Out));
	TestFalse(TEXT("unlocked"), LockOn->IsLocked());

	// No world: every call fails cleanly.
	const FUWTargetingLuaExtension NoWorld([]() -> UWorld* { return nullptr; });
	TestFalse(TEXT("no world -> failure"), NoWorld.CallFunction(TEXT("list_targetables"), {}, Out));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
