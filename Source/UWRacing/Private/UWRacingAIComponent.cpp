// Copyright NALWorlds Team. All Rights Reserved.

#include "UWRacingAIComponent.h"

#include "Components/SplineComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Math/RandomStream.h"
#include "UWRaceSubsystem.h"
#include "UWRaceTrack.h"
#include "UWRaceVehicle.h"
#include "UWRacingTags.h"

namespace UWRacingAI
{
	float HeadingErrorDegrees(const FVector& Forward, const FVector& ToTarget)
	{
		const FVector F = FVector(Forward.X, Forward.Y, 0.0).GetSafeNormal();
		const FVector T = FVector(ToTarget.X, ToTarget.Y, 0.0).GetSafeNormal();
		if (F.IsNearlyZero() || T.IsNearlyZero())
		{
			return 0.0f;
		}
		// Cross Z is positive when T is clockwise from F seen from above - to the right in
		// UE's left-handed X-forward / Y-right frame.
		const double CrossZ = F.X * T.Y - F.Y * T.X;
		const double Dot = F.X * T.X + F.Y * T.Y;
		return static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(CrossZ, Dot)));
	}

	float ComputeSteer(const FVector& Forward, const FVector& ToTarget, float FullLockAngle)
	{
		return FMath::Clamp(HeadingErrorDegrees(Forward, ToTarget) / FMath::Max(FullLockAngle, 1.0f), -1.0f, 1.0f);
	}

	FUWDriverCommand ComputeCommand(const FVector& Forward, const FVector& ToTarget,
		const FVector& TrackDirNow, const FVector& TrackDirAhead, float Speed, const FUWRaceAIProfile& Profile)
	{
		FUWDriverCommand Cmd;
		const float Heading = HeadingErrorDegrees(Forward, ToTarget);
		const float AbsHeading = FMath::Abs(Heading);
		const float Corner = FMath::Abs(HeadingErrorDegrees(TrackDirNow, TrackDirAhead));

		Cmd.Steer = ComputeSteer(Forward, ToTarget, Profile.FullLockAngle);
		Cmd.Throttle = 1.0f;
		Cmd.Brake = 0.0f;

		if (Corner > Profile.CornerAngleThreshold)
		{
			Cmd.Throttle = Profile.CornerThrottle;
		}

		if (AbsHeading > 90.0f)
		{
			// Facing away from the line (spun, or wrong way): full lock and gentle throttle -
			// steering authority needs some speed, braking would leave it stranded.
			Cmd.Steer = Heading >= 0.0f ? 1.0f : -1.0f;
			Cmd.Throttle = 0.5f;
		}
		else if (AbsHeading > 45.0f && Speed > 800.0f)
		{
			Cmd.Throttle = 0.0f;
			Cmd.Brake = 0.6f;
		}
		return Cmd;
	}

	bool ShouldUseItem(const FGameplayTag& Item, float HeldTime, const FUWRaceAIProfile& Profile,
		float GapAhead, float GapBehind, float CornerAngle)
	{
		if (!Item.IsValid() || HeldTime < Profile.ItemUseDelay)
		{
			return false;
		}
		if (Item == UWRacingTags::Item_Shield || Item == UWRacingTags::Item_Storm)
		{
			return true;
		}
		if (Item == UWRacingTags::Item_Boost || Item == UWRacingTags::Item_TripleBoost)
		{
			// Boost on straights only; boosting into a hairpin just puts the car in the wall.
			return CornerAngle < 0.5f * Profile.CornerAngleThreshold;
		}
		if (Item == UWRacingTags::Item_Banana)
		{
			const bool bChaserClose = GapBehind >= 0.0f && GapBehind <= 1500.0f;
			return bChaserClose || HeldTime > 4.0f * Profile.ItemUseDelay + 5.0f;
		}
		if (Item == UWRacingTags::Item_Seeker)
		{
			const bool bTargetInRange = GapAhead >= 0.0f && GapAhead <= 4000.0f;
			return bTargetInRange || HeldTime > 10.0f;
		}
		// Custom items: the AI cannot know their best moment, so it just does not hoard them.
		return HeldTime > 2.0f * Profile.ItemUseDelay;
	}
}

UUWRacingAIComponent::UUWRacingAIComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	// Decide before the vehicle component (TG_PrePhysics) consumes the input.
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
	PrimaryComponentTick.bHighPriority = true;
}

void UUWRacingAIComponent::BeginPlay()
{
	Super::BeginPlay();
	EnsureInitialised();
}

void UUWRacingAIComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	// Driving decisions belong to the server; clients see the replicated result.
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		StepAI(DeltaTime);
	}
}

void UUWRacingAIComponent::ApplyDifficulty(EUWRaceAIDifficulty NewDifficulty)
{
	Difficulty = NewDifficulty;
	Profile = FUWRaceAIProfile::ForDifficulty(NewDifficulty);
	bUseDifficultyPreset = false;
	bInitialised = false;
	EnsureInitialised();
}

void UUWRacingAIComponent::EnsureInitialised()
{
	if (bInitialised)
	{
		return;
	}
	bInitialised = true;
	if (bUseDifficultyPreset)
	{
		Profile = FUWRaceAIProfile::ForDifficulty(Difficulty);
	}
	// A stable per-racer offset: the same bot takes the same line every race.
	const uint32 Seed = GetOwner() ? GetTypeHash(GetOwner()->GetName()) : 0u;
	FRandomStream Rng(static_cast<int32>(Seed));
	LineOffset = Rng.FRandRange(-Profile.LineOffsetRange, Profile.LineOffsetRange);
}

