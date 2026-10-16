// Copyright NALWorlds Team. All Rights Reserved.

#include "UWPlatformerProfile.h"

#include "UObject/Package.h"

namespace UWPlatformerPresets
{
	const FName Classic3D(TEXT("Classic3D"));
	const FName Precision2D(TEXT("Precision2D"));
	const FName Floaty(TEXT("Floaty"));

	/**
	 * Heavy 3D-mascot feel. Gravity x2 (1960 cm/s^2) with chain speeds 1000/1250/1550 gives apexes
	 * of roughly 2.6 m, 4.0 m and 6.1 m for a 1.8 m capsule: each stage reads as clearly bigger.
	 */
	FUWPlatformerSettings MakeClassic3D()
	{
		FUWPlatformerSettings S;
		S.GravityScaleMultiplier = 2.f;
		S.bOverrideAirControl = true;
		S.AirControl = 0.6f;
		S.JumpVelocity = 1000.f;
		S.bCoyoteTime = true;
		S.CoyoteTime = 0.1f;
		S.bJumpBuffer = true;
		S.JumpBufferTime = 0.12f;
		S.bVariableJumpHeight = true;
		S.JumpCutFactor = 0.55f;
		S.MinJumpHoldTime = 0.08f;
		S.bApexHang = true;
		S.ApexVelocityThreshold = 100.f;
		S.ApexGravityMultiplier = 0.7f;
		S.bApexHangRequiresHeld = false;
		S.FallGravityMultiplier = 1.25f;
		S.bFallSpeedCap = true;
		S.MaxFallSpeed = 2600.f;
		S.bFastFall = false;
		S.bJumpChain = true;
		S.JumpChainWindow = 0.2f;
		S.JumpChainMinGroundSpeed = 300.f;
		S.JumpChainVelocities = { 1000.f, 1250.f, 1550.f };
		S.MaxAirJumps = 0;
		S.bWallKick = true;
		S.WallKickWindow = 0.15f;
		S.WallKickUpVelocity = 1250.f;
		S.WallKickMinAwaySpeed = 450.f;
		S.WallKickMinHorizontalSpeed = 600.f;
		S.WallKickMinIncomingSpeed = 200.f;
		S.WallKickLockout = 0.2f;
		S.bWallKickRestoresAirJumps = true;
		S.bWallSlide = false;
		S.bLedgeGrab = true;
		S.LedgeMaxSlopeAngle = 30.f;
		S.LedgeMaxUpSpeedToGrab = 100.f;
		S.bLedgeJumpClimbs = true;
		S.bGroundPound = true;
		S.GroundPoundHangTime = 0.25f;
		S.GroundPoundSpeed = 2800.f;
		S.bLongJump = true;
		S.LongJumpMinGroundSpeed = 400.f;
		S.LongJumpHorizontalSpeed = 1400.f;
		S.LongJumpVelocity = 750.f;
		S.bCornerCorrection = true;
		S.CornerCorrectionMaxNudge = 15.f;
		S.bInheritPlatformVelocity = true;
		return S;
	}

	/** Tight 2D precision feel: short windows, strong cut, heavy fall, wall slide + kick. */
	FUWPlatformerSettings MakePrecision2D()
	{
		FUWPlatformerSettings S;
		S.GravityScaleMultiplier = 2.5f;
		S.bOverrideAirControl = true;
		S.AirControl = 1.f;
		S.JumpVelocity = 1100.f;
		S.bCoyoteTime = true;
		S.CoyoteTime = 0.1f;
		S.bJumpBuffer = true;
		S.JumpBufferTime = 0.1f;
		S.bVariableJumpHeight = true;
		S.JumpCutFactor = 0.4f;
		S.MinJumpHoldTime = 0.05f;
		S.bApexHang = true;
		S.ApexVelocityThreshold = 150.f;
		S.ApexGravityMultiplier = 0.5f;
		S.bApexHangRequiresHeld = true;
		S.FallGravityMultiplier = 1.5f;
		S.bFallSpeedCap = true;
		S.MaxFallSpeed = 1600.f;
		S.bFastFall = true;
		S.FastFallGravityMultiplier = 2.f;
		S.FastFallMaxSpeed = 2400.f;
		S.bJumpChain = false;
		S.MaxAirJumps = 0;
		S.bWallKick = true;
		S.WallKickWindow = 0.1f;
		S.WallKickUpVelocity = 1000.f;
		S.WallKickMinAwaySpeed = 600.f;
		S.WallKickMinHorizontalSpeed = 600.f;
		S.WallKickMinIncomingSpeed = 0.f;
		S.WallKickLockout = 0.15f;
		S.bWallKickRestoresAirJumps = true;
		S.bWallSlide = true;
		S.WallSlideMaxFallSpeed = 300.f;
		S.bWallSlideRequiresInput = true;
		S.bLedgeGrab = false;
		S.bGroundPound = false;
		S.bLongJump = false;
		S.bCornerCorrection = true;
		S.CornerCorrectionMaxNudge = 20.f;
		S.bInheritPlatformVelocity = true;
		return S;
	}

