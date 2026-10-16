// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagAssetInterface.h"
#include "GameplayTagContainer.h"
#include "UWPlatformerLogic.h"
#include "UWPlatformerTypes.h"
#include "UWPlatformerComponent.generated.h"

class ACharacter;
class UCharacterMovementComponent;
class UPrimitiveComponent;
class UUWPlatformerProfile;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FUWPlatformerEventSignature, const FUWPlatformerEventMessage&, Message);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FUWPlatformerStateChangedSignature, EUWPlatformerState, NewState, EUWPlatformerState, OldState);

/**
 * Platformer feel for any ACharacter, layered on top of its existing UCharacterMovementComponent
 * (including ALS's UAlsCharacterMovementComponent) through public APIs only: Velocity, GravityScale,
 * AirControl, MaxFlySpeed, SetMovementMode. Every value it changes is captured on enable and
 * restored on disable, so removing the component leaves the character exactly as it was.
 *
 * Input: route the jump button to RequestJump/ReleaseJump instead of ACharacter::Jump/StopJumping
 * (the component performs ground jumps itself; ALS's Jump() refuses mid-air jumps, so going through
 * it would break air jumps and wall kicks). Optional: SetCrouchHeld (long jump modifier, ledge drop),
 * SetFastFallHeld, RequestGroundPound.
 *
 * Ticks before the movement component (tick prerequisite), so a jump requested this frame is
 * integrated this frame.
 *
 * Network: runs on the authority and on the owning client; input calls are mirrored to the server
 * by reliable RPCs and state replicates to simulated proxies. A listen-server host is exact; a
 * remote client predicts the same logic but its velocity edits are not part of the movement
 * component's saved moves, so under latency the server may correct it (see docs/UWPLATFORMER.md).
 */
UCLASS(ClassGroup = (UWMechanics), BlueprintType, meta = (BlueprintSpawnableComponent, DisplayName = "UW Platformer"))
class UWPLATFORMER_API UUWPlatformerComponent : public UActorComponent, public IGameplayTagAssetInterface
{
	GENERATED_BODY()

public:
	UUWPlatformerComponent();

	// ---------------- Configuration ----------------

