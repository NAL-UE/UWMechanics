// Copyright NALWorlds Team. All Rights Reserved.

#include "UWProcessorActor.h"

#include "Core/UWSignalBus.h"
#include "Core/UWSignalDepth.h"
#include "Dom/JsonObject.h"
#include "Engine/World.h"
#include "GameplayTagsManager.h"
#include "Net/UnrealNetwork.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UWProcAssembler.h"
#include "UWProcessorLog.h"

/** IUWProcHost over a live AUWProcessor and its linked primitives. */
class FUWProcessorHost final : public IUWProcHost
{
public:
	explicit FUWProcessorHost(AUWProcessor& InOwner) : Owner(InOwner) {}

	virtual int32 NumLinks() const override { return Owner.Links.Num(); }

	virtual int32 ResolveLink(const FUWProcValue& Ref) const override
	{
		if (!Ref.bIsString)
		{
			const double Slot = Ref.Num;
			if (Slot >= 0.0 && Slot < double(Owner.Links.Num()) && Slot == FMath::FloorToDouble(Slot))
			{
				return int32(Slot);
			}
			return INDEX_NONE;
		}
		for (int32 i = 0; i < Owner.Links.Num(); ++i)
		{
			if (const AUWPrimitive* P = Owner.GetLink(i))
			{
				if (P->GetPrimitiveID().ToString().Equals(Ref.Str, ESearchCase::IgnoreCase)
					|| P->GetName().Equals(Ref.Str, ESearchCase::IgnoreCase))
				{
					return i;
				}
			}
		}
		return INDEX_NONE;
	}

	virtual bool Sensor(int32 Link, EUWProcSensor Prop, FUWProcValue& Out) const override
	{
		const AUWPrimitive* P = Owner.GetLink(Link);
		if (Prop == EUWProcSensor::Exists)
		{
			Out = FUWProcValue(P ? 1.0 : 0.0);
			return true;
		}
		if (!P)
		{
			return false;
		}
		const AUWProcessor::FLinkSignalState* Sig = Owner.LinkSignals.IsValidIndex(Link) ? &Owner.LinkSignals[Link] : nullptr;
		const FVector L = P->GetActorLocation();
		switch (Prop)
		{
		case EUWProcSensor::Active:      Out = FUWProcValue(P->IsActive() ? 1.0 : 0.0); return true;
		case EUWProcSensor::State:       Out = FUWProcValue(double(uint8(P->CurrentState))); return true;
		case EUWProcSensor::Value:       Out = FUWProcValue(Sig ? Sig->Value : 0.0); return true;
		case EUWProcSensor::Bool:        Out = FUWProcValue(Sig && Sig->bBool ? 1.0 : 0.0); return true;
		case EUWProcSensor::Count:       Out = FUWProcValue(Sig ? double(Sig->Count) : 0.0); return true;
		case EUWProcSensor::X:           Out = FUWProcValue(L.X); return true;
		case EUWProcSensor::Y:           Out = FUWProcValue(L.Y); return true;
		case EUWProcSensor::Z:           Out = FUWProcValue(L.Z); return true;
		case EUWProcSensor::Connections: Out = FUWProcValue(double(P->GetConnectionCount())); return true;
		case EUWProcSensor::Id:          Out = FUWProcValue(P->GetPrimitiveID().ToString()); return true;
		default:                         return false;
		}
	}

	virtual bool Control(int32 Link, EUWProcControl Action) override
	{
		AUWPrimitive* P = Owner.GetLink(Link);
		if (!P || P == &Owner)
		{
			return false;
		}
		switch (Action)
		{
		case EUWProcControl::Activate:   P->Activate(); return true;
		case EUWProcControl::Deactivate: P->Deactivate(); return true;
		case EUWProcControl::Toggle:     if (P->IsActive()) { P->Deactivate(); } else { P->Activate(); } return true;
		case EUWProcControl::Reset:      P->Reset(); return true;
		case EUWProcControl::Disable:    P->Disable(); return true;
		}
		return false;
	}

	virtual void Send(const FString& Signal, double Value, bool bBool) override
	{
		const FUWSignalPayload Payload = MakePayload(Signal, Value, bBool);
		Owner.SendSignal(Payload.SignalName, Payload);
	}

