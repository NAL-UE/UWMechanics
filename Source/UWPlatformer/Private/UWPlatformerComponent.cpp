// Copyright NALWorlds Team. All Rights Reserved.

#include "UWPlatformerComponent.h"

#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "Misc/OutputDeviceNull.h"
#include "Net/UnrealNetwork.h"
#include "UWPlatformerLog.h"
#include "UWPlatformerProfile.h"
#include "UWPlatformerTags.h"

namespace UWPlatformerComponentPrivate
{
	FVector Horizontal(const FVector& V)
	{
		return FVector(V.X, V.Y, 0.0);
	}

	/** Captures import errors instead of letting them reach GWarn (a test run treats warnings as noise). */
	class FImportErrorCapture : public FOutputDevice
	{
	public:
		FString Text;
		virtual void Serialize(const TCHAR* V, ELogVerbosity::Type, const FName&) override
		{
			if (!Text.IsEmpty())
			{
				Text += TEXT("; ");
			}
			Text += V;
		}
	};
}

using namespace UWPlatformerComponentPrivate;

UUWPlatformerComponent::UUWPlatformerComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
	bAutoActivate = true;
	SetIsReplicatedByDefault(true);
}

// =============================================================================================
// Lifecycle
// =============================================================================================

void UUWPlatformerComponent::BeginPlay()
{
	Super::BeginPlay();
	RebuildSettings();
	if (IsActive())
	{
		EnablePlatformer();
	}
}

void UUWPlatformerComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	DisablePlatformer();
	Super::EndPlay(EndPlayReason);
}

void UUWPlatformerComponent::Activate(bool bReset)
{
	Super::Activate(bReset);
	if (HasBegunPlay() && IsActive())
	{
		EnablePlatformer();
	}
}

void UUWPlatformerComponent::Deactivate()
{
	DisablePlatformer();
	Super::Deactivate();
}

void UUWPlatformerComponent::SetPlatformerEnabled(bool bEnable)
{
	if (bEnable)
	{
		Activate(false);
	}
	else
	{
		Deactivate();
	}
}

void UUWPlatformerComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (ShouldRunLogic())
	{
		StepPlatformer(DeltaTime);
	}
}

void UUWPlatformerComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UUWPlatformerComponent, Profile);
	DOREPLIFETIME(UUWPlatformerComponent, PresetName);
	DOREPLIFETIME(UUWPlatformerComponent, ParamOverrides);
	// The owning client runs the logic itself; the server's copy would arrive late and fight it.
	DOREPLIFETIME_CONDITION(UUWPlatformerComponent, State, COND_SkipOwner);
	DOREPLIFETIME_CONDITION(UUWPlatformerComponent, MoveTag, COND_SkipOwner);
}

ACharacter* UUWPlatformerComponent::GetCharacter() const
{
	return Cast<ACharacter>(GetOwner());
}

UCharacterMovementComponent* UUWPlatformerComponent::GetMovement() const
{
	const ACharacter* Character = GetCharacter();
	return Character ? Character->GetCharacterMovement() : nullptr;
}

bool UUWPlatformerComponent::ShouldRunLogic() const
{
	const ACharacter* Character = GetCharacter();
	if (!Character)
	{
		return false;
	}
	return Character->HasAuthority() || Character->IsLocallyControlled();
}

bool UUWPlatformerComponent::ShouldMirrorToServer() const
{
	const ACharacter* Character = GetCharacter();
	return Character && !Character->HasAuthority() && Character->IsLocallyControlled();
}

void UUWPlatformerComponent::EnablePlatformer()
{
	if (bRuntimeEnabled)
	{
		return;
	}
	UCharacterMovementComponent* Move = GetMovement();
	if (!Move)
	{
		UE_LOG(LogUWPlatformer, Warning, TEXT("%s: owner %s is not an ACharacter with a CharacterMovementComponent; platformer stays off."),
			*GetName(), *GetNameSafe(GetOwner()));
		return;
	}

	BaseGravityScale = Move->GravityScale;
	BaseMaxFlySpeed = Move->MaxFlySpeed;
	BaseAirControl = Move->AirControl;
	bRuntimeEnabled = true;

	// Tick before the movement component so a jump decided this frame is integrated this frame.
	Move->PrimaryComponentTick.AddPrerequisite(this, PrimaryComponentTick);

	ApplySettingsToMovement();
	bWasGrounded = Move->IsMovingOnGround();
	JumpBuffer.Clear();
	Coyote.OnLanded();
	JumpChain.Reset();
	VariableJump.Cancel();
	WallKick.Reset();
	AirJumpsUsed = 0;
	SetMoveTag(FGameplayTag());
	SetState(bWasGrounded ? EUWPlatformerState::Grounded
		: (IsDrivable(*Move) ? EUWPlatformerState::Airborne : EUWPlatformerState::Inactive));
}

void UUWPlatformerComponent::DisablePlatformer()
{
	if (!bRuntimeEnabled)
	{
		return;
	}
	bRuntimeEnabled = false;

	if (UCharacterMovementComponent* Move = GetMovement())
	{
		// A hang or climb holds the character in MOVE_Flying; leave it falling, which is where a
		// character without the layer would be.
		if (State == EUWPlatformerState::LedgeHang || State == EUWPlatformerState::LedgeClimb)
		{
			Move->SetMovementMode(MOVE_Falling);
		}
		Move->GravityScale = BaseGravityScale;
		Move->MaxFlySpeed = BaseMaxFlySpeed;
		Move->AirControl = BaseAirControl;
		Move->PrimaryComponentTick.RemovePrerequisite(this, PrimaryComponentTick);
	}

	JumpBuffer.Clear();
	VariableJump.Cancel();
	LedgeComponent.Reset();
	bJumpHeld = bCrouchHeld = bFastFallHeld = false;
	SetMoveTag(FGameplayTag());
	SetState(EUWPlatformerState::Inactive);
}

// =============================================================================================
// Configuration
// =============================================================================================

void UUWPlatformerComponent::SetProfile(UUWPlatformerProfile* NewProfile)
{
	Profile = NewProfile;
	ParamOverrides.Reset();
	RebuildSettings();
}

