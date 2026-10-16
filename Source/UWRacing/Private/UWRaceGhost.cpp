// Copyright NALWorlds Team. All Rights Reserved.

#include "UWRaceGhost.h"

#include "Dom/JsonObject.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/Base64.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "UWRaceSubsystem.h"
#include "UWRacingModule.h"

namespace UWGhostPrivate
{
	constexpr int16 AbsoluteMarker = TNumericLimits<int16>::Min();

	int32 QuantiseCm(double V)
	{
		return static_cast<int32>(FMath::Clamp(FMath::RoundToDouble(V), -2147483000.0, 2147483000.0));
	}

	void WriteRotation(FArchive& Ar, const FRotator& R)
	{
		uint16 P = FRotator::CompressAxisToShort(R.Pitch);
		uint16 Y = FRotator::CompressAxisToShort(R.Yaw);
		uint16 Ro = FRotator::CompressAxisToShort(R.Roll);
		Ar << P << Y << Ro;
	}

	FRotator ReadRotation(FArchive& Ar)
	{
		uint16 P = 0, Y = 0, Ro = 0;
		Ar << P << Y << Ro;
		return FRotator(FRotator::DecompressAxisFromShort(P), FRotator::DecompressAxisFromShort(Y), FRotator::DecompressAxisFromShort(Ro));
	}
}

// ---------------------------------------------------------------------------------------------
// FUWGhostTrack
// ---------------------------------------------------------------------------------------------

float FUWGhostTrack::GetDuration() const
{
	return Frames.Num() > 1 && SampleRate > 0.0f ? (Frames.Num() - 1) / SampleRate : 0.0f;
}

FTransform FUWGhostTrack::Evaluate(float Time) const
{
	if (Frames.Num() == 0)
	{
		return FTransform::Identity;
	}
	if (Frames.Num() == 1 || SampleRate <= 0.0f)
	{
		return FTransform(Frames[0].Rotation, Frames[0].Location);
	}
	const float Position = FMath::Clamp(Time, 0.0f, GetDuration()) * SampleRate;
	const int32 I0 = FMath::Clamp(FMath::FloorToInt(Position), 0, Frames.Num() - 1);
	const int32 I1 = FMath::Min(I0 + 1, Frames.Num() - 1);
	const float Alpha = FMath::Clamp(Position - I0, 0.0f, 1.0f);

	const FVector Location = FMath::Lerp(Frames[I0].Location, Frames[I1].Location, static_cast<double>(Alpha));
	// Slerp, not a per-axis lerp: a yaw going 179 -> -179 must turn 2 degrees, not 358.
	const FQuat Rotation = FQuat::Slerp(Frames[I0].Rotation.Quaternion(), Frames[I1].Rotation.Quaternion(), Alpha);
	return FTransform(Rotation, Location);
}

FUWGhostTrack FUWGhostTrack::Slice(int32 First, int32 Last) const
{
	FUWGhostTrack Out;
	Out.SampleRate = SampleRate;
	First = FMath::Clamp(First, 0, FMath::Max(Frames.Num() - 1, 0));
	Last = FMath::Clamp(Last, First, FMath::Max(Frames.Num() - 1, 0));
	if (Frames.Num() > 0)
	{
		Out.Frames.Append(&Frames[First], Last - First + 1);
	}
	Out.TotalTime = Out.GetDuration();
	return Out;
}

