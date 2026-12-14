// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Primitives/UWPrimitive.h"
#include "UWProcVM.h"
#include "UWProcessorActor.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FUWProcessorDisplayDelegate, AUWProcessor*, Processor, const FString&, Text);

/**
 * UWProcessor — an in-world programmable block.
 *
 * Level authors write a short program (docs/UWPROCESSOR.md) that reads linked primitives (`sensor`),
 * drives them (`control`, `sendto`), reacts to incoming signals (`recv`) and talks to its outputs
 * (`send`) or to tag channels (`emit`). Logic that would otherwise need a chain of gates, counters
 * and timers — or a Lua mod — fits in a dozen lines, and it stays safe for UGC:
 *
 *  - runs on the server only, at most InstructionsPerTick instructions per tick (hard cap 1000);
 *  - program size, variables, strings, links and the print buffer are all bounded (UWProc::*);
 *  - runtime faults (missing link, unknown tag) are counted warnings, never crashes or aborts.
 *
 * Links: `Links[i]` is `link<i>` in the program. Every link is also wired to send its signals to this
 * processor (like UWLogicGate inputs), so `recv` sees what links send.
 *
 * Lifecycle: Activate = run, Deactivate = pause, Reset = restart the program from scratch,
 * Disable = stop. A processor with bAutoStart starts Active.
 */
UCLASS(Blueprintable, meta = (DisplayName = "UW Processor"))
class UWPROCESSOR_API AUWProcessor : public AUWPrimitive
{
	GENERATED_BODY()

public:
	AUWProcessor();

	// ========== Program ==========

	/** Program source. Changing it at runtime goes through SetProgram(). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "UW Processor", meta = (MultiLine = "true"))
	FString Program;

	/** Primitives this processor can sense and control: Links[i] is link<i>. At most 32. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "UW Processor")
	TArray<TSoftObjectPtr<AUWPrimitive>> Links;

	/** Instruction budget per tick, clamped to 1..1000. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Processor", meta = (ClampMin = "1", ClampMax = "1000"))
	int32 InstructionsPerTick = 50;

	/** Seed for `op rand`. Same seed, same inputs → same behaviour. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Processor")
	int32 Seed = 0;

	/** Start running at BeginPlay. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Processor")
	bool bAutoStart = true;

	/** Wire every link to send its signals here, so `recv` can read them. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Processor")
	bool bListenToLinks = true;

	// ========== Replicated status ==========

	/** Text of the last `printflush`. Shown by displays / HUD. */
	UPROPERTY(ReplicatedUsing = OnRep_DisplayText, BlueprintReadOnly, Category = "UW Processor|Status")
	FString DisplayText;

	/** Assembly error ("line N: message"), empty when the program is valid. */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "UW Processor|Status")
	FString CompileError;

	/** Last runtime warning ("line N: message"). */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "UW Processor|Status")
	FString LastWarning;

	UPROPERTY(BlueprintAssignable, Category = "UW Processor")
	FUWProcessorDisplayDelegate OnDisplayChanged;

	// ========== API ==========

	/** Replace and assemble the program (server). Restarts it. False with CompileError set on failure. */
	UFUNCTION(BlueprintCallable, Category = "UW Processor")
	bool SetProgram(const FString& NewProgram);

	/** Add a link at runtime (server). False when full, null, or already linked. */
	UFUNCTION(BlueprintCallable, Category = "UW Processor")
	bool AddLink(AUWPrimitive* Target);

	/** Variable value as display text; false if the program has no such variable. */
	UFUNCTION(BlueprintPure, Category = "UW Processor")
	bool GetVariable(const FString& Name, FString& OutValue) const;

	UFUNCTION(BlueprintPure, Category = "UW Processor")
	bool IsRunning() const { return IsActive() && CompileError.IsEmpty() && !VM.IsHalted(); }

	/** Run N ticks immediately (server, tests, headless sims). Returns instructions executed. */
	int32 StepTicks(int32 NumTicks, float DeltaSeconds);

	/** JSON status for Lua / HTTP: {id,running,halted,pc,time,ticks,executed,warnings,lastWarning,compileError,display,vars:{...}} */
	FString GetStatusJson() const;

	const FUWProcVM& GetVM() const { return VM; }

	// ========== Primitive overrides ==========

	virtual void Activate() override;
	virtual void Reset() override;
	virtual void ReceiveSignal(AUWPrimitive* Sender, FName SignalName, const FUWSignalPayload& Payload) override;
	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION()
	void OnRep_DisplayText();

private:
	friend class FUWProcessorHost;

	bool Compile();
	void WireLinks();
	AUWPrimitive* GetLink(int32 Index) const;
	void SetDisplay(const FString& Text);
	void SyncWarning();

	FUWProcVM VM;
	TSharedPtr<FUWProcProgram> Compiled;

	/** Last value / bool each link sent us, for `sensor @value/@bool/@count`. */
	struct FLinkSignalState
	{
		double Value = 0.0;
		bool bBool = false;
		int32 Count = 0;
	};
	TArray<FLinkSignalState> LinkSignals;
};