bool UUWPlatformerComponent::ApplyPreset(FName NewPresetName)
{
	FUWPlatformerSettings Probe;
	if (!UUWPlatformerProfile::MakePreset(NewPresetName, Probe))
	{
		return false;
	}
	// Store the canonical spelling so replication and get_state report "Floaty", not "floaty".
	for (const FName& Known : UUWPlatformerProfile::GetPresetNames())
	{
		if (Known == NewPresetName)
		{
			PresetName = Known;
		}
	}
	Profile = nullptr;
	ParamOverrides.Reset();
	RebuildSettings();
	return true;
}

bool UUWPlatformerComponent::SetParam(FName ParamName, const FString& Value, FString& OutError)
{
	// Validate on a copy first: a bad value must not leave a half-applied override behind.
	FUWPlatformerSettings Probe = ActiveSettings;
	if (!ImportSettingsValue(Probe, ParamName, Value, &OutError))
	{
		return false;
	}
	const FProperty* Property = FindSettingsProperty(ParamName);
	const FName Canonical = Property->GetFName();
	FUWPlatformerParamOverride* Existing = ParamOverrides.FindByPredicate(
		[Canonical](const FUWPlatformerParamOverride& O) { return O.Name == Canonical; });
	if (Existing)
	{
		Existing->Value = Value;
	}
	else
	{
		ParamOverrides.Add({ Canonical, Value });
	}
	RebuildSettings();
	return true;
}

bool UUWPlatformerComponent::GetParam(FName ParamName, FString& OutValue) const
{
	return ExportSettingsValue(ActiveSettings, ParamName, OutValue);
}

void UUWPlatformerComponent::ClearParamOverrides()
{
	ParamOverrides.Reset();
	RebuildSettings();
}

void UUWPlatformerComponent::OnRep_Config()
{
	RebuildSettings();
}

void UUWPlatformerComponent::RebuildSettings()
{
	FUWPlatformerSettings Settings;
	if (Profile)
	{
		Settings = Profile->Settings;
	}
	else if (!UUWPlatformerProfile::MakePreset(PresetName, Settings))
	{
		UE_LOG(LogUWPlatformer, Warning, TEXT("%s: unknown preset '%s'; using default settings."), *GetName(), *PresetName.ToString());
	}
	for (const FUWPlatformerParamOverride& Override : ParamOverrides)
	{
		FString Error;
		if (!ImportSettingsValue(Settings, Override.Name, Override.Value, &Error))
		{
			UE_LOG(LogUWPlatformer, Warning, TEXT("%s: override %s=%s ignored: %s"), *GetName(), *Override.Name.ToString(), *Override.Value, *Error);
		}
	}
	Settings.Sanitize();
	ActiveSettings = Settings;
	ApplySettingsToMovement();
}

void UUWPlatformerComponent::ApplySettingsToMovement()
{
	if (!bRuntimeEnabled)
	{
		return;
	}
	if (UCharacterMovementComponent* Move = GetMovement())
	{
		Move->AirControl = ActiveSettings.bOverrideAirControl ? ActiveSettings.AirControl : BaseAirControl;
		if (State == EUWPlatformerState::Grounded)
		{
			Move->GravityScale = BaseGravityScale * ActiveSettings.GravityScaleMultiplier;
		}
	}
}

FProperty* UUWPlatformerComponent::FindSettingsProperty(FName ParamName)
{
	if (ParamName.IsNone())
	{
		return nullptr;
	}
	const FString Wanted = ParamName.ToString();
	for (TFieldIterator<FProperty> It(FUWPlatformerSettings::StaticStruct()); It; ++It)
	{
		if (It->GetName().Equals(Wanted, ESearchCase::IgnoreCase))
		{
			return *It;
		}
	}
	return nullptr;
}

bool UUWPlatformerComponent::ImportSettingsValue(FUWPlatformerSettings& Settings, FName ParamName, const FString& Value, FString* OutError)
{
	auto Fail = [OutError](const FString& Message)
	{
		if (OutError)
		{
			*OutError = Message;
		}
		return false;
	};

	FProperty* Property = FindSettingsProperty(ParamName);
	if (!Property)
	{
		return Fail(FString::Printf(TEXT("unknown platformer parameter '%s'"), *ParamName.ToString()));
	}
	void* ValuePtr = Property->ContainerPtrToValuePtr<void>(&Settings);
	const FString Trimmed = Value.TrimStartAndEnd();

	if (FBoolProperty* BoolProp = CastField<FBoolProperty>(Property))
	{
		// Text import of a bool accepts almost anything as false; be strict so a typo is an error.
		if (Trimmed.Equals(TEXT("true"), ESearchCase::IgnoreCase) || Trimmed == TEXT("1"))
		{
			BoolProp->SetPropertyValue(ValuePtr, true);
			return true;
		}
		if (Trimmed.Equals(TEXT("false"), ESearchCase::IgnoreCase) || Trimmed == TEXT("0"))
		{
			BoolProp->SetPropertyValue(ValuePtr, false);
			return true;
		}
		return Fail(FString::Printf(TEXT("'%s' expects true/false, got '%s'"), *Property->GetName(), *Value));
	}

	if (FNumericProperty* NumProp = CastField<FNumericProperty>(Property))
	{
		if (Trimmed.IsEmpty() || !Trimmed.IsNumeric())
		{
			return Fail(FString::Printf(TEXT("'%s' expects a number, got '%s'"), *Property->GetName(), *Value));
		}
		if (NumProp->IsInteger())
		{
			NumProp->SetIntPropertyValue(ValuePtr, static_cast<int64>(FMath::RoundToDouble(FCString::Atod(*Trimmed))));
		}
		else
		{
			NumProp->SetFloatingPointPropertyValue(ValuePtr, FCString::Atod(*Trimmed));
		}
		return true;
	}

	// Arrays and structs (JumpChainVelocities, PlatformVelocityScale) use UE text import. Import
	// into a scratch copy so a malformed value cannot leave a partly-written array behind.
	FUWPlatformerSettings Scratch = Settings;
	void* ScratchPtr = Property->ContainerPtrToValuePtr<void>(&Scratch);
	FImportErrorCapture Errors;
	const TCHAR* End = Property->ImportText_Direct(*Trimmed, ScratchPtr, nullptr, PPF_None, &Errors);
	if (!End || !Errors.Text.IsEmpty())
	{
		return Fail(FString::Printf(TEXT("could not parse '%s' for '%s'%s%s"), *Value, *Property->GetName(),
			Errors.Text.IsEmpty() ? TEXT("") : TEXT(": "), *Errors.Text));
	}
	Property->CopyCompleteValue(ValuePtr, ScratchPtr);
	return true;
}