TArray<uint8> FUWGhostTrack::ToBytes() const
{
	using namespace UWGhostPrivate;

	TArray<uint8> Bytes;
	FMemoryWriter Ar(Bytes);
	Ar.SetByteSwapping(!PLATFORM_LITTLE_ENDIAN);

	uint32 M = Magic;
	uint16 V = Version;
	float Rate = SampleRate;
	float Time = TotalTime;
	uint32 Count = static_cast<uint32>(Frames.Num());
	Ar << M << V << Rate << Time << Count;

	int32 PX = 0, PY = 0, PZ = 0;
	for (int32 i = 0; i < Frames.Num(); ++i)
	{
		const FUWGhostFrame& F = Frames[i];
		int32 X = QuantiseCm(F.Location.X), Y = QuantiseCm(F.Location.Y), Z = QuantiseCm(F.Location.Z);
		const int64 DX = static_cast<int64>(X) - PX, DY = static_cast<int64>(Y) - PY, DZ = static_cast<int64>(Z) - PZ;
		auto Fits = [](int64 D) { return D > TNumericLimits<int16>::Min() && D <= TNumericLimits<int16>::Max(); };

		if (i > 0 && Fits(DX) && Fits(DY) && Fits(DZ))
		{
			int16 SX = static_cast<int16>(DX), SY = static_cast<int16>(DY), SZ = static_cast<int16>(DZ);
			Ar << SX << SY << SZ;
		}
		else
		{
			if (i > 0)
			{
				int16 Marker = AbsoluteMarker;
				Ar << Marker;
			}
			Ar << X << Y << Z;
		}
		WriteRotation(Ar, F.Rotation);
		PX = X;
		PY = Y;
		PZ = Z;
	}
	return Bytes;
}

bool FUWGhostTrack::FromBytes(const TArray<uint8>& Bytes, FUWGhostTrack& Out)
{
	using namespace UWGhostPrivate;

	constexpr int32 HeaderSize = 4 + 2 + 4 + 4 + 4;
	if (Bytes.Num() < HeaderSize)
	{
		return false;
	}
	FMemoryReader Ar(Bytes);
	Ar.SetByteSwapping(!PLATFORM_LITTLE_ENDIAN);

	uint32 M = 0;
	uint16 V = 0;
	float Rate = 0.0f, Time = 0.0f;
	uint32 Count = 0;
	Ar << M << V << Rate << Time << Count;
	if (M != Magic || V != Version || !(Rate > 0.0f) || Ar.IsError())
	{
		return false;
	}
	// Every frame takes at least 12 bytes; a count the payload cannot hold is corrupt data,
	// and must not become a multi-gigabyte reservation.
	if (static_cast<int64>(Count) * 12 > Bytes.Num() - HeaderSize)
	{
		return false;
	}

	FUWGhostTrack Result;
	Result.SampleRate = Rate;
	Result.TotalTime = Time;
	Result.Frames.Reserve(Count);

	int32 PX = 0, PY = 0, PZ = 0;
	for (uint32 i = 0; i < Count; ++i)
	{
		int32 X, Y, Z;
		if (i == 0)
		{
			Ar << X << Y << Z;
		}
		else
		{
			int16 SX = 0;
			Ar << SX;
			if (SX == AbsoluteMarker)
			{
				Ar << X << Y << Z;
			}
			else
			{
				int16 SY = 0, SZ = 0;
				Ar << SY << SZ;
				X = PX + SX;
				Y = PY + SY;
				Z = PZ + SZ;
			}
		}
		FUWGhostFrame& F = Result.Frames.AddDefaulted_GetRef();
		F.Location = FVector(X, Y, Z);
		F.Rotation = ReadRotation(Ar);
		if (Ar.IsError())
		{
			return false;
		}
		PX = X;
		PY = Y;
		PZ = Z;
	}
	Out = MoveTemp(Result);
	return true;
}

FString FUWGhostTrack::ToBase64() const
{
	return FBase64::Encode(ToBytes());
}

bool FUWGhostTrack::FromBase64(const FString& Encoded, FUWGhostTrack& Out)
{
	TArray<uint8> Bytes;
	return FBase64::Decode(Encoded, Bytes) && FromBytes(Bytes, Out);
}

FString FUWGhostTrack::ToJson() const
{
	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetNumberField(TEXT("version"), Version);
	Root->SetNumberField(TEXT("sampleRate"), SampleRate);
	Root->SetNumberField(TEXT("totalTime"), TotalTime);
	Root->SetNumberField(TEXT("frames"), Frames.Num());
	Root->SetStringField(TEXT("data"), ToBase64());
	FString Out;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Out);
	FJsonSerializer::Serialize(Root, Writer);
	return Out;
}

