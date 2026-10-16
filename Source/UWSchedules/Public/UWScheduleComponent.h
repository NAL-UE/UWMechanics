// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "UWScheduleTypes.h"
#include "UWScheduleComponent.generated.h"

class UUWScheduleAsset;
class UUWScheduleSubsystem;
class AAIController;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FUWOnScheduleActivityChanged, UUWScheduleComponent*, Component,
	FGameplayTag, OldActivity, FGameplayTag, NewActivity);

/** One entry of the override stack: why the schedule is suspended and what to show instead. */
USTRUCT(BlueprintType)
struct UWSCHEDULES_API FUWScheduleOverride
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Schedules")
	int32 Handle = 0;

	/** UW.Schedule.Override.* - who suspended it. */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Schedules")
	FGameplayTag Reason;

	/** Activity reported while this override is on top; empty keeps the current one. */
	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Schedules")
	FGameplayTag Activity;
};

/**
 * Puts an NPC on a timetable.
 *
 * Server-authoritative: the server evaluates and moves; CurrentActivity and the entry index
 * replicate so clients can animate without re-deriving anything. The subsystem decides WHEN a
 * component is evaluated (budgeted round-robin, plus immediately after time jumps); the
 * component decides WHAT that means for its owner.
 *
 * Movement: with an AAIController on the owning pawn, MoveToLocation through navigation;
 * otherwise straight-line travel at TravelSpeed (or instant placement when TravelSpeed is 0).
 * When the NPC is not relevant (no player within RelevanceDistance) or time jumped, it is
 * placed where its schedule says it would be by now - the walk it would have taken,
 * interpolated along a straight segment - instead of being simulated.
 */
UCLASS(ClassGroup = (UWMechanics), BlueprintType, Blueprintable, meta = (BlueprintSpawnableComponent, DisplayName = "UW Schedule"))
class UWSCHEDULES_API UUWScheduleComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UUWScheduleComponent();

	// ---------------- configuration ----------------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "UW Mechanics|Schedules")
	TObjectPtr<UUWScheduleAsset> Schedule;

	/** Walking speed in cm per real second; used for direct movement and for catch-up
	 *  interpolation. 0 = place instantly. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules", meta = (ClampMin = "0.0"))
	float TravelSpeed = 200.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules", meta = (ClampMin = "0.0"))
	float AcceptanceRadius = 50.f;

	/** Beyond this distance from every player pawn the NPC is not simulated, only placed.
	 *  0 = always simulated. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules", meta = (ClampMin = "0.0"))
	float RelevanceDistance = 8000.f;

	/** Use the owner's AAIController when it has one. Off forces direct movement. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules")
	bool bUseAIController = true;

	/** On the first evaluation, place the NPC where its schedule says it is now instead of
	 *  letting it walk there from its spawn point. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Schedules")
	bool bCatchUpOnFirstEvaluation = true;

	UPROPERTY(BlueprintAssignable, Category = "UW Mechanics|Schedules")
	FUWOnScheduleActivityChanged OnActivityChanged;

	// ---------------- API ----------------

	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Schedules")
	void SetSchedule(UUWScheduleAsset* NewSchedule);

	/** Suspend the schedule (conversation, cutscene). Stops movement. Returns a handle for
	 *  PopOverride; overrides stack and the schedule resumes when the last one is popped. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Schedules", meta = (AutoCreateRefTerm = "Activity"))
	int32 PushOverride(FGameplayTag Reason, FGameplayTag Activity);

	/** Remove one override by handle (any position in the stack). Returns false for an
	 *  unknown handle. Popping the last one resumes the schedule from where time now is. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Schedules")
	bool PopOverride(int32 Handle);

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Schedules")
	bool IsOverridden() const { return Overrides.Num() > 0; }

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Schedules")
	FGameplayTag GetCurrentActivity() const { return CurrentActivity; }

	/** What the schedule itself says, ignoring overrides. */
	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Schedules")
	FGameplayTag GetScheduledActivity() const { return ScheduledActivity; }

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Schedules")
	int32 GetCurrentEntryIndex() const { return CurrentEntryIndex; }

	/** Copies the active entry; false when no entry applies. */
	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Schedules")
	bool GetCurrentEntry(FUWScheduleEntry& OutEntry) const;

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Schedules")
	bool GetCurrentDestination(FVector& OutDestination) const;

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Schedules")
	bool IsTraveling() const { return bDirectTravel || bAIMoveIssued; }

	/** True when the last move went through an AAIController. */
	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Schedules")
	bool IsUsingAIController() const { return bAIMoveIssued; }

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Schedules")
	bool IsRelevantForSimulation() const;

	/** Where the owner started; the fallback origin for catch-up. */
	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Schedules")
	FVector GetHomeLocation() const { return HomeLocation; }

	/**
	 * Evaluate against a clock and flags. Normally called by the subsystem; public so tools
	 * and tests can drive it directly. bForceCatchUp places the owner where the schedule
	 * says it would be by now (after a skip).
	 */
	void EvaluateSchedule(const FUWCycleClock& Clock, const FUWWorldFlags& Flags, bool bForceCatchUp);

	/** Subsystem bookkeeping: set when something changed that warrants evaluation soon. */
	bool bScheduleDirty = true;

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION()
	void OnRep_CurrentActivity(FGameplayTag OldActivity);

private:
	UUWScheduleSubsystem* GetScheduleSubsystem() const;
	AAIController* GetOwnerAIController() const;
	void CaptureHomeIfNeeded();
	void SetActivity(FGameplayTag NewActivity);
	bool ResolveEntryDestination(int32 EntryIndex, FVector& OutLocation) const;
	void PlaceAtCatchUp(const FUWCycleClock& Clock, const FUWWorldFlags& Flags, const FUWScheduleMatch& Match);
	void StartMoveTo(const FVector& Destination);
	void StopMoving();

	UPROPERTY(ReplicatedUsing = OnRep_CurrentActivity)
	FGameplayTag CurrentActivity;

	UPROPERTY(Replicated)
	int32 CurrentEntryIndex = INDEX_NONE;

	FGameplayTag ScheduledActivity;

	UPROPERTY()
	TArray<FUWScheduleOverride> Overrides;

	int32 NextOverrideHandle = 1;

	FVector CurrentDestination = FVector::ZeroVector;
	bool bHasDestination = false;

	FVector HomeLocation = FVector::ZeroVector;
	bool bHomeCaptured = false;

	bool bEvaluatedOnce = false;
	/** Set by PopOverride / SetSchedule so the next evaluation re-issues movement even when
	 *  the entry did not change. */
	bool bNeedsMoveReissue = false;

	bool bDirectTravel = false;
	bool bAIMoveIssued = false;
};