bool UUWPlatformerComponent::ExportSettingsValue(const FUWPlatformerSettings& Settings, FName ParamName, FString& OutValue)
{
	const FProperty* Property = FindSettingsProperty(ParamName);
	if (!Property)
	{
		return false;
	}
	OutValue.Reset();
	Property->ExportTextItem_Direct(OutValue, Property->ContainerPtrToValuePtr<void>(&Settings), nullptr, nullptr, PPF_None);
	return true;
}

TArray<FString> UUWPlatformerComponent::GetSettingsParamNames()
{
	TArray<FString> Names;
	for (TFieldIterator<FProperty> It(FUWPlatformerSettings::StaticStruct()); It; ++It)
	{
		Names.Add(It->GetName());
	}
	return Names;
}

// =============================================================================================
// Input
// =============================================================================================

void UUWPlatformerComponent::RequestJump()
{
	LocalRequestJump();
	if (ShouldMirrorToServer())
	{
		ServerRequestJump();
	}
}

void UUWPlatformerComponent::ReleaseJump()
{
	LocalReleaseJump();
	if (ShouldMirrorToServer())
	{
		ServerReleaseJump();
	}
}

void UUWPlatformerComponent::SetCrouchHeld(bool bHeld)
{
	LocalSetCrouchHeld(bHeld);
	if (ShouldMirrorToServer())
	{
		ServerSetCrouchHeld(bHeld);
	}
}

void UUWPlatformerComponent::SetFastFallHeld(bool bHeld)
{
	bFastFallHeld = bHeld;
	if (ShouldMirrorToServer())
	{
		ServerSetFastFallHeld(bHeld);
	}
}

void UUWPlatformerComponent::RequestGroundPound()
{
	LocalRequestGroundPound();
	if (ShouldMirrorToServer())
	{
		ServerRequestGroundPound();
	}
}

void UUWPlatformerComponent::RequestLedgeDrop()
{
	LocalRequestLedgeDrop();
	if (ShouldMirrorToServer())
	{
		ServerRequestLedgeDrop();
	}
}

void UUWPlatformerComponent::RequestLedgeClimb()
{
	LocalRequestLedgeClimb();
	if (ShouldMirrorToServer())
	{
		ServerRequestLedgeClimb();
	}
}

void UUWPlatformerComponent::ServerRequestJump_Implementation() { LocalRequestJump(); }
void UUWPlatformerComponent::ServerReleaseJump_Implementation() { LocalReleaseJump(); }
void UUWPlatformerComponent::ServerSetCrouchHeld_Implementation(bool bHeld) { LocalSetCrouchHeld(bHeld); }
void UUWPlatformerComponent::ServerSetFastFallHeld_Implementation(bool bHeld) { bFastFallHeld = bHeld; }
void UUWPlatformerComponent::ServerRequestGroundPound_Implementation() { LocalRequestGroundPound(); }
void UUWPlatformerComponent::ServerRequestLedgeDrop_Implementation() { LocalRequestLedgeDrop(); }
void UUWPlatformerComponent::ServerRequestLedgeClimb_Implementation() { LocalRequestLedgeClimb(); }

void UUWPlatformerComponent::LocalRequestJump()
{
	if (!bRuntimeEnabled)
	{
		return;
	}
	bJumpHeld = true;
	VariableJump.OnPress();
	JumpBuffer.Press(LocalTime);
	if (TryJump(LocalTime))
	{
		JumpBuffer.Clear();
	}
}

void UUWPlatformerComponent::LocalReleaseJump()
{
	bJumpHeld = false;
	VariableJump.OnRelease();
}

void UUWPlatformerComponent::LocalSetCrouchHeld(bool bHeld)
{
	const bool bPressed = bHeld && !bCrouchHeld;
	bCrouchHeld = bHeld;
	if (bPressed && bRuntimeEnabled && State == EUWPlatformerState::LedgeHang)
	{
		ExitLedge(LocalTime, true);
	}
}

void UUWPlatformerComponent::LocalRequestGroundPound()
{
	UCharacterMovementComponent* Move = GetMovement();
	if (!bRuntimeEnabled || !Move || !ActiveSettings.bGroundPound || !Move->IsFalling())
	{
		return;
	}
	if (State != EUWPlatformerState::Airborne && State != EUWPlatformerState::WallSlide)
	{
		return;
	}
	GroundPoundDropTime = LocalTime + ActiveSettings.GroundPoundHangTime;
	Move->Velocity = FVector::ZeroVector;
	Move->GravityScale = 0.f;
	VariableJump.Cancel();
	JumpChain.Reset();
	JumpBuffer.Clear();
	SetMoveTag(FGameplayTag());
	SetState(EUWPlatformerState::GroundPound);
	Broadcast(UWPlatformerTags::Event_GroundPoundStart, 0, GetOwner()->GetActorLocation(), FVector::DownVector);
}

void UUWPlatformerComponent::LocalRequestLedgeDrop()
{
	if (bRuntimeEnabled && State == EUWPlatformerState::LedgeHang)
	{
		ExitLedge(LocalTime, true);
	}
}

void UUWPlatformerComponent::LocalRequestLedgeClimb()
{
	if (bRuntimeEnabled && State == EUWPlatformerState::LedgeHang)
	{
		StartLedgeClimb();
	}
}

// =============================================================================================
// Step
// =============================================================================================

bool UUWPlatformerComponent::IsDrivable(const UCharacterMovementComponent& Move) const
{
	if (Move.HasAnimRootMotion() || Move.CurrentRootMotion.HasActiveRootMotionSources())
	{
		// Rolling, mantling and montages own the character; adding velocity would fight them.
		return false;
	}
	switch (Move.MovementMode)
	{
	case MOVE_Walking:
	case MOVE_NavWalking:
	case MOVE_Falling:
		return true;
	default:
		return false;
	}
}