bool FUWGhostTrack::FromJson(const FString& Json, FUWGhostTrack& Out)
{
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		return false;
	}
	FString Data;
	if (!Root->TryGetStringField(TEXT("data"), Data))
	{
		return false;
	}
	FUWGhostTrack Parsed;
	if (!FromBase64(Data, Parsed))
	{
		return false;
	}
	int32 DeclaredFrames = 0;
	if (Root->TryGetNumberField(TEXT("frames"), DeclaredFrames) && DeclaredFrames != Parsed.Frames.Num())
	{
		return false;
	}
	Out = MoveTemp(Parsed);
	return true;
}

// ---------------------------------------------------------------------------------------------
// UUWRaceGhostLibrary
// ---------------------------------------------------------------------------------------------

FString UUWRaceGhostLibrary::GetGhostPath(const FString& Name)
{
	return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Ghosts"), FPaths::MakeValidFileName(Name) + TEXT(".uwghost"));
}

bool UUWRaceGhostLibrary::SaveGhost(const FUWGhostTrack& Ghost, const FString& Name)
{
	if (Name.IsEmpty() || Ghost.IsEmpty())
	{
		return false;
	}
	return FFileHelper::SaveArrayToFile(Ghost.ToBytes(), *GetGhostPath(Name));
}

bool UUWRaceGhostLibrary::LoadGhost(const FString& Name, FUWGhostTrack& OutGhost)
{
	TArray<uint8> Bytes;
	return !Name.IsEmpty() && FFileHelper::LoadFileToArray(Bytes, *GetGhostPath(Name), FILEREAD_Silent) && FUWGhostTrack::FromBytes(Bytes, OutGhost);
}

// ---------------------------------------------------------------------------------------------
// UUWRaceGhostRecorder
// ---------------------------------------------------------------------------------------------

UUWRaceGhostRecorder::UUWRaceGhostRecorder()
{
	PrimaryComponentTick.bCanEverTick = true;
	// After movement, so a sample is where the car ended the frame.
	PrimaryComponentTick.TickGroup = TG_PostPhysics;
}

void UUWRaceGhostRecorder::BeginPlay()
{
	Super::BeginPlay();
	if (!bAutoBindToRace)
	{
		return;
	}
	if (UUWRaceSubsystem* Race = GetWorld() ? GetWorld()->GetSubsystem<UUWRaceSubsystem>() : nullptr)
	{
		StateHandle = Race->OnRaceStateChangedNative.AddUObject(this, &UUWRaceGhostRecorder::HandleState);
		LapHandle = Race->OnLapCompletedNative.AddUObject(this, &UUWRaceGhostRecorder::HandleLap);
		FinishHandle = Race->OnRacerFinishedNative.AddUObject(this, &UUWRaceGhostRecorder::HandleFinished);
	}
}

void UUWRaceGhostRecorder::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UUWRaceSubsystem* Race = GetWorld() ? GetWorld()->GetSubsystem<UUWRaceSubsystem>() : nullptr)
	{
		Race->OnRaceStateChangedNative.Remove(StateHandle);
		Race->OnLapCompletedNative.Remove(LapHandle);
		Race->OnRacerFinishedNative.Remove(FinishHandle);
	}
	Super::EndPlay(EndPlayReason);
}

void UUWRaceGhostRecorder::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	Sample(DeltaTime);
}

void UUWRaceGhostRecorder::StartRecording()
{
	CurrentRun = FUWGhostTrack();
	CurrentRun.SampleRate = FMath::Clamp(SampleRate, 1.0f, 120.0f);
	Accumulator = 0.0f;
	LapStartFrame = 0;
	bRecording = true;
	RecordFrame();
}

void UUWRaceGhostRecorder::StopRecording(bool bCompletedRace, float RaceTime)
{
	if (!bRecording)
	{
		return;
	}
	RecordFrame();
	bRecording = false;
	if (!bCompletedRace)
	{
		return;
	}
	CurrentRun.TotalTime = RaceTime;
	if (BestRace.IsEmpty() || RaceTime < BestRace.TotalTime)
	{
		BestRace = CurrentRun;
		if (!SaveName.IsEmpty())
		{
			UUWRaceGhostLibrary::SaveGhost(BestRace, SaveName + TEXT("_Race"));
		}
	}
}