	/** Asset that defines the feel. When null, PresetName is used. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, ReplicatedUsing = OnRep_Config, Category = "UW Mechanics|Platformer")
	TObjectPtr<UUWPlatformerProfile> Profile;

	/** Built-in preset used when Profile is null ("Classic3D", "Precision2D", "Floaty"). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, ReplicatedUsing = OnRep_Config, Category = "UW Mechanics|Platformer")
	FName PresetName = TEXT("Classic3D");

	/** The settings in effect: profile/preset plus overrides, sanitized. Read-only; change it with SetParam. */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category = "UW Mechanics|Platformer")
	FUWPlatformerSettings ActiveSettings;

	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Platformer")
	void SetProfile(UUWPlatformerProfile* NewProfile);

	/** Switch to a built-in preset (clears Profile and overrides). @return false for an unknown name. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Platformer")
	bool ApplyPreset(FName NewPresetName);

	/**
	 * Override one FUWPlatformerSettings field by name (case-insensitive), e.g. ("MaxAirJumps", "2").
	 * Replicated to clients. @return false, with OutError, for an unknown field or an unparsable value.
	 */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Platformer")
	bool SetParam(FName ParamName, const FString& Value, FString& OutError);

	/** Current value of a settings field in UE text form. */
	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Platformer")
	bool GetParam(FName ParamName, FString& OutValue) const;

	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Platformer")
	void ClearParamOverrides();

	const TArray<FUWPlatformerParamOverride>& GetParamOverrides() const { return ParamOverrides; }

	// ---------------- Input ----------------

	/** Jump button pressed. Jumps now if possible, otherwise buffers the press. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Platformer|Input")
	void RequestJump();

	/** Jump button released (variable jump height). */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Platformer|Input")
	void ReleaseJump();

	/** Crouch held: turns a running jump into a long jump; pressing it while hanging drops from the ledge. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Platformer|Input")
	void SetCrouchHeld(bool bHeld);

	/** Down held in the air (when the profile enables fast fall). */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Platformer|Input")
	void SetFastFallHeld(bool bHeld);

	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Platformer|Input")
	void RequestGroundPound();

	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Platformer|Input")
	void RequestLedgeDrop();

	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Platformer|Input")
	void RequestLedgeClimb();

	// ---------------- Enable / state ----------------

	/** Turns the layer on or off; off restores every movement value it changed. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Platformer")
	void SetPlatformerEnabled(bool bEnable);

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Platformer")
	bool IsPlatformerEnabled() const { return bRuntimeEnabled; }

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Platformer")
	EUWPlatformerState GetPlatformerState() const { return State; }

	/** Current UW.Platformer.State.* tag plus the UW.Platformer.Move.* tag of the airborne motion, if any. */
	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Platformer")
	FGameplayTagContainer GetStateTags() const { return StateTags; }

	/** Chain stage of the last ground jump (0-based), or -1. */
	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Platformer")
	int32 GetJumpStage() const { return JumpChain.GetLastStage(); }

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Platformer")
	int32 GetAirJumpsUsed() const { return AirJumpsUsed; }

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Platformer")
	FGameplayTag GetMoveTag() const { return MoveTag; }

	/** Values captured on enable (what disable restores). Exposed for tests and debugging. */
	float GetBaseGravityScale() const { return BaseGravityScale; }

	/** The platformer's own clock (sum of stepped delta times). */
	double GetLocalTime() const { return LocalTime; }

	/** The tag for a state (empty for Inactive). */
	static FGameplayTag GetStateTag(EUWPlatformerState InState);

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Platformer", meta = (DefaultToSelf = "Actor"))
	static UUWPlatformerComponent* FindPlatformerComponent(const AActor* Actor);

	/** Finds the component or adds (and registers) one, which then enables itself. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Platformer")
	static UUWPlatformerComponent* FindOrAddPlatformerComponent(ACharacter* Character);

	/** One platformer step. TickComponent calls this; tests call it directly in worlds that do not tick. */
	void StepPlatformer(float DeltaTime);

	// ---------------- Settings reflection (shared by SetParam and the Lua surface) ----------------

	static FProperty* FindSettingsProperty(FName ParamName);
	static bool ImportSettingsValue(FUWPlatformerSettings& Settings, FName ParamName, const FString& Value, FString* OutError = nullptr);
	static bool ExportSettingsValue(const FUWPlatformerSettings& Settings, FName ParamName, FString& OutValue);
	static TArray<FString> GetSettingsParamNames();

	// ---------------- Events ----------------

	/** Every one-shot event (jump, wall kick, ledge grab...). The same payload goes out as a GameplayMessage on its EventTag. */
	UPROPERTY(BlueprintAssignable, Category = "UW Mechanics|Platformer")
	FUWPlatformerEventSignature OnPlatformerEvent;

	UPROPERTY(BlueprintAssignable, Category = "UW Mechanics|Platformer")
	FUWPlatformerStateChangedSignature OnStateChanged;

	// IGameplayTagAssetInterface
	virtual void GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const override { TagContainer.AppendTags(StateTags); }

	// UActorComponent
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Activate(bool bReset = false) override;
	virtual void Deactivate() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	UPROPERTY(ReplicatedUsing = OnRep_Config)
	TArray<FUWPlatformerParamOverride> ParamOverrides;

	/** Replicated to everyone but the owner, who computes its own. */
	UPROPERTY(ReplicatedUsing = OnRep_State)
	EUWPlatformerState State = EUWPlatformerState::Inactive;

	UPROPERTY(ReplicatedUsing = OnRep_State)
	FGameplayTag MoveTag;

	UFUNCTION()
	void OnRep_Config();

	UFUNCTION()
	void OnRep_State();

	UFUNCTION(Server, Reliable)
	void ServerRequestJump();
	UFUNCTION(Server, Reliable)
	void ServerReleaseJump();
	UFUNCTION(Server, Reliable)
	void ServerSetCrouchHeld(bool bHeld);
	UFUNCTION(Server, Reliable)
	void ServerSetFastFallHeld(bool bHeld);
	UFUNCTION(Server, Reliable)
	void ServerRequestGroundPound();
	UFUNCTION(Server, Reliable)
	void ServerRequestLedgeDrop();
	UFUNCTION(Server, Reliable)
	void ServerRequestLedgeClimb();

	/** Lets simulated proxies play one-shot VFX/animation for events they do not compute. */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastPlatformerEvent(const FUWPlatformerEventMessage& Message);