void UUWPlatformerComponent::StepPlatformer(float DeltaTime)
{
	if (!bRuntimeEnabled || DeltaTime <= 0.f)
	{
		return;
	}
	ACharacter* Character = GetCharacter();
	UCharacterMovementComponent* Move = GetMovement();
	if (!Character || !Move)
	{
		return;
	}

	LocalTime += DeltaTime;
	LastDeltaTime = DeltaTime;
	const double Now = LocalTime;
	const FUWPlatformerSettings& S = ActiveSettings;

	if (State == EUWPlatformerState::LedgeClimb)
	{
		TickLedgeClimb(DeltaTime);
		return;
	}
	if (State == EUWPlatformerState::LedgeHang)
	{
		TickLedgeHang();
		return;
	}

	if (!IsDrivable(*Move))
	{
		// Swimming, a custom mode or root motion: hand gravity back untouched and wait.
		Move->GravityScale = BaseGravityScale;
		bWasGrounded = Move->IsMovingOnGround();
		SetMoveTag(FGameplayTag());
		SetState(EUWPlatformerState::Inactive);
		return;
	}

	const bool bGrounded = Move->IsMovingOnGround();
	if (bGrounded && !bWasGrounded)
	{
		HandleLanded(Now);
	}
	else if (!bGrounded && bWasGrounded)
	{
		// Our own jumps clear bWasGrounded when they fire, so reaching here means walking off.
		Coyote.OnLeftGround(Now, false);
		SetState(EUWPlatformerState::Airborne);
	}
	bWasGrounded = bGrounded;

	if (JumpBuffer.HasPending())
	{
		const float Window = S.bJumpBuffer ? S.JumpBufferTime : 0.f;
		if (JumpBuffer.IsBuffered(Now, Window))
		{
			if (TryJump(Now))
			{
				JumpBuffer.Clear();
			}
		}
		else
		{
			JumpBuffer.Clear();
		}
	}

	if (State == EUWPlatformerState::LedgeHang || State == EUWPlatformerState::LedgeClimb)
	{
		return;
	}

	if (Move->IsMovingOnGround())
	{
		Move->GravityScale = BaseGravityScale * S.GravityScaleMultiplier;
		WallKick.UpdateContact(false, FVector::ZeroVector, FVector::ZeroVector, Now);
		SetState(EUWPlatformerState::Grounded);
		return;
	}

	if (State == EUWPlatformerState::GroundPound)
	{
		TickGroundPound(Now);
		return;
	}

	// ---- Airborne ----
	FHitResult WallHit;
	const bool bWall = (S.bWallKick || S.bWallSlide) && ProbeWall(WallHit);
	WallKick.UpdateContact(bWall, WallHit.ImpactNormal, Move->Velocity, Now);

	if (S.bLedgeGrab && Now >= LedgeRegrabTime && Move->Velocity.Z <= S.LedgeMaxUpSpeedToGrab)
	{
		FUWLedgeResult Ledge;
		UPrimitiveComponent* LedgeComp = nullptr;
		if (FindLedge(Ledge, LedgeComp))
		{
			EnterLedgeHang(Ledge, LedgeComp);
			return;
		}
	}

	if (S.bVariableJumpHeight && VariableJump.ConsumeCut(Now, S.MinJumpHoldTime, static_cast<float>(Move->Velocity.Z)))
	{
		Move->Velocity.Z *= S.JumpCutFactor;
	}

	if (S.bCornerCorrection && Move->Velocity.Z > 0.0)
	{
		TryCornerCorrection(DeltaTime);
	}

	bool bSliding = false;
	if (S.bWallSlide && bWall && Move->Velocity.Z < 0.0)
	{
		const FVector Accel = Horizontal(Move->GetCurrentAcceleration());
		const FVector N = WallKick.GetNormal();
		bSliding = !S.bWallSlideRequiresInput || FVector::DotProduct(Accel.GetSafeNormal(), -N) > 0.3;
	}

	Move->GravityScale = BaseGravityScale
		* FUWPlatformerAirMath::ComputeGravityMultiplier(S, static_cast<float>(Move->Velocity.Z), bJumpHeld, bFastFallHeld);
	const float Cap = FUWPlatformerAirMath::ComputeFallSpeedCap(S, bFastFallHeld, bSliding);
	if (Cap > 0.f && Move->Velocity.Z < -Cap)
	{
		Move->Velocity.Z = -Cap;
	}

	if (bSliding && State != EUWPlatformerState::WallSlide)
	{
		SetState(EUWPlatformerState::WallSlide);
		Broadcast(UWPlatformerTags::Event_WallSlideStart, 0, Character->GetActorLocation(), WallKick.GetNormal());
	}
	else if (!bSliding)
	{
		SetState(EUWPlatformerState::Airborne);
	}
}

void UUWPlatformerComponent::HandleLanded(double Now)
{
	const bool bWasPounding = (State == EUWPlatformerState::GroundPound);
	JumpChain.OnLanded(Now);
	Coyote.OnLanded();
	WallKick.Reset();
	VariableJump.Cancel();
	AirJumpsUsed = 0;
	SetMoveTag(FGameplayTag());
	SetState(EUWPlatformerState::Grounded);

	const FVector Location = GetOwner()->GetActorLocation();
	Broadcast(UWPlatformerTags::Event_Land, 0, Location, FVector::UpVector);
	if (bWasPounding)
	{
		Broadcast(UWPlatformerTags::Event_GroundPoundLand, 0, Location, FVector::DownVector);
	}
}

// =============================================================================================
// Jumps
// =============================================================================================