void UUWRacingAIComponent::StepAI(float DeltaSeconds)
{
	EnsureInitialised();
	AActor* Owner = GetOwner();
	IUWRaceVehicle* Vehicle = UWRaceVehicle::Resolve(Owner);
	UWorld* World = GetWorld();
	if (!Owner || !Vehicle || !World)
	{
		return;
	}

	UUWRaceSubsystem* Race = World->GetSubsystem<UUWRaceSubsystem>();
	AUWRaceTrack* Track = Race ? Race->GetTrack() : nullptr;
	USplineComponent* Line = RacingLineOverride ? RacingLineOverride.Get() : (Track ? Track->GetAIRacingLine() : nullptr);

	FUWRaceStandingEntry Standing;
	const bool bParticipant = Race && Race->GetStanding(Owner, Standing);
	const EUWRaceState State = Race ? Race->GetRaceState() : EUWRaceState::Setup;
	const bool bDone = bParticipant && (Standing.bFinished || Standing.bDNF || State == EUWRaceState::Finished);
	const bool bDrive = Line && Line->GetNumberOfSplinePoints() >= 2 && bParticipant && (State == EUWRaceState::Racing || bDone);

	if (!bDrive)
	{
		LastCommand = FUWDriverCommand();
		LastCommand.Brake = 1.0f;
		Vehicle->SetDriverInput(0.0f, 0.0f, 1.0f);
		return;
	}

	if (!FMath::IsNearlyEqual(Profile.TopSpeedScale, 1.0f))
	{
		Vehicle->ApplySpeedMultiplier(Profile.TopSpeedScale, 0.5f, UWRacingTags::Effect_AIProfile);
	}

	const FVector Location = Owner->GetActorLocation();
	const FVector Forward = Owner->GetActorForwardVector();
	const float Speed = FMath::Abs(Vehicle->GetSpeed());
	const float Length = Line->GetSplineLength();
	const bool bLoop = Line->IsClosedLoop();
	auto Wrap = [Length, bLoop](float D)
	{
		if (Length <= KINDA_SMALL_NUMBER)
		{
			return 0.0f;
		}
		if (bLoop)
		{
			D = FMath::Fmod(D, Length);
			return D < 0.0f ? D + Length : D;
		}
		return FMath::Clamp(D, 0.0f, Length);
	};

	const float Key = Line->FindInputKeyClosestToWorldLocation(Location);
	const float Here = Line->GetDistanceAlongSplineAtSplineInputKey(Key);
	const float Lookahead = Profile.LookaheadBase + Speed * Profile.LookaheadTime;
	const float TargetDistance = Wrap(Here + Lookahead);

	const FVector TargetDir = Line->GetDirectionAtDistanceAlongSpline(TargetDistance, ESplineCoordinateSpace::World);
	const FVector TargetRight = FVector::CrossProduct(FVector::UpVector, TargetDir).GetSafeNormal();
	const FVector Target = Line->GetLocationAtDistanceAlongSpline(TargetDistance, ESplineCoordinateSpace::World) + TargetRight * LineOffset;

	const FVector DirNow = Line->GetDirectionAtDistanceAlongSpline(Here, ESplineCoordinateSpace::World);
	const FVector DirAhead = Line->GetDirectionAtDistanceAlongSpline(Wrap(Here + FMath::Max(Lookahead, Speed * Profile.BrakeLookaheadTime)), ESplineCoordinateSpace::World);

	FUWDriverCommand Cmd = UWRacingAI::ComputeCommand(Forward, Target - Location, DirNow, DirAhead, Speed, Profile);

	// Stuck recovery: throttle on, no speed, not spinning -> back out for a second with the
	// steering reversed, which swings the nose toward the line.
	if (ReverseTime > 0.0f)
	{
		ReverseTime -= DeltaSeconds;
		Cmd.Throttle = 0.0f;
		Cmd.Brake = 1.0f;
		Cmd.Steer = -Cmd.Steer;
	}
	else if (Cmd.Throttle > 0.3f && Speed < 50.0f && !Vehicle->IsSpinningOut())
	{
		StuckTime += DeltaSeconds;
		if (StuckTime > 1.5f)
		{
			ReverseTime = 1.0f;
			StuckTime = 0.0f;
		}
	}
	else
	{
		StuckTime = 0.0f;
	}

	if (bDone)
	{
		Cmd.Throttle = FMath::Min(Cmd.Throttle, FinishedThrottle);
	}

	Vehicle->SetDriverInput(Cmd.Throttle, Cmd.Steer, Cmd.Brake);
	LastCommand = Cmd;
	LastTarget = Target;

	if (!bAutoUseItems || bDone || State != EUWRaceState::Racing)
	{
		return;
	}
	const FGameplayTag Item = Race->GetHeldItem(Owner);
	if (!Item.IsValid())
	{
		return;
	}
	const float Mine = Standing.RaceDistance;
	AActor* Ahead = Race->GetRacerAhead(Owner);
	AActor* Behind = Race->GetRacerBehind(Owner);
	const float GapAhead = Ahead ? Race->GetRaceDistance(Ahead) - Mine : -1.0f;
	const float GapBehind = Behind ? Mine - Race->GetRaceDistance(Behind) : -1.0f;
	const float Corner = FMath::Abs(UWRacingAI::HeadingErrorDegrees(DirNow, DirAhead));
	if (UWRacingAI::ShouldUseItem(Item, Race->GetHeldItemTime(Owner), Profile, GapAhead, GapBehind, Corner))
	{
		Race->UseItem(Owner);
	}
}