private:
	ACharacter* GetCharacter() const;
	UCharacterMovementComponent* GetMovement() const;

	/** Authority or owning client: the two places the logic runs. */
	bool ShouldRunLogic() const;
	bool ShouldMirrorToServer() const;

	void EnablePlatformer();
	void DisablePlatformer();
	void RebuildSettings();
	void ApplySettingsToMovement();

	void LocalRequestJump();
	void LocalReleaseJump();
	void LocalSetCrouchHeld(bool bHeld);
	void LocalRequestGroundPound();
	void LocalRequestLedgeDrop();
	void LocalRequestLedgeClimb();

	/** Movement modes the layer drives: walking and falling without root motion. Hang/climb are its own. */
	bool IsDrivable(const UCharacterMovementComponent& Move) const;

	bool TryJump(double Now);
	void DoGroundJump(double Now, bool bFromGround);
	void DoAirJump(double Now);
	void DoWallKick(double Now);
	void HandleLanded(double Now);

	bool ProbeWall(FHitResult& OutHit) const;
	bool FindLedge(FUWLedgeResult& OutLedge, UPrimitiveComponent*& OutLedgeComponent) const;
	bool IsCapsuleFree(const FVector& Center, float RadiusShrink = 1.f) const;
	void TryCornerCorrection(float DeltaTime);

	void EnterLedgeHang(const FUWLedgeResult& Ledge, UPrimitiveComponent* LedgeComponent);
	void TickLedgeHang();
	void StartLedgeClimb();
	void TickLedgeClimb(float DeltaTime);
	void ExitLedge(double Now, bool bApplyCooldown);
	FVector LedgeToWorld(const FVector& Stored) const;

	void TickGroundPound(double Now);

	void SetState(EUWPlatformerState NewState);
	void SetMoveTag(const FGameplayTag& NewMoveTag);
	void RebuildTags();
	void Broadcast(const FGameplayTag& EventTag, int32 Stage, const FVector& Location, const FVector& Direction);
	void BroadcastLocal(const FUWPlatformerEventMessage& Message);

	FGameplayTagContainer StateTags;

	/** Last state OnStateChanged reported, so a replicated update can report the right OldState. */
	EUWPlatformerState NotifiedState = EUWPlatformerState::Inactive;

	// Pure state machines.
	FUWJumpBuffer JumpBuffer;
	FUWCoyoteTimer Coyote;
	FUWJumpChain JumpChain;
	FUWVariableJump VariableJump;
	FUWWallKickWindow WallKick;

	// Captured on enable, restored on disable.
	float BaseGravityScale = 1.f;
	float BaseMaxFlySpeed = 600.f;
	float BaseAirControl = 0.05f;

	double LocalTime = 0.0;
	float LastDeltaTime = 1.f / 60.f;
	int32 AirJumpsUsed = 0;
	bool bRuntimeEnabled = false;
	bool bWasGrounded = false;
	bool bJumpHeld = false;
	bool bCrouchHeld = false;
	bool bFastFallHeld = false;

	// Ledge.
	FUWLedgeResult CurrentLedge;
	TWeakObjectPtr<UPrimitiveComponent> LedgeComponent;
	FVector LedgeHangStored = FVector::ZeroVector;
	FVector LedgeClimbStored = FVector::ZeroVector;
	bool bLedgeStoredLocal = false;
	float ClimbElapsed = 0.f;
	double LedgeRegrabTime = 0.0;

	// Ground pound.
	double GroundPoundDropTime = 0.0;
};