bool UUWPlatformerComponent::TryJump(double Now)
{
	UCharacterMovementComponent* Move = GetMovement();
	if (!bRuntimeEnabled || !Move)
	{
		return false;
	}
	const FUWPlatformerSettings& S = ActiveSettings;

	if (State == EUWPlatformerState::LedgeHang)
	{
		if (S.bLedgeJumpClimbs)
		{
			StartLedgeClimb();
		}
		else
		{
			ExitLedge(Now, true);
			Move->Velocity = FVector(0.0, 0.0, S.JumpVelocity);
			VariableJump.OnJump(Now, bJumpHeld);
			SetMoveTag(UWPlatformerTags::Move_Jump);
			Broadcast(UWPlatformerTags::Event_Jump, 0, GetOwner()->GetActorLocation(), Move->Velocity);
		}
		return true;
	}
	if (State == EUWPlatformerState::LedgeClimb || State == EUWPlatformerState::GroundPound || !IsDrivable(*Move))
	{
		return false;
	}

	if (Move->IsMovingOnGround())
	{
		DoGroundJump(Now, true);
		return true;
	}
	if (!Move->IsFalling())
	{
		return false;
	}
	if (S.bCoyoteTime && Coyote.CanJump(Now, S.CoyoteTime))
	{
		DoGroundJump(Now, false);
		return true;
	}
	if (S.bWallKick && WallKick.CanKick(Now, S.WallKickWindow, S.WallKickLockout, S.WallKickMinIncomingSpeed))
	{
		DoWallKick(Now);
		return true;
	}
	if (AirJumpsUsed < S.MaxAirJumps)
	{
		DoAirJump(Now);
		return true;
	}
	return false;
}

void UUWPlatformerComponent::DoGroundJump(double Now, bool bFromGround)
{
	ACharacter* Character = GetCharacter();
	UCharacterMovementComponent* Move = GetMovement();
	const FUWPlatformerSettings& S = ActiveSettings;

	const FVector HorizontalVelocity = Horizontal(Move->Velocity);
	const float GroundSpeed = static_cast<float>(HorizontalVelocity.Size());

	// Capture the platform before leaving it: SetMovementMode(MOVE_Falling) clears the base.
	FVector PlatformVelocity = FVector::ZeroVector;
	FVector AlreadyImparted = FVector::ZeroVector;
	if (bFromGround)
	{
		const FMovementBaseInterfaceData* Base = Move->GetMovementBaseInterfaceData();
		if (Base && MovementBaseUtility::IsDynamicBase(Base))
		{
			PlatformVelocity = MovementBaseUtility::GetMovementBaseVelocity(Base, Character->GetBasedMovement().BoneName);
			AlreadyImparted = Move->GetImpartedMovementBaseVelocity();
		}
	}

	const bool bLong = S.bLongJump && bCrouchHeld && bFromGround && GroundSpeed >= S.LongJumpMinGroundSpeed;
	int32 Stage = 0;
	FGameplayTag NewMoveTag;
	if (bLong)
	{
		const FVector Dir = GroundSpeed > UE_KINDA_SMALL_NUMBER ? HorizontalVelocity / GroundSpeed
			: Horizontal(Character->GetActorForwardVector()).GetSafeNormal();
		Move->Velocity = Dir * S.LongJumpHorizontalSpeed + FVector(0.0, 0.0, S.LongJumpVelocity);
		JumpChain.Reset();
		NewMoveTag = UWPlatformerTags::Move_LongJump;
	}
	else
	{
		Stage = S.bJumpChain
			? JumpChain.GetNextStage(Now, GroundSpeed, S.JumpChainWindow, S.JumpChainMinGroundSpeed, S.GetChainLength())
			: 0;
		Move->Velocity.Z = S.GetGroundJumpVelocity(Stage);
		JumpChain.OnJump(Stage);
		NewMoveTag = Stage > 0 ? UWPlatformerTags::Move_ChainJump : UWPlatformerTags::Move_Jump;
	}

	if (Move->MovementMode != MOVE_Falling)
	{
		// Imparts the base velocity per bImpartBaseVelocityX/Y/Z; corrected below.
		Move->SetMovementMode(MOVE_Falling);
	}
	if (bFromGround)
	{
		const FVector Desired = S.bInheritPlatformVelocity ? PlatformVelocity : FVector::ZeroVector;
		Move->Velocity += FUWPlatformerAirMath::ComputePlatformCorrection(Desired, AlreadyImparted,
			S.PlatformVelocityScale, S.bInheritPlatformUpwardOnly);
	}

	Coyote.Consume();
	bWasGrounded = false;
	AirJumpsUsed = 0;
	WallKick.Reset();
	VariableJump.OnJump(Now, bJumpHeld);
	SetMoveTag(NewMoveTag);
	SetState(EUWPlatformerState::Airborne);

	if (S.bNotifyCharacterOnJumped)
	{
		Character->OnJumped();
	}
	Broadcast(bLong ? UWPlatformerTags::Event_LongJump : UWPlatformerTags::Event_Jump, Stage,
		Character->GetActorLocation(), Move->Velocity);
}

void UUWPlatformerComponent::DoAirJump(double Now)
{
	UCharacterMovementComponent* Move = GetMovement();
	++AirJumpsUsed;
	Move->Velocity.Z = ActiveSettings.AirJumpVelocity;
	VariableJump.OnJump(Now, bJumpHeld);
	SetMoveTag(UWPlatformerTags::Move_AirJump);
	Broadcast(UWPlatformerTags::Event_AirJump, AirJumpsUsed, GetOwner()->GetActorLocation(), Move->Velocity);
}

void UUWPlatformerComponent::DoWallKick(double Now)
{
	ACharacter* Character = GetCharacter();
	UCharacterMovementComponent* Move = GetMovement();
	const FUWPlatformerSettings& S = ActiveSettings;
	const FVector Normal = WallKick.GetNormal();

	Move->Velocity = FUWWallKickWindow::ComputeKickVelocity(WallKick.GetContactVelocity(), Normal,
		S.WallKickUpVelocity, S.WallKickMinAwaySpeed, S.WallKickMinHorizontalSpeed);
	WallKick.OnKick(Now);
	if (S.bWallKickRestoresAirJumps)
	{
		AirJumpsUsed = 0;
	}
	JumpChain.Reset();
	VariableJump.OnJump(Now, bJumpHeld);
	if (S.bWallKickFaceAway)
	{
		Character->SetActorRotation(FRotator(0.0, Horizontal(Move->Velocity).Rotation().Yaw, 0.0));
	}
	SetMoveTag(UWPlatformerTags::Move_WallKick);
	SetState(EUWPlatformerState::Airborne);
	Broadcast(UWPlatformerTags::Event_WallKick, 0, Character->GetActorLocation(), Normal);
}