	virtual bool SendTo(int32 Link, const FString& Signal, double Value, bool bBool) override
	{
		AUWPrimitive* P = Owner.GetLink(Link);
		if (!P || P == &Owner)
		{
			return false;
		}
		// Same cycle protection as AUWPrimitive::SendSignal: a link that reacts by signalling back
		// through a chain cannot recurse without bound.
		if (UWSignal::GetDepth() >= UWSignal::MaxDepth)
		{
			return false;
		}
		UWSignal::FDepthGuard Guard;
		const FUWSignalPayload Payload = MakePayload(Signal, Value, bBool);
		P->ReceiveSignal(&Owner, Payload.SignalName, Payload);
		return true;
	}

	virtual bool Emit(const FString& Channel, double Value) override
	{
		const FGameplayTag Tag = UGameplayTagsManager::Get().RequestGameplayTag(FName(*Channel), false);
		if (!Tag.IsValid())
		{
			return false;
		}
		const FUWSignalPayload Payload = MakePayload(Channel, Value, Value != 0.0);
		Owner.BroadcastOnChannel(Tag, Payload);
		return true;
	}

	virtual void PrintFlush(const FString& Text) override
	{
		Owner.SetDisplay(Text);
	}

	virtual FString GetThisId() const override
	{
		return Owner.GetPrimitiveID().ToString();
	}

private:
	FUWSignalPayload MakePayload(const FString& Signal, double Value, bool bBool) const
	{
		FUWSignalPayload Payload;
		Payload.SignalName = FName(*Signal.Left(NAME_SIZE - 1));
		Payload.Value = float(Value);
		Payload.bBoolValue = bBool;
		Payload.Location = Owner.GetActorLocation();
		Payload.RelatedActor = &Owner;
		return Payload;
	}

	AUWProcessor& Owner;
};

AUWProcessor::AUWProcessor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
	DisplayName = NSLOCTEXT("UWProcessor", "DisplayName", "Processor");
}

void AUWProcessor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AUWProcessor, DisplayText);
	DOREPLIFETIME(AUWProcessor, CompileError);
	DOREPLIFETIME(AUWProcessor, LastWarning);
}

void AUWProcessor::BeginPlay()
{
	Super::BeginPlay();

	if (!HasAuthority())
	{
		// Clients only mirror DisplayText / errors; the program runs on the server.
		SetActorTickEnabled(false);
		return;
	}

	if (Links.Num() > UWProc::MaxLinks)
	{
		UE_LOG(LogUWProcessor, Warning, TEXT("%s: %d links, only the first %d are used"), *GetName(), Links.Num(), UWProc::MaxLinks);
		Links.SetNum(UWProc::MaxLinks);
	}
	WireLinks();
	Compile();
	if (bAutoStart)
	{
		Activate();
	}
}

bool AUWProcessor::Compile()
{
	Compiled = MakeShared<FUWProcProgram>();
	CompileError = FUWProcAssembler::AssembleWithMessage(Program, *Compiled);
	if (!CompileError.IsEmpty())
	{
		UE_LOG(LogUWProcessor, Warning, TEXT("%s: program does not assemble: %s"), *GetName(), *CompileError);
		Compiled.Reset();
		VM.Load(nullptr);
		return false;
	}
	VM.Load(Compiled, Seed);
	LinkSignals.Reset();
	LinkSignals.SetNum(Links.Num());
	LastWarning.Reset();
	return true;
}

void AUWProcessor::WireLinks()
{
	LinkSignals.SetNum(Links.Num());
	if (!bListenToLinks)
	{
		return;
	}
	for (int32 i = 0; i < Links.Num(); ++i)
	{
		if (AUWPrimitive* P = GetLink(i))
		{
			if (P != this)
			{
				P->AddConnection(this);
			}
		}
	}
}

AUWPrimitive* AUWProcessor::GetLink(int32 Index) const
{
	return Links.IsValidIndex(Index) ? Links[Index].Get() : nullptr;
}

bool AUWProcessor::SetProgram(const FString& NewProgram)
{
	if (!HasAuthority())
	{
		return false;
	}
	Program = NewProgram;
	const bool bOk = Compile();
	SetDisplay(FString());
	return bOk;
}

bool AUWProcessor::AddLink(AUWPrimitive* Target)
{
	if (!HasAuthority() || !Target || Target == this || Links.Num() >= UWProc::MaxLinks)
	{
		return false;
	}
	for (const TSoftObjectPtr<AUWPrimitive>& L : Links)
	{
		if (L.Get() == Target)
		{
			return false;
		}
	}
	Links.Add(Target);
	LinkSignals.SetNum(Links.Num());
	if (bListenToLinks)
	{
		Target->AddConnection(this);
	}
	return true;
}