	/** Low gravity, long apex hang, two air jumps, wide windows. */
	FUWPlatformerSettings MakeFloaty()
	{
		FUWPlatformerSettings S;
		S.GravityScaleMultiplier = 0.7f;
		S.bOverrideAirControl = true;
		S.AirControl = 0.8f;
		S.JumpVelocity = 600.f;
		S.bCoyoteTime = true;
		S.CoyoteTime = 0.2f;
		S.bJumpBuffer = true;
		S.JumpBufferTime = 0.2f;
		S.bVariableJumpHeight = true;
		S.JumpCutFactor = 0.6f;
		S.MinJumpHoldTime = 0.1f;
		S.bApexHang = true;
		S.ApexVelocityThreshold = 200.f;
		S.ApexGravityMultiplier = 0.35f;
		S.bApexHangRequiresHeld = false;
		S.FallGravityMultiplier = 1.f;
		S.bFallSpeedCap = true;
		S.MaxFallSpeed = 900.f;
		S.bFastFall = false;
		S.bJumpChain = false;
		S.MaxAirJumps = 2;
		S.AirJumpVelocity = 550.f;
		S.bWallKick = true;
		S.WallKickWindow = 0.25f;
		S.WallKickUpVelocity = 650.f;
		S.WallKickMinAwaySpeed = 350.f;
		S.WallKickMinHorizontalSpeed = 400.f;
		S.WallKickLockout = 0.25f;
		S.bWallKickRestoresAirJumps = true;
		S.bWallSlide = true;
		S.WallSlideMaxFallSpeed = 200.f;
		S.bWallSlideRequiresInput = false;
		S.bLedgeGrab = true;
		S.LedgeMaxUpSpeedToGrab = 200.f;
		S.bGroundPound = false;
		S.bLongJump = false;
		S.bCornerCorrection = true;
		S.CornerCorrectionMaxNudge = 25.f;
		S.bInheritPlatformVelocity = true;
		return S;
	}
}

void UUWPlatformerProfile::LoadPreset()
{
	FUWPlatformerSettings Loaded;
	if (MakePreset(PresetToLoad, Loaded))
	{
		Modify();
		Settings = Loaded;
	}
}

TArray<FName> UUWPlatformerProfile::GetPresetNames()
{
	return { UWPlatformerPresets::Classic3D, UWPlatformerPresets::Precision2D, UWPlatformerPresets::Floaty };
}

bool UUWPlatformerProfile::MakePreset(FName PresetName, FUWPlatformerSettings& OutSettings)
{
	// FName comparison is case-insensitive, which is what a Lua caller typing "floaty" expects.
	FUWPlatformerSettings Result;
	if (PresetName == UWPlatformerPresets::Classic3D)
	{
		Result = UWPlatformerPresets::MakeClassic3D();
	}
	else if (PresetName == UWPlatformerPresets::Precision2D)
	{
		Result = UWPlatformerPresets::MakePrecision2D();
	}
	else if (PresetName == UWPlatformerPresets::Floaty)
	{
		Result = UWPlatformerPresets::MakeFloaty();
	}
	else
	{
		return false;
	}
	Result.Sanitize();
	OutSettings = Result;
	return true;
}

UUWPlatformerProfile* UUWPlatformerProfile::CreatePresetProfile(FName PresetName, UObject* Outer)
{
	FUWPlatformerSettings Preset;
	if (!MakePreset(PresetName, Preset))
	{
		return nullptr;
	}
	UUWPlatformerProfile* Profile = NewObject<UUWPlatformerProfile>(Outer ? Outer : GetTransientPackage());
	Profile->Settings = Preset;
	Profile->PresetToLoad = PresetName;
	return Profile;
}
