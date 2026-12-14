// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "UWProcessorSubsystem.generated.h"

class FUWProcLuaExtension;

/** Keeps `uw.proc` registered while a game runs, and offers program checks to Blueprints. */
UCLASS()
class UWPROCESSOR_API UUWProcessorSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Assemble without running. OutError is "line N: message" for the first problem. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Processor")
	bool CheckProgram(const FString& Source, int32& OutInstructionCount, FString& OutError) const;

private:
	TSharedPtr<FUWProcLuaExtension> LuaExtension;
};