// =============================================================================================
// World queries
// =============================================================================================

namespace UWPlatformerComponentPrivate
{
	struct FQuerySetup
	{
		ECollisionChannel Channel = ECC_Pawn;
		FCollisionQueryParams Params;
		FCollisionResponseParams Response;
	};

	FQuerySetup MakeQuery(const ACharacter& Character, FName StatName)
	{
		FQuerySetup Q;
		const UCapsuleComponent* Capsule = Character.GetCapsuleComponent();
		Q.Params = FCollisionQueryParams(StatName, false, &Character);
		if (Capsule)
		{
			Q.Channel = Capsule->GetCollisionObjectType();
			// Same responses the movement component sweeps with, so "a wall" means what blocks movement.
			Capsule->InitSweepCollisionParams(Q.Params, Q.Response);
		}
		return Q;
	}
}

bool UUWPlatformerComponent::ProbeWall(FHitResult& OutHit) const
{
	const ACharacter* Character = GetCharacter();
	const UCharacterMovementComponent* Move = GetMovement();
	const UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
	UWorld* World = GetWorld();
	if (!Capsule || !World)
	{
		return false;
	}

	// Once on a wall, keep probing into it so sliding down or along it keeps contact.
	FVector Dir;
	if (WallKick.IsInContact())
	{
		Dir = -WallKick.GetNormal();
	}
	else
	{
		const FVector HVel = Horizontal(Move->Velocity);
		const FVector HAccel = Horizontal(Move->GetCurrentAcceleration());
		if (HVel.SizeSquared() > 100.0)
		{
			Dir = HVel.GetSafeNormal();
		}
		else if (HAccel.SizeSquared() > 1.0)
		{
			Dir = HAccel.GetSafeNormal();
		}
		else
		{
			Dir = Horizontal(Character->GetActorForwardVector()).GetSafeNormal();
		}
	}
	if (Dir.IsNearlyZero())
	{
		return false;
	}

	const float Radius = Capsule->GetScaledCapsuleRadius();
	const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	const float Speed = static_cast<float>(Horizontal(Move->Velocity).Size());
	const float Distance = FMath::Max(ActiveSettings.WallProbeDistance, Speed * LastDeltaTime) + 1.f;

	// Slightly thinner and much shorter than the capsule: floors and ceilings must not read as walls,
	// and the movement component's resting gap must not start the sweep inside the wall.
	const FCollisionShape Shape = FCollisionShape::MakeCapsule(FMath::Max(1.f, Radius - 1.f), FMath::Max(Radius, HalfHeight * 0.6f));
	const FVector Start = Character->GetActorLocation();
	const FQuerySetup Q = MakeQuery(*Character, FName(TEXT("UWPlatformerWall")));
	if (!World->SweepSingleByChannel(OutHit, Start, Start + Dir * Distance, FQuat::Identity, Q.Channel, Shape, Q.Params, Q.Response))
	{
		return false;
	}
	if (!OutHit.bBlockingHit || OutHit.bStartPenetrating)
	{
		return false;
	}
	if (FMath::Abs(OutHit.ImpactNormal.Z) > ActiveSettings.WallMaxNormalZ)
	{
		return false;
	}
	return FVector::DotProduct(Horizontal(OutHit.ImpactNormal).GetSafeNormal(), Dir) < -0.3;
}

bool UUWPlatformerComponent::IsCapsuleFree(const FVector& Center, float RadiusShrink) const
{
	const ACharacter* Character = GetCharacter();
	const UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
	UWorld* World = GetWorld();
	if (!Capsule || !World)
	{
		return false;
	}
	const FCollisionShape Shape = FCollisionShape::MakeCapsule(
		FMath::Max(1.f, Capsule->GetScaledCapsuleRadius() - RadiusShrink),
		FMath::Max(1.f, Capsule->GetScaledCapsuleHalfHeight() - RadiusShrink));
	const FQuerySetup Q = MakeQuery(*Character, FName(TEXT("UWPlatformerClearance")));
	return !World->OverlapBlockingTestByChannel(Center, FQuat::Identity, Q.Channel, Shape, Q.Params, Q.Response);
}

bool UUWPlatformerComponent::FindLedge(FUWLedgeResult& OutLedge, UPrimitiveComponent*& OutLedgeComponent) const
{
	const ACharacter* Character = GetCharacter();
	const UCharacterMovementComponent* Move = GetMovement();
	const UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
	UWorld* World = GetWorld();
	if (!Capsule || !World)
	{
		return false;
	}
	const FUWPlatformerSettings& S = ActiveSettings;

	FUWLedgeProbeParams Params;
	Params.CapsuleCenter = Character->GetActorLocation();
	const FVector HAccel = Horizontal(Move->GetCurrentAcceleration());
	Params.Forward = HAccel.SizeSquared() > 1.0 ? HAccel.GetSafeNormal() : Horizontal(Character->GetActorForwardVector());
	Params.CapsuleRadius = Capsule->GetScaledCapsuleRadius();
	Params.CapsuleHalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	Params.Reach = S.LedgeReach;
	Params.MinHeightAboveCenter = S.LedgeMinHeightAboveCenter;
	Params.MaxHeightAboveCenter = S.LedgeMaxHeightAboveCenter;
	Params.MaxSlopeAngleDeg = S.LedgeMaxSlopeAngle;
	Params.MaxWallNormalZ = S.WallMaxNormalZ;
	Params.HangOffsetBelowTop = S.LedgeHangOffsetBelowTop;
	Params.WallGap = S.LedgeWallGap;
	Params.ClimbInset = S.LedgeClimbInset;

	const FQuerySetup Q = MakeQuery(*Character, FName(TEXT("UWPlatformerLedge")));
	FVector Start, End;
	FUWLedgeGeometry::GetWallTrace(Params, Start, End);
	FHitResult WallHit;
	if (!World->LineTraceSingleByChannel(WallHit, Start, End, Q.Channel, Q.Params, Q.Response))
	{
		return false;
	}
	FUWLedgeGeometry::GetTopTrace(Params, WallHit, Start, End);
	FHitResult TopHit;
	World->LineTraceSingleByChannel(TopHit, Start, End, Q.Channel, Q.Params, Q.Response);

	if (!FUWLedgeGeometry::Evaluate(Params, WallHit, TopHit, OutLedge))
	{
		return false;
	}
	// Hanging spot and standing spot must both be free, or the grab would end inside geometry.
	if (!IsCapsuleFree(OutLedge.HangLocation) || !IsCapsuleFree(OutLedge.ClimbLocation))
	{
		return false;
	}
	OutLedgeComponent = TopHit.GetComponent();
	return true;
}

