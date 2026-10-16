// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "UWFighterTypes.h"
#include "UWFighterMatchSubsystem.generated.h"

class AUWBlastZone;
class UUWFighterComponent;
class UUWFighterRuleset;
struct FUWFighterRules;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FUWOnFighterMatchEnded, AActor*, Winner);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FUWOnFighterMatchKO, AActor*, Victim, AActor*, Killer, int32, StocksRemaining);

/**
 * Per-world referee for platform-fighter matches: who is fighting, stocks or time, who won.
 *
 * Fighters and blast zones register themselves on BeginPlay. KOs and match results go out on
 * the GameplayMessageSubsystem (UW.Fighter.Message.KO / MatchStart / MatchEnd) when a game
 * instance provides one, and always on this subsystem's delegates.
 *
 * Also owns the `uw.fighter` Lua table for the AI Editor.
 */
UCLASS()
class UWPLATFORMFIGHTER_API UUWFighterMatchSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	// USubsystem
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// FTickableGameObject
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override { return bMatchActive && TimeLimitSeconds > 0.f; }

	/** Ruleset for fighters that have none of their own. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|PlatformFighter")
	TObjectPtr<UUWFighterRuleset> DefaultRuleset;

	UPROPERTY(BlueprintAssignable, Category = "UW Mechanics|PlatformFighter")
	FUWOnFighterMatchEnded OnMatchEnded;

	UPROPERTY(BlueprintAssignable, Category = "UW Mechanics|PlatformFighter")
	FUWOnFighterMatchKO OnFighterKO;

	// ---------------- Registration ----------------

	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|PlatformFighter")
	void RegisterFighter(UUWFighterComponent* Fighter);

	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|PlatformFighter")
	void UnregisterFighter(UUWFighterComponent* Fighter);

	void RegisterBlastZone(AUWBlastZone* Zone);
	void UnregisterBlastZone(AUWBlastZone* Zone);

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|PlatformFighter")
	TArray<UUWFighterComponent*> GetFighters() const;

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|PlatformFighter")
	bool IsOneVsOne() const;

	// ---------------- Match flow ----------------

	/**
	 * Starts a match with every registered fighter.
	 * @param StocksPerFighter  > 0: stock match. <= 0: time match with infinite stocks.
	 * @param InTimeLimitSeconds > 0: time limit (the tiebreak in a stock match). A time match
	 *                          needs one.
	 * @return false if there are no fighters or neither a stock count nor a time limit.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "UW Mechanics|PlatformFighter")
	bool StartMatch(int32 StocksPerFighter, float InTimeLimitSeconds);

	/** Advances the match clock (Tick calls this; tests and lockstep call it directly). */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|PlatformFighter")
	void AdvanceMatchTime(float DeltaSeconds);

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|PlatformFighter")
	bool IsMatchActive() const { return bMatchActive; }

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|PlatformFighter")
	EUWFighterMatchMode GetMatchMode() const { return Mode; }

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|PlatformFighter")
	float GetTimeRemaining() const { return TimeRemaining; }

	/** Null until a match ends with a winner (and after a draw). */
	UFUNCTION(BlueprintPure, Category = "UW Mechanics|PlatformFighter")
	AActor* GetWinner() const { return Winner.Get(); }

	/** KOs minus falls — the time-mode score. */
	UFUNCTION(BlueprintPure, Category = "UW Mechanics|PlatformFighter")
	static int32 GetScore(const UUWFighterComponent* Fighter);

	// ---------------- Called by fighters ----------------

	void NotifyFighterKO(UUWFighterComponent* Victim, AActor* Killer);
	void NotifyFighterHit(UUWFighterComponent* Victim, AActor* Attacker, const FUWHitResult& Result);

	/** Picks the registered respawn point farthest from the other fighters still in play. */
	bool GetRespawnLocation(const UUWFighterComponent* Fighter, FVector& OutLocation) const;

	/** The ruleset in effect for fighters without their own, or null for the built-in default. */
	const FUWFighterRules* GetRulesOverride() const;

private:
	void CheckStockWinner();
	void EndMatchOnTime();
	void EndMatch(AActor* InWinner);
	void Broadcast(const struct FGameplayTag& Channel, const FUWFighterMatchMessage& Message) const;

	TArray<TWeakObjectPtr<UUWFighterComponent>> Fighters;
	TArray<TWeakObjectPtr<AUWBlastZone>> BlastZones;

	bool bMatchActive = false;
	EUWFighterMatchMode Mode = EUWFighterMatchMode::Stock;
	float TimeLimitSeconds = 0.f;
	float TimeRemaining = 0.f;
	TWeakObjectPtr<AActor> Winner;
};
