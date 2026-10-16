// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Math/RandomStream.h"
#include "Subsystems/WorldSubsystem.h"
#include "UWCatchUpModel.h"
#include "UWRaceProgress.h"
#include "UWRaceStateMachine.h"
#include "UWRaceTypes.h"
#include "UWRaceSubsystem.generated.h"

class AUWItemBox;
class AUWRaceHazard;
class AUWRaceStateActor;
class AUWRaceTrack;
class IUWRaceVehicle;
class UUWRaceItemTable;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FUWOnRaceStateChanged, EUWRaceState, OldState, EUWRaceState, NewState);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FUWOnRaceLapCompleted, const FUWRaceLapMessage&, Message);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FUWOnRacePositionChanged, const FUWRacePositionMessage&, Message);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FUWOnRacerFinished, const FUWRaceFinishedMessage&, Message);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FUWOnRaceItemEvent, const FUWRaceItemMessage&, Message);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FUWOnRaceHit, const FUWRaceHitMessage&, Message);

DECLARE_MULTICAST_DELEGATE_TwoParams(FUWOnRaceStateChangedNative, EUWRaceState /*Old*/, EUWRaceState /*New*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FUWOnRaceLapCompletedNative, const FUWRaceLapMessage&);
DECLARE_MULTICAST_DELEGATE_OneParam(FUWOnRacerFinishedNative, const FUWRaceFinishedMessage&);

/** Server-side bookkeeping for one racer. */
USTRUCT()
struct UWRACING_API FUWRaceParticipant
{
	GENERATED_BODY()

	UPROPERTY()
	TWeakObjectPtr<AActor> Actor;

	FString DisplayName;
	int32 Id = 0;
	bool bIsAI = false;

	FUWLapTracker Tracker;
	FUWWrongWayDetector WrongWay;

	int32 Position = 0;
	bool bFinished = false;
	bool bDNF = false;
	float FinishTime = 0.0f;
	float LapStartTime = 0.0f;
	TArray<float> LapTimes;

	FGameplayTag HeldItem;
	int32 HeldUses = 0;
	float HeldTime = 0.0f;
	float ShieldRemaining = 0.0f;

	FVector LastLocation = FVector::ZeroVector;
	bool bHasLastLocation = false;
	float TravelSpeed = 0.0f;
	float LastLateral = 0.0f;
	float CatchUpMultiplier = 1.0f;

	bool IsDone() const { return bFinished || bDNF; }
	float GetBestLap() const;
};

/** A Seeker in flight. */
struct FUWPendingSeeker
{
	TWeakObjectPtr<AActor> Instigator;
	TWeakObjectPtr<AActor> Target;
	FGameplayTag Item;
	float TimeRemaining = 0.0f;
};

/**
 * Runs one race per world: participants, laps, live positions, items, catch-up and results.
 *
 * Server authoritative. All counting happens in StepRace on the authority (Tick forwards to it);
 * clients read the replicated AUWRaceStateActor the server spawns, through the same getters.
 *
 *   CreateRace(Track, Laps) -> AddParticipant(...) x N -> StartRace()
 *   Setup -> Countdown (inputs locked) -> Racing -> Finished (all finished or DNF)
 *
 * Every notable event goes out three ways: a UW.Racing.Message.* GameplayMessageSubsystem
 * broadcast (when a game instance has the router), a BlueprintAssignable delegate, and - for
 * laps, finishes and state - a native delegate for C++ listeners such as the ghost recorder.
 */
UCLASS()
class UWRACING_API UUWRaceSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	// USubsystem / FTickableGameObject
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override;

	// ---------------- Setup ----------------

	/** Starts a fresh race definition on Track (clears participants). Laps <= 0 uses the
	 *  track's own lap count. Refused while a race is counting down or running. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Racing")
	bool CreateRace(AUWRaceTrack* Track, int32 Laps = 0);

	/** Adds any actor (human or AI). A participant without an IUWRaceVehicle gets a
	 *  UUWPawnRaceVehicleComponent when bAutoAddVehicleAdapter is set. Setup only. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Racing")
	bool AddParticipant(AActor* Racer, bool bIsAI, const FString& DisplayName = TEXT(""));

	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Racing")
	bool RemoveParticipant(AActor* Racer);

	/** Places racers on the grid (optional), locks their input and starts the countdown. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Racing")
	bool StartRace(bool bPlaceOnGrid = true);

	/** Ends the race now: everyone unfinished is DNF, state becomes Finished. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Racing")
	bool AbortRace();

	/** Back to Setup with the same track and participants; hazards cleared. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Racing")
	void ResetRace();

	/** One simulation step on the authority. Public so a harness can step a world that is not
	 *  ticking; Tick calls it with the frame delta. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Racing")
	void StepRace(float DeltaSeconds);

	// ---------------- Queries (work on clients through the replicated state actor) ----------------

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	EUWRaceState GetRaceState() const;

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	float GetRaceTime() const;

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	float GetCountdownRemaining() const;

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	int32 GetTotalLaps() const;

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	AUWRaceTrack* GetTrack() const { return Track.Get(); }

	/** Leader first. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Racing")
	TArray<FUWRaceStandingEntry> GetStandings() const;

	/** Classification in finishing order; live order while racing. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Racing")
	TArray<FUWRaceResult> GetResults() const;

	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Racing")
	bool GetStanding(AActor* Racer, FUWRaceStandingEntry& OutEntry) const;

	/** 0 when not a participant. */
	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	int32 GetPosition(AActor* Racer) const;

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	int32 GetNumParticipants() const { return Participants.Num(); }

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	bool IsParticipant(AActor* Racer) const { return FindParticipant(Racer) != nullptr; }

	/** Race distance (cm) of Racer; 0 when not a participant. */
	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	float GetRaceDistance(AActor* Racer) const;

	/** The racer one position ahead / behind, or null. */
	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	AActor* GetRacerAhead(AActor* Racer) const;

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	AActor* GetRacerBehind(AActor* Racer) const;

	/** Last catch-up multiplier applied to Racer (1 when none). */
	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	float GetCatchUpMultiplier(AActor* Racer) const;

	/** Whole race as JSON (state, clock, standings) - the Lua/AI Editor view. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Racing")
	FString StandingsToJson() const;

	// ---------------- Items ----------------

	/** Puts Item in Racer's slot (replacing what was held). Uses <= 0 takes the table's count. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Racing")
	bool GiveItem(AActor* Racer, FGameplayTag Item, int32 Uses = 0);

	/** Uses the held item. False when nothing is held or the race is not running. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Racing")
	bool UseItem(AActor* Racer);

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	FGameplayTag GetHeldItem(AActor* Racer) const;

	/** Seconds the current item has been held. */
	float GetHeldItemTime(AActor* Racer) const;

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	bool IsShielded(AActor* Racer) const;

	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Racing")
	UUWRaceItemTable* GetItemTable();

	void RegisterItemBox(AUWItemBox* Box);
	void UnregisterItemBox(AUWItemBox* Box);

	// ---------------- Catch-up ----------------

	/** Convenience for designers and Lua: toggles AI catch-up (and optionally human catch-up)
	 *  and sets its strength. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Racing")
	void SetCatchUp(bool bEnabled, float Strength, bool bAlsoHumans = false);

	// ---------------- Replication plumbing ----------------

	void SetReplicatedStateActor(AUWRaceStateActor* InActor);
	AUWRaceStateActor* GetStateActor() const { return StateActor.Get(); }

	// ---------------- Configuration ----------------

	/** Item odds; a default table is created on first use when unset. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	TObjectPtr<UUWRaceItemTable> ItemTable;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	FUWCatchUpSettings AICatchUp = FUWCatchUpSettings::MakeAIDefault();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	FUWCatchUpSettings HumanCatchUp = FUWCatchUpSettings::MakeHumanDefault();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float CountdownSeconds = 3.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float DNFTimeoutAfterFirstFinish = 30.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float MaxRaceTime = 0.0f;

	/** Seeds item rolls; the same seed and inputs replay the same items. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	int32 RandomSeed = 1337;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	bool bAutoAddVehicleAdapter = true;

	/** Height above the track centre line at which racers are placed on the grid. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float GridSpawnHeight = 100.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing|Items")
	float BoostMultiplier = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing|Items")
	float BoostDuration = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing|Items")
	float ShieldDuration = 8.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing|Items")
	float SpinOutDuration = 1.2f;

	/** Seeker travel speed along the track, cm/s. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing|Items")
	float SeekerSpeed = 6000.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing|Items")
	float StormMultiplier = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing|Items")
	float StormDuration = 3.0f;

	/** Dropped hazards are spawned this far behind the racer. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing|Items")
	float HazardDropDistance = 350.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing|Items")
	TSubclassOf<AUWRaceHazard> HazardClass;

	// ---------------- Events ----------------

	UPROPERTY(BlueprintAssignable, Category = "UW Mechanics|Racing")
	FUWOnRaceStateChanged OnRaceStateChanged;

	UPROPERTY(BlueprintAssignable, Category = "UW Mechanics|Racing")
	FUWOnRaceLapCompleted OnLapCompleted;

	UPROPERTY(BlueprintAssignable, Category = "UW Mechanics|Racing")
	FUWOnRacePositionChanged OnPositionChanged;

	UPROPERTY(BlueprintAssignable, Category = "UW Mechanics|Racing")
	FUWOnRacerFinished OnRacerFinished;

	UPROPERTY(BlueprintAssignable, Category = "UW Mechanics|Racing")
	FUWOnRaceItemEvent OnItemPickedUp;

	UPROPERTY(BlueprintAssignable, Category = "UW Mechanics|Racing")
	FUWOnRaceItemEvent OnItemUsed;

	UPROPERTY(BlueprintAssignable, Category = "UW Mechanics|Racing")
	FUWOnRaceHit OnRacerHit;

	FUWOnRaceStateChangedNative OnRaceStateChangedNative;
	FUWOnRaceLapCompletedNative OnLapCompletedNative;
	FUWOnRacerFinishedNative OnRacerFinishedNative;

	/** Gates of the running race (valid after StartRace). */
	const FUWRaceGateSet& GetGateSet() const { return Gates; }

	/** Hazards currently on track (server). */
	int32 GetNumActiveHazards() const { return Hazards.Num(); }

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	bool HasRaceAuthority() const;
	FUWRaceParticipant* FindParticipant(const AActor* Racer);
	const FUWRaceParticipant* FindParticipant(const AActor* Racer) const;
	const FUWRaceParticipant* FindByPosition(int32 Position) const;
	IUWRaceVehicle* GetVehicle(const FUWRaceParticipant& P) const;

	void SetState(EUWRaceState NewState);
	void EnterRacing();
	void UpdateParticipants(float DeltaSeconds, TArray<int32>& OutNewlyFinished);
	void UpdateRanking(bool bBroadcast);
	void ApplyCatchUp();
	void UpdateItems(float DeltaSeconds);
	void MarkDNF(FUWRaceParticipant& P);
	void FinishRace();
	void SyncStateActor();
	void EnsureStateActor();
	void ClearHazards();
	void ScanItemBoxes();
	void HitRacer(FUWRaceParticipant& Victim, AActor* Instigator, FGameplayTag Item, TFunctionRef<void(IUWRaceVehicle&)> Effect);
	FUWRaceStandingEntry MakeEntry(const FUWRaceParticipant& P) const;

	template <typename TMessage>
	void BroadcastMessage(const FGameplayTag& Channel, const TMessage& Message) const;

	TWeakObjectPtr<AUWRaceTrack> Track;
	int32 LapsOverride = 0;
	int32 TotalLaps = 0;
	int32 NextParticipantId = 0;

	FUWRaceGateSet Gates;
	FUWRaceStateMachine Machine;
	EUWRaceState AnnouncedState = EUWRaceState::Setup;
	FRandomStream Stream;

	UPROPERTY()
	TArray<FUWRaceParticipant> Participants;

	UPROPERTY()
	TArray<TWeakObjectPtr<AUWItemBox>> ItemBoxes;

	UPROPERTY()
	TArray<TObjectPtr<AUWRaceHazard>> Hazards;

	TArray<FUWPendingSeeker> Seekers;

	UPROPERTY()
	TWeakObjectPtr<AUWRaceStateActor> StateActor;
};
