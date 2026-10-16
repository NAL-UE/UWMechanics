// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameFramework/Actor.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "UWRaceTypes.h"
#include "UWRaceGhost.generated.h"

USTRUCT(BlueprintType)
struct UWRACING_API FUWGhostFrame
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "UW Mechanics|Racing")
	FVector Location = FVector::ZeroVector;

	UPROPERTY(BlueprintReadWrite, Category = "UW Mechanics|Racing")
	FRotator Rotation = FRotator::ZeroRotator;
};

/**
 * A recorded run: transforms sampled at a fixed rate.
 *
 * ── Binary layout (version 1, little-endian) ──
 *
 *   u32 magic 'UWGH' | u16 version | f32 sample rate | f32 total time | u32 frame count
 *   frame 0:   i32 x, y, z (cm)                      | u16 pitch, yaw, roll
 *   frame n:   i16 dx, dy, dz (cm, from frame n-1)   | u16 pitch, yaw, roll
 *              or, when a delta does not fit: i16 -32768 marker, then i32 x, y, z absolute
 *
 * 12 bytes a frame instead of 48 for doubles. Deltas are taken against the *reconstructed*
 * previous position, so quantisation error never accumulates: every frame is within 0.5 cm of
 * the recording, and every angle within 360/65536 degree.
 */
USTRUCT(BlueprintType)
struct UWRACING_API FUWGhostTrack
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float SampleRate = 20.0f;

	/** The time the run took (lap or race), seconds. Ranking key for best-lap/best-race. */
	UPROPERTY(BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float TotalTime = 0.0f;

	UPROPERTY(BlueprintReadWrite, Category = "UW Mechanics|Racing")
	TArray<FUWGhostFrame> Frames;

	bool IsEmpty() const { return Frames.Num() == 0; }

	/** Playback length, seconds. */
	float GetDuration() const;

	/** Interpolated transform at Time (clamped to the recording). */
	FTransform Evaluate(float Time) const;

	/** Frames [First, Last] as a new track with the same rate. */
	FUWGhostTrack Slice(int32 First, int32 Last) const;

	TArray<uint8> ToBytes() const;
	static bool FromBytes(const TArray<uint8>& Bytes, FUWGhostTrack& Out);

	FString ToBase64() const;
	static bool FromBase64(const FString& Encoded, FUWGhostTrack& Out);

	/** {"version":1,"sampleRate":..,"totalTime":..,"frames":N,"data":"<base64>"} */
	FString ToJson() const;
	static bool FromJson(const FString& Json, FUWGhostTrack& Out);

	static constexpr uint32 Magic = 0x48475755; // 'UWGH'
	static constexpr uint16 Version = 1;
};

UCLASS()
class UWRACING_API UUWRaceGhostLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** <Saved>/Ghosts/<Name>.uwghost */
	static FString GetGhostPath(const FString& Name);

	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Racing", meta = (DisplayName = "Save Ghost To File"))
	static bool SaveGhost(const FUWGhostTrack& Ghost, const FString& Name);

	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Racing", meta = (DisplayName = "Load Ghost From File"))
	static bool LoadGhost(const FString& Name, FUWGhostTrack& OutGhost);

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	static FString GhostToBase64(const FUWGhostTrack& Ghost) { return Ghost.ToBase64(); }

	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Racing")
	static bool GhostFromBase64(const FString& Encoded, FUWGhostTrack& OutGhost) { return FUWGhostTrack::FromBase64(Encoded, OutGhost); }
};

/**
 * Records its owner's transform at a fixed rate and keeps the best lap and the best race.
 * With bAutoBindToRace it follows the race subsystem: recording starts at the start signal,
 * each lap of the owner is cut out and compared, and the whole run is kept on finishing.
 */
UCLASS(ClassGroup = (UWMechanics), meta = (BlueprintSpawnableComponent), Blueprintable)
class UWRACING_API UUWRaceGhostRecorder : public UActorComponent
{
	GENERATED_BODY()

public:
	UUWRaceGhostRecorder();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing", meta = (ClampMin = "1", ClampMax = "120"))
	float SampleRate = 20.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	bool bAutoBindToRace = true;

	/** When set, best lap / best race are written to <Saved>/Ghosts/<SaveName>_Lap / _Race. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	FString SaveName;

	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Racing")
	void StartRecording();

	/** @param bCompletedRace  keep the run as a best-race candidate with RaceTime. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Racing")
	void StopRecording(bool bCompletedRace, float RaceTime);

	/** Cuts the lap that just ended (frames since the previous mark) and keeps it if best. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Racing")
	void MarkLapCompleted(float LapTime);

	/** Advances the sampling clock; TickComponent forwards here. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Racing")
	void Sample(float DeltaSeconds);

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	bool IsRecording() const { return bRecording; }

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	FUWGhostTrack GetCurrentRun() const { return CurrentRun; }

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	FUWGhostTrack GetBestLap() const { return BestLap; }

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	FUWGhostTrack GetBestRace() const { return BestRace; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	void RecordFrame();
	void HandleState(EUWRaceState OldState, EUWRaceState NewState);
	void HandleLap(const FUWRaceLapMessage& Message);
	void HandleFinished(const FUWRaceFinishedMessage& Message);

	UPROPERTY(Transient)
	FUWGhostTrack CurrentRun;

	UPROPERTY(Transient)
	FUWGhostTrack BestLap;

	UPROPERTY(Transient)
	FUWGhostTrack BestRace;

	bool bRecording = false;
	float Accumulator = 0.0f;
	int32 LapStartFrame = 0;

	FDelegateHandle StateHandle;
	FDelegateHandle LapHandle;
	FDelegateHandle FinishHandle;
};

/** Plays a ghost back with interpolation. Purely cosmetic and local (not replicated). */
UCLASS(Blueprintable)
class UWRACING_API AUWRaceGhost : public AActor
{
	GENERATED_BODY()

public:
	AUWRaceGhost();

	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Racing")
	void LoadGhost(const FUWGhostTrack& InGhost);

	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Racing")
	void Play(float StartTime = 0.0f);

	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Racing")
	void Stop() { bPlaying = false; }

	/** Advances playback and moves the actor; Tick forwards here. */
	UFUNCTION(BlueprintCallable, Category = "UW Mechanics|Racing")
	void AdvancePlayback(float DeltaSeconds);

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	float GetPlaybackTime() const { return PlaybackTime; }

	UFUNCTION(BlueprintPure, Category = "UW Mechanics|Racing")
	bool IsPlaying() const { return bPlaying; }

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	float PlaybackRate = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UW Mechanics|Racing")
	bool bLoop = false;

	UPROPERTY(BlueprintReadOnly, Category = "UW Mechanics|Racing")
	FUWGhostTrack Ghost;

	virtual void Tick(float DeltaSeconds) override;

private:
	float PlaybackTime = 0.0f;
	bool bPlaying = false;
};