void UUWRaceGhostRecorder::MarkLapCompleted(float LapTime)
{
	if (!bRecording)
	{
		return;
	}
	RecordFrame();
	const int32 LastFrame = CurrentRun.Frames.Num() - 1;
	if (LastFrame > LapStartFrame)
	{
		FUWGhostTrack Lap = CurrentRun.Slice(LapStartFrame, LastFrame);
		Lap.TotalTime = LapTime;
		if (BestLap.IsEmpty() || LapTime < BestLap.TotalTime)
		{
			BestLap = MoveTemp(Lap);
			if (!SaveName.IsEmpty())
			{
				UUWRaceGhostLibrary::SaveGhost(BestLap, SaveName + TEXT("_Lap"));
			}
		}
	}
	LapStartFrame = LastFrame;
}

void UUWRaceGhostRecorder::Sample(float DeltaSeconds)
{
	if (!bRecording || DeltaSeconds <= 0.0f)
	{
		return;
	}
	const float Interval = 1.0f / CurrentRun.SampleRate;
	Accumulator += DeltaSeconds;
	// A frame per elapsed interval keeps the timeline exact even when the game's frame rate
	// is below the sample rate (the owner has not moved between those samples, which is true).
	while (Accumulator >= Interval)
	{
		Accumulator -= Interval;
		RecordFrame();
	}
}

void UUWRaceGhostRecorder::RecordFrame()
{
	if (const AActor* Owner = GetOwner())
	{
		FUWGhostFrame& F = CurrentRun.Frames.AddDefaulted_GetRef();
		F.Location = Owner->GetActorLocation();
		F.Rotation = Owner->GetActorRotation();
	}
}

void UUWRaceGhostRecorder::HandleState(EUWRaceState OldState, EUWRaceState NewState)
{
	if (NewState == EUWRaceState::Racing)
	{
		StartRecording();
	}
	else if (NewState == EUWRaceState::Finished || NewState == EUWRaceState::Setup)
	{
		StopRecording(false, 0.0f);
	}
}

void UUWRaceGhostRecorder::HandleLap(const FUWRaceLapMessage& Message)
{
	if (Message.Racer == GetOwner())
	{
		MarkLapCompleted(Message.LapTime);
	}
}

void UUWRaceGhostRecorder::HandleFinished(const FUWRaceFinishedMessage& Message)
{
	if (Message.Racer == GetOwner())
	{
		StopRecording(!Message.bDNF, Message.TotalTime);
	}
}

// ---------------------------------------------------------------------------------------------
// AUWRaceGhost
// ---------------------------------------------------------------------------------------------

AUWRaceGhost::AUWRaceGhost()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = false;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

void AUWRaceGhost::LoadGhost(const FUWGhostTrack& InGhost)
{
	Ghost = InGhost;
	PlaybackTime = 0.0f;
	if (!Ghost.IsEmpty())
	{
		SetActorTransform(Ghost.Evaluate(0.0f));
	}
}

void AUWRaceGhost::Play(float StartTime)
{
	PlaybackTime = FMath::Max(StartTime, 0.0f);
	bPlaying = !Ghost.IsEmpty();
	if (bPlaying)
	{
		SetActorTransform(Ghost.Evaluate(PlaybackTime));
	}
}

void AUWRaceGhost::AdvancePlayback(float DeltaSeconds)
{
	if (!bPlaying || Ghost.IsEmpty())
	{
		return;
	}
	PlaybackTime += DeltaSeconds * PlaybackRate;
	const float Duration = Ghost.GetDuration();
	if (PlaybackTime >= Duration)
	{
		if (bLoop && Duration > 0.0f)
		{
			PlaybackTime = FMath::Fmod(PlaybackTime, Duration);
		}
		else
		{
			PlaybackTime = Duration;
			bPlaying = false;
		}
	}
	SetActorTransform(Ghost.Evaluate(PlaybackTime));
}

void AUWRaceGhost::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	AdvancePlayback(DeltaSeconds);
}
