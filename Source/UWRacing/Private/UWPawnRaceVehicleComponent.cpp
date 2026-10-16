// Copyright NALWorlds Team. All Rights Reserved.

#include "UWPawnRaceVehicleComponent.h"

#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/FloatingPawnMovement.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PawnMovementComponent.h"
#include "Net/UnrealNetwork.h"

UUWPawnRaceVehicleComponent::UUWPawnRaceVehicleComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	// Before the movement component, so the input added this frame is consumed this frame.
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
	SetIsReplicatedByDefault(true);
}

void UUWPawnRaceVehicleComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UUWPawnRaceVehicleComponent, SpinOutRemaining);
	DOREPLIFETIME(UUWPawnRaceVehicleComponent, ReplicatedMultiplier);
}

void UUWPawnRaceVehicleComponent::BeginPlay()
{
	Super::BeginPlay();
	CaptureBaseSpeed(Cast<APawn>(GetOwner()));
}

void UUWPawnRaceVehicleComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// Leave the pawn as we found it: base speed back, move input un-ignored.
	if (APawn* Pawn = Cast<APawn>(GetOwner()))
	{
		bInputLocked = false;
		SpinOutRemaining = 0.0f;
		RefreshInputIgnore(Pawn);
		if (BaseMovementMaxSpeed > 0.0f)
		{
			if (UCharacterMovementComponent* CMC = Cast<UCharacterMovementComponent>(Pawn->GetMovementComponent()))
			{
				CMC->MaxWalkSpeed = BaseMovementMaxSpeed;
			}
			else if (UFloatingPawnMovement* Floating = Cast<UFloatingPawnMovement>(Pawn->GetMovementComponent()))
			{
				Floating->MaxSpeed = BaseMovementMaxSpeed;
			}
		}
	}
	Super::EndPlay(EndPlayReason);
}

void UUWPawnRaceVehicleComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	StepVehicle(DeltaTime);
}

void UUWPawnRaceVehicleComponent::SetDriverInput(float Throttle, float Steer, float Brake)
{
	Command.Throttle = FMath::Clamp(Throttle, 0.0f, 1.0f);
	Command.Steer = FMath::Clamp(Steer, -1.0f, 1.0f);
	Command.Brake = FMath::Clamp(Brake, 0.0f, 1.0f);
	InputAge = 0.0f;
}

float UUWPawnRaceVehicleComponent::GetSpeed() const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	if (!Pawn)
	{
		return 0.0f;
	}
	if (GetResolvedDriveMode() == EUWPawnDriveMode::Kinematic)
	{
		return KinematicSpeed;
	}
	return static_cast<float>(FVector::DotProduct(Pawn->GetVelocity(), Pawn->GetActorForwardVector()));
}

void UUWPawnRaceVehicleComponent::ApplySpeedMultiplier(float Multiplier, float Duration, FGameplayTag Source)
{
	Modifiers.Apply(Multiplier, Duration, Source);
	ReplicatedMultiplier = Modifiers.GetMultiplier();
}

void UUWPawnRaceVehicleComponent::ApplySpinOut(float Duration)
{
	SpinOutRemaining = FMath::Max(SpinOutRemaining, Duration);
	RefreshInputIgnore(Cast<APawn>(GetOwner()));
}

void UUWPawnRaceVehicleComponent::SetInputLocked(bool bLocked)
{
	bInputLocked = bLocked;
	if (bLocked)
	{
		KinematicSpeed = 0.0f;
	}
	RefreshInputIgnore(Cast<APawn>(GetOwner()));
}

float UUWPawnRaceVehicleComponent::GetSpeedMultiplier() const
{
	// Clients only see the replicated product; the stack itself lives on the server.
	const AActor* Owner = GetOwner();
	return (!Owner || Owner->HasAuthority()) ? Modifiers.GetMultiplier() : ReplicatedMultiplier;
}

EUWPawnDriveMode UUWPawnRaceVehicleComponent::GetResolvedDriveMode() const
{
	if (DriveMode != EUWPawnDriveMode::Auto)
	{
		return DriveMode;
	}
	const APawn* Pawn = Cast<APawn>(GetOwner());
	return Pawn && Pawn->GetMovementComponent() ? EUWPawnDriveMode::MovementComponent : EUWPawnDriveMode::Kinematic;
}