void UUWPlatformerComponent::TryCornerCorrection(float DeltaTime)
{
	ACharacter* Character = GetCharacter();
	UCharacterMovementComponent* Move = GetMovement();
	const UCapsuleComponent* Capsule = Character->GetCapsuleComponent();
	UWorld* World = GetWorld();
	if (!Capsule || !World)
	{
		return;
	}
	const float Radius = Capsule->GetScaledCapsuleRadius();
	const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	const FCollisionShape Shape = FCollisionShape::MakeCapsule(Radius, HalfHeight);
	const FVector Location = Character->GetActorLocation();
	const FVector Up(0.0, 0.0, Move->Velocity.Z * DeltaTime + 2.0);
	const FQuerySetup Q = MakeQuery(*Character, FName(TEXT("UWPlatformerCorner")));

	FHitResult Hit;
	if (!World->SweepSingleByChannel(Hit, Location, Location + Up, FQuat::Identity, Q.Channel, Shape, Q.Params, Q.Response)
		|| Hit.bStartPenetrating)
	{
		return;
	}
	FVector Nudge;
	if (!FUWCornerCorrection::ComputeNudge(Location, Radius, Hit.ImpactPoint, ActiveSettings.CornerCorrectionMaxNudge, 1.f, Nudge))
	{
		return;
	}
	const FVector Nudged = Location + Nudge;
	FHitResult Check;
	if (!IsCapsuleFree(Nudged, 0.5f)
		|| World->SweepSingleByChannel(Check, Nudged, Nudged + Up, FQuat::Identity, Q.Channel, Shape, Q.Params, Q.Response))
	{
		return;
	}
	Character->SetActorLocation(Nudged, true);
	Broadcast(UWPlatformerTags::Event_CornerCorrect, 0, Nudged, Nudge);
}

// =============================================================================================
// Ledge hang / climb
// =============================================================================================

FVector UUWPlatformerComponent::LedgeToWorld(const FVector& Stored) const
{
	const UPrimitiveComponent* Comp = LedgeComponent.Get();
	return (bLedgeStoredLocal && Comp) ? Comp->GetComponentTransform().TransformPosition(Stored) : Stored;
}

void UUWPlatformerComponent::EnterLedgeHang(const FUWLedgeResult& Ledge, UPrimitiveComponent* InLedgeComponent)
{
	ACharacter* Character = GetCharacter();
	UCharacterMovementComponent* Move = GetMovement();

	CurrentLedge = Ledge;
	LedgeComponent = InLedgeComponent;
	// A movable ledge (moving platform) is followed by storing the spots in its local space.
	bLedgeStoredLocal = InLedgeComponent && InLedgeComponent->Mobility == EComponentMobility::Movable;
	if (bLedgeStoredLocal)
	{
		const FTransform& T = InLedgeComponent->GetComponentTransform();
		LedgeHangStored = T.InverseTransformPosition(Ledge.HangLocation);
		LedgeClimbStored = T.InverseTransformPosition(Ledge.ClimbLocation);
	}
	else
	{
		LedgeHangStored = Ledge.HangLocation;
		LedgeClimbStored = Ledge.ClimbLocation;
	}

	// MOVE_Flying with zero fly speed: no gravity, and stick input cannot move the body.
	Move->MaxFlySpeed = 0.f;
	Move->SetMovementMode(MOVE_Flying);
	Move->StopMovementImmediately();
	Move->GravityScale = BaseGravityScale;
	Character->SetActorLocation(Ledge.HangLocation, false, nullptr, ETeleportType::TeleportPhysics);
	if (ActiveSettings.bLedgeFaceWall)
	{
		Character->SetActorRotation(FRotator(0.0, (-Ledge.WallNormal).Rotation().Yaw, 0.0));
	}

	JumpBuffer.Clear();
	VariableJump.Cancel();
	JumpChain.Reset();
	WallKick.Reset();
	AirJumpsUsed = 0;
	SetMoveTag(FGameplayTag());
	SetState(EUWPlatformerState::LedgeHang);
	Broadcast(UWPlatformerTags::Event_LedgeGrab, 0, Ledge.LedgePoint, Ledge.WallNormal);
}

void UUWPlatformerComponent::TickLedgeHang()
{
	ACharacter* Character = GetCharacter();
	UCharacterMovementComponent* Move = GetMovement();
	if (Move->MovementMode != MOVE_Flying || (bLedgeStoredLocal && !LedgeComponent.IsValid()))
	{
		// Something else took over the movement mode, or the ledge was destroyed: let go.
		ExitLedge(LocalTime, true);
		return;
	}
	Character->SetActorLocation(LedgeToWorld(LedgeHangStored), false, nullptr, ETeleportType::TeleportPhysics);
	Move->Velocity = FVector::ZeroVector;
}

void UUWPlatformerComponent::StartLedgeClimb()
{
	const FVector ClimbTarget = LedgeToWorld(LedgeClimbStored);
	if (!IsCapsuleFree(ClimbTarget))
	{
		// Something moved onto the ledge since the grab; stay hanging.
		return;
	}
	ClimbElapsed = 0.f;
	SetState(EUWPlatformerState::LedgeClimb);
	Broadcast(UWPlatformerTags::Event_LedgeClimb, 0, CurrentLedge.LedgePoint, CurrentLedge.WallNormal);
}

