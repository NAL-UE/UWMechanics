// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "UWPlatformerTypes.h"
#include "UWPlatformerProfile.generated.h"

/**
 * A platformer "feel": every feature toggle and number in one asset. Three presets ship in code
 * (the plugin carries no content), and a designer makes an asset from one with LoadPreset.
 *
 *   Classic3D    - heavy 3D-mascot feel: single/double/triple jump chain, wall kick, ledge grab,
 *                  ground pound, long jump, no air jumps, no wall slide.
 *   Precision2D  - tight 2D precision feel: short coyote/buffer, strong jump cut, fast fall, wall
 *                  slide + wall kick, corner correction; no chain, no ledge grab.
 *   Floaty       - low gravity, long apex hang, two air jumps, wall slide and kick, generous windows.
 */
UCLASS(BlueprintType)
class UWPLATFORMER_API UUWPlatformerProfile : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Platformer", meta = (ShowOnlyInnerProperties))
	FUWPlatformerSettings Settings;

	/** Preset applied by LoadPreset (CallInEditor button). */
	UPROPERTY(EditAnywhere, Category = "UW Mechanics|Platformer", meta = (GetOptions = "GetPresetNamesForPicker"))
	FName PresetToLoad = TEXT("Classic3D");

	/** Overwrite Settings with PresetToLoad. */
	UFUNCTION(CallInEditor, Category = "UW Mechanics|Platformer")
	void LoadPreset();

	/** Names of the built-in presets, in a stable order. */
	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Platformer")
	static TArray<FName> GetPresetNames();

	/** Built-in preset values. @return false (and leaves OutSettings untouched) for an unknown name; case-insensitive. */
	static bool MakePreset(FName PresetName, FUWPlatformerSettings& OutSettings);

	/** Blueprint form of MakePreset. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Platformer", meta = (DisplayName = "Make Platformer Preset"))
	static bool K2_MakePreset(FName PresetName, FUWPlatformerSettings& OutSettings) { return MakePreset(PresetName, OutSettings); }

	/** A transient profile asset holding a preset, for code paths that want an asset. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Platformer")
	static UUWPlatformerProfile* CreatePresetProfile(FName PresetName, UObject* Outer = nullptr);

private:
	UFUNCTION()
	static TArray<FName> GetPresetNamesForPicker() { return GetPresetNames(); }
};