void UUWPawnRaceVehicleComponent::StepVehicle(float DeltaSeconds)
{
	APawn* Pawn = Cast<APawn>(GetOwner());
	if (!Pawn || DeltaSeconds <= 0.0f)
	{
		return;
	}

	Modifiers.Tick(DeltaSeconds);
	ReplicatedMultiplier = Modifiers.GetMultiplier();
	InputAge += DeltaSeconds;

	const bool bWasSpinning = SpinOutRemaining > 0.0f;
	if (bWasSpinning)
	{
		SpinOutRemaining = FMath::Max(SpinOutRemaining - DeltaSeconds, 0.0f);
		ApplyYaw(Pawn, SpinOutYawRate * DeltaSeconds);
		if (SpinOutRemaining <= 0.0f)
		{
			RefreshInputIgnore(Pawn);
		}
	}

	const bool bInputActive = InputAge <= InputTimeout && !bInputLocked && SpinOutRemaining <= 0.0f;
	if (GetResolvedDriveMode() == EUWPawnDriveMode::Kinematic)
	{
		StepKinematic(Pawn, DeltaSeconds, bInputActive);
	}
	else
	{
		StepMovementComponent(Pawn, DeltaSeconds, bInputActive);
	}
}

void UUWPawnRaceVehicleComponent::StepKinematic(APawn* Pawn, float DeltaSeconds, bool bInputActive)
{
	const float Top = MaxSpeed * Modifiers.GetMultiplier();
	const float Throttle = bInputActive ? Command.Throttle : 0.0f;
	const float Brake = bInputActive ? Command.Brake : 0.0f;

	if (bInputLocked)
	{
		KinematicSpeed = 0.0f;
		return;
	}

	if (SpinOutRemaining > 0.0f)
	{
		// Bleed speed hard toward the spin-out crawl.
		const float Crawl = Top * SpinOutSpeedFraction;
		KinematicSpeed = FMath::FInterpConstantTo(KinematicSpeed, FMath::Min(KinematicSpeed, Crawl), DeltaSeconds, BrakeDeceleration);
	}
	else if (Brake > 0.0f)
	{
		// Brake to a stop, then reverse slowly - the behaviour a stuck AI needs to back out.
		if (KinematicSpeed > 0.0f)
		{
			KinematicSpeed = FMath::Max(KinematicSpeed - BrakeDeceleration * Brake * DeltaSeconds, 0.0f);
		}
		else
		{
			KinematicSpeed = FMath::Max(KinematicSpeed - Acceleration * Brake * DeltaSeconds, -Top * ReverseFraction);
		}
	}
	else if (Throttle > 0.0f)
	{
		const float Target = Top * Throttle;
		if (KinematicSpeed < Target)
		{
			KinematicSpeed = FMath::Min(KinematicSpeed + Acceleration * DeltaSeconds, Target);
		}
		else
		{
			// Above target (a boost just ended, or less throttle): coast down to it.
			KinematicSpeed = FMath::Max(KinematicSpeed - CoastDeceleration * DeltaSeconds, Target);
		}
	}
	else
	{
		KinematicSpeed = FMath::FInterpConstantTo(KinematicSpeed, 0.0f, DeltaSeconds, CoastDeceleration);
	}

	if (bInputActive && !FMath::IsNearlyZero(Command.Steer))
	{
		const float Authority = FMath::Clamp(FMath::Abs(KinematicSpeed) / FMath::Max(FullSteerSpeed, 1.0f), 0.0f, 1.0f);
		// Reversing turns the nose the other way, as a car does.
		const float Sign = KinematicSpeed >= 0.0f ? 1.0f : -1.0f;
		ApplyYaw(Pawn, Command.Steer * TurnRate * Authority * Sign * DeltaSeconds);
	}

	if (!FMath::IsNearlyZero(KinematicSpeed))
	{
		const FVector Move = Pawn->GetActorForwardVector() * (KinematicSpeed * DeltaSeconds);
		FHitResult Hit;
		Pawn->AddActorWorldOffset(Move, bSweepKinematic, bSweepKinematic ? &Hit : nullptr);
		if (bSweepKinematic && Hit.bBlockingHit)
		{
			// A wall eats the speed along the normal; keep a little so the car can scrape along.
			KinematicSpeed *= 0.5f;
		}
	}
}