void UUWPlatformerComponent::TickLedgeClimb(float DeltaTime)
{
	ACharacter* Character = GetCharacter();
	UCharacterMovementComponent* Move = GetMovement();
	ClimbElapsed += DeltaTime;
	const float Alpha = FMath::Clamp(ClimbElapsed / ActiveSettings.LedgeClimbDuration, 0.f, 1.f);
	// Both ends are re-resolved every tick, so a climb on a moving platform travels with it.
	const FVector Location = FUWLedgeGeometry::EvaluateClimbPath(LedgeToWorld(LedgeHangStored), LedgeToWorld(LedgeClimbStored), Alpha);
	Character->SetActorLocation(Location, false, nullptr, ETeleportType::TeleportPhysics);
	Move->Velocity = FVector::ZeroVector;

	if (Alpha >= 1.f)
	{
		Move->MaxFlySpeed = BaseMaxFlySpeed;
		Move->SetMovementMode(MOVE_Walking);
		LedgeComponent.Reset();
		// The next step sees the floor and runs the landing (chain, air jumps, Land event).
		bWasGrounded = false;
		SetState(EUWPlatformerState::Airborne);
	}
}

void UUWPlatformerComponent::ExitLedge(double Now, bool bApplyCooldown)
{
	UCharacterMovementComponent* Move = GetMovement();
	Move->MaxFlySpeed = BaseMaxFlySpeed;
	Move->SetMovementMode(MOVE_Falling);
	LedgeComponent.Reset();
	if (bApplyCooldown)
	{
		LedgeRegrabTime = Now + ActiveSettings.LedgeRegrabCooldown;
	}
	bWasGrounded = false;
	Coyote.OnLanded();
	SetState(EUWPlatformerState::Airborne);
	Broadcast(UWPlatformerTags::Event_LedgeDrop, 0, CurrentLedge.LedgePoint, CurrentLedge.WallNormal);
}

// =============================================================================================
// Ground pound
// =============================================================================================

void UUWPlatformerComponent::TickGroundPound(double Now)
{
	UCharacterMovementComponent* Move = GetMovement();
	if (Now < GroundPoundDropTime)
	{
		Move->Velocity = FVector::ZeroVector;
		Move->GravityScale = 0.f;
		return;
	}
	// A constant drop speed reads as a slam; gravity is restored so the landing frame behaves normally.
	Move->GravityScale = BaseGravityScale * ActiveSettings.GravityScaleMultiplier;
	Move->Velocity = FVector(0.0, 0.0, -ActiveSettings.GroundPoundSpeed);
}

// =============================================================================================
// State, tags, events
// =============================================================================================

FGameplayTag UUWPlatformerComponent::GetStateTag(EUWPlatformerState InState)
{
	switch (InState)
	{
	case EUWPlatformerState::Grounded: return UWPlatformerTags::State_Grounded;
	case EUWPlatformerState::Airborne: return UWPlatformerTags::State_Airborne;
	case EUWPlatformerState::WallSlide: return UWPlatformerTags::State_WallSlide;
	case EUWPlatformerState::LedgeHang: return UWPlatformerTags::State_LedgeHang;
	case EUWPlatformerState::LedgeClimb: return UWPlatformerTags::State_LedgeClimb;
	case EUWPlatformerState::GroundPound: return UWPlatformerTags::State_GroundPound;
	default: return FGameplayTag();
	}
}

void UUWPlatformerComponent::SetState(EUWPlatformerState NewState)
{
	if (State == NewState && NotifiedState == NewState)
	{
		return;
	}
	State = NewState;
	OnRep_State();
}

void UUWPlatformerComponent::SetMoveTag(const FGameplayTag& NewMoveTag)
{
	if (MoveTag == NewMoveTag)
	{
		return;
	}
	MoveTag = NewMoveTag;
	RebuildTags();
}

void UUWPlatformerComponent::OnRep_State()
{
	RebuildTags();
	if (NotifiedState != State)
	{
		const EUWPlatformerState Old = NotifiedState;
		NotifiedState = State;
		OnStateChanged.Broadcast(State, Old);
	}
}

void UUWPlatformerComponent::RebuildTags()
{
	StateTags.Reset();
	const FGameplayTag StateTag = GetStateTag(State);
	if (StateTag.IsValid())
	{
		StateTags.AddTag(StateTag);
	}
	if (MoveTag.IsValid() && State != EUWPlatformerState::Grounded && State != EUWPlatformerState::Inactive)
	{
		StateTags.AddTag(MoveTag);
	}
}

void UUWPlatformerComponent::Broadcast(const FGameplayTag& EventTag, int32 Stage, const FVector& Location, const FVector& Direction)
{
	FUWPlatformerEventMessage Message;
	Message.EventTag = EventTag;
	Message.Actor = GetOwner();
	Message.Stage = Stage;
	Message.Location = Location;
	Message.Direction = Direction;
	BroadcastLocal(Message);

	if (GetOwner() && GetOwner()->HasAuthority() && GetNetMode() != NM_Standalone)
	{
		MulticastPlatformerEvent(Message);
	}
}

void UUWPlatformerComponent::BroadcastLocal(const FUWPlatformerEventMessage& Message)
{
	OnPlatformerEvent.Broadcast(Message);
	if (UGameplayMessageSubsystem::HasInstance(this))
	{
		UGameplayMessageSubsystem::Get(this).BroadcastMessage(Message.EventTag, Message);
	}
}

void UUWPlatformerComponent::MulticastPlatformerEvent_Implementation(const FUWPlatformerEventMessage& Message)
{
	// Authority and the owning client computed the event themselves.
	if (!ShouldRunLogic())
	{
		BroadcastLocal(Message);
	}
}

// =============================================================================================
// Lookup
// =============================================================================================

UUWPlatformerComponent* UUWPlatformerComponent::FindPlatformerComponent(const AActor* Actor)
{
	return Actor ? Actor->FindComponentByClass<UUWPlatformerComponent>() : nullptr;
}

UUWPlatformerComponent* UUWPlatformerComponent::FindOrAddPlatformerComponent(ACharacter* Character)
{
	if (!Character)
	{
		return nullptr;
	}
	if (UUWPlatformerComponent* Existing = FindPlatformerComponent(Character))
	{
		return Existing;
	}
	UUWPlatformerComponent* Added = NewObject<UUWPlatformerComponent>(Character, NAME_None, RF_Transient);
	Character->AddInstanceComponent(Added);
	Added->RegisterComponent();
	// RegisterComponent routes BeginPlay when the actor has begun play; an actor that has not will
	// route it from its own BeginPlay. Either way the component enables itself there.
	return Added;
}