bool AUWProcessor::GetVariable(const FString& Name, FString& OutValue) const
{
	FUWProcValue V;
	if (!VM.GetVariable(Name, V))
	{
		return false;
	}
	OutValue = V.ToDisplayString();
	return true;
}

void AUWProcessor::Activate()
{
	if (HasAuthority() && VM.IsHalted())
	{
		// A program that executed `stop` starts over when switched on again.
		VM.Reset();
	}
	Super::Activate();
}

void AUWProcessor::Reset()
{
	Super::Reset();
	if (!HasAuthority())
	{
		return;
	}
	VM.Reset();
	for (FLinkSignalState& S : LinkSignals)
	{
		S = FLinkSignalState();
	}
	SetDisplay(FString());
	LastWarning.Reset();
	if (bAutoStart)
	{
		Activate();
	}
}

void AUWProcessor::ReceiveSignal(AUWPrimitive* Sender, FName SignalName, const FUWSignalPayload& Payload)
{
	const bool bGated = ActiveConditions.Num() > 0 && !AreConditionsMet(Payload.RelatedActor);
	Super::ReceiveSignal(Sender, SignalName, Payload);
	if (bGated || !HasAuthority())
	{
		return;
	}

	const FString SenderId = Sender ? Sender->GetPrimitiveID().ToString() : FString();
	VM.PushSignal(SignalName.ToString(), SenderId, Payload.Value, Payload.bBoolValue);

	for (int32 i = 0; i < Links.Num(); ++i)
	{
		if (Sender && GetLink(i) == Sender && LinkSignals.IsValidIndex(i))
		{
			FLinkSignalState& S = LinkSignals[i];
			S.Value = Payload.Value;
			S.bBool = Payload.bBoolValue;
			S.Count = FMath::Min(S.Count + 1, MAX_int32 - 1);
		}
	}
}

void AUWProcessor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (HasAuthority() && IsActive() && Compiled.IsValid())
	{
		StepTicks(1, DeltaSeconds);
	}
}

int32 AUWProcessor::StepTicks(int32 NumTicks, float DeltaSeconds)
{
	if (!HasAuthority() || !Compiled.IsValid())
	{
		return 0;
	}
	FUWProcessorHost Host(*this);
	int32 Executed = 0;
	for (int32 i = 0; i < NumTicks; ++i)
	{
		Executed += VM.Tick(Host, DeltaSeconds, InstructionsPerTick).Executed;
	}
	SyncWarning();
	return Executed;
}

void AUWProcessor::SyncWarning()
{
	if (LastWarning != VM.GetLastWarning())
	{
		LastWarning = VM.GetLastWarning();
	}
}

void AUWProcessor::SetDisplay(const FString& Text)
{
	if (DisplayText == Text)
	{
		return;
	}
	DisplayText = Text;
	OnDisplayChanged.Broadcast(this, DisplayText);
}

void AUWProcessor::OnRep_DisplayText()
{
	OnDisplayChanged.Broadcast(this, DisplayText);
}

FString AUWProcessor::GetStatusJson() const
{
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("id"), GetPrimitiveID().ToString());
	Root->SetBoolField(TEXT("running"), IsRunning());
	Root->SetBoolField(TEXT("halted"), VM.IsHalted());
	Root->SetNumberField(TEXT("pc"), VM.GetPC());
	Root->SetNumberField(TEXT("time"), VM.GetTime());
	Root->SetNumberField(TEXT("ticks"), double(VM.GetTickCount()));
	Root->SetNumberField(TEXT("executed"), double(VM.GetTotalExecuted()));
	Root->SetNumberField(TEXT("warnings"), VM.GetWarningCount());
	Root->SetStringField(TEXT("lastWarning"), VM.GetLastWarning());
	Root->SetStringField(TEXT("compileError"), CompileError);
	Root->SetStringField(TEXT("display"), DisplayText);
	Root->SetNumberField(TEXT("links"), Links.Num());
	TSharedRef<FJsonObject> Vars = MakeShared<FJsonObject>();
	for (const TPair<FString, FUWProcValue>& Pair : VM.GetVariables())
	{
		if (Pair.Value.bIsString)
		{
			Vars->SetStringField(Pair.Key, Pair.Value.Str);
		}
		else
		{
			Vars->SetNumberField(Pair.Key, Pair.Value.Num);
		}
	}
	Root->SetObjectField(TEXT("vars"), Vars);

	FString Out;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
	FJsonSerializer::Serialize(Root, Writer);
	return Out;
}