void UUWPawnRaceVehicleComponent::StepMovementComponent(APawn* Pawn, float DeltaSeconds, bool bInputActive)
{
	CaptureBaseSpeed(Pawn);
	UPawnMovementComponent* Movement = Pawn->GetMovementComponent();
	if (!Movement)
	{
		return;
	}

	if (BaseMovementMaxSpeed > 0.0f)
	{
		const float SpinScale = SpinOutRemaining > 0.0f ? SpinOutSpeedFraction : 1.0f;
		const float Scaled = BaseMovementMaxSpeed * Modifiers.GetMultiplier() * SpinScale;
		if (UCharacterMovementComponent* CMC = Cast<UCharacterMovementComponent>(Movement))
		{
			CMC->MaxWalkSpeed = Scaled;
		}
		else if (UFloatingPawnMovement* Floating = Cast<UFloatingPawnMovement>(Movement))
		{
			Floating->MaxSpeed = Scaled;
		}
	}

	if (!bInputActive)
	{
		return;
	}

	const float Drive = Command.Throttle - Command.Brake;
	if (!FMath::IsNearlyZero(Drive))
	{
		Pawn->AddMovementInput(Pawn->GetActorForwardVector(), Drive);
	}
	if (!FMath::IsNearlyZero(Command.Steer))
	{
		const float Speed = FMath::Abs(GetSpeed());
		const float Authority = FMath::Clamp(Speed / FMath::Max(FullSteerSpeed, 1.0f), 0.0f, 1.0f);
		ApplyYaw(Pawn, Command.Steer * TurnRate * Authority * DeltaSeconds);
	}
}

void UUWPawnRaceVehicleComponent::ApplyYaw(APawn* Pawn, float DeltaYaw)
{
	if (FMath::IsNearlyZero(DeltaYaw))
	{
		return;
	}
	AController* Controller = Pawn->GetController();
	if (Controller && Pawn->bUseControllerRotationYaw)
	{
		// The pawn copies its controller's yaw every frame, so turning the actor alone
		// would be undone; turn the controller instead.
		FRotator Control = Controller->GetControlRotation();
		Control.Yaw += DeltaYaw;
		Controller->SetControlRotation(Control);
		return;
	}
	FRotator Rot = Pawn->GetActorRotation();
	Rot.Yaw += DeltaYaw;
	Pawn->SetActorRotation(Rot);
}

void UUWPawnRaceVehicleComponent::CaptureBaseSpeed(APawn* Pawn)
{
	if (BaseMovementMaxSpeed > 0.0f || !Pawn)
	{
		return;
	}
	UPawnMovementComponent* Movement = Pawn->GetMovementComponent();
	if (const UCharacterMovementComponent* CMC = Cast<UCharacterMovementComponent>(Movement))
	{
		BaseMovementMaxSpeed = CMC->MaxWalkSpeed;
	}
	else if (const UFloatingPawnMovement* Floating = Cast<UFloatingPawnMovement>(Movement))
	{
		BaseMovementMaxSpeed = Floating->MaxSpeed;
	}
}

void UUWPawnRaceVehicleComponent::RefreshInputIgnore(APawn* Pawn)
{
	// Only player-driven pawns need their own input blocked; an AI simply stops writing
	// fresh SetDriverInput calls, which this component already ignores.
	AController* Controller = Pawn ? Pawn->GetController() : nullptr;
	const bool bWant = (bInputLocked || SpinOutRemaining > 0.0f) && Controller && Controller->IsLocalPlayerController();
	if (bWant == bAppliedIgnoreMoveInput)
	{
		return;
	}
	if (Controller)
	{
		// SetIgnoreMoveInput is a counter; pair every push with exactly one pop.
		Controller->SetIgnoreMoveInput(bWant);
	}
	bAppliedIgnoreMoveInput = bWant;
}
