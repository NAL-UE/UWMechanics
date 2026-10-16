// Copyright NALWorlds Team. All Rights Reserved.
//
// Adapted from LockOnTarget (MIT, J1blCblu / Ivan Baktenkov) — see ThirdPartyLicenses/LockOnTarget-J1blCblu-MIT.txt
// (TargetManager: a world-scoped registry so acquisition never iterates every actor in the level).

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "UWTargetingSubsystem.generated.h"

class UUWTargetableComponent;

/**
 * Registry of every UUWTargetableComponent that has begun play in this world. Lock-on
 * acquisition, soft-target queries and the uw.targeting Lua table all read from here.
 * Order is registration order, which keeps candidate ids — and therefore tie-breaks — stable.
 */
UCLASS()
class UWTARGETING_API UUWTargetingSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** Null for worlds without the subsystem (editor preview worlds, null context). */
	static UUWTargetingSubsystem* Get(const UObject* WorldContextObject);

	bool RegisterTargetable(UUWTargetableComponent* Targetable);
	bool UnregisterTargetable(UUWTargetableComponent* Targetable);
	bool IsRegistered(const UUWTargetableComponent* Targetable) const;

	/** Live registered targetables in registration order (stale entries are skipped). */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Targeting")
	TArray<UUWTargetableComponent*> GetTargetables() const;

	int32 GetNumRegistered() const;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void Deinitialize() override;

private:
	TArray<TWeakObjectPtr<UUWTargetableComponent>> Targetables;
};
