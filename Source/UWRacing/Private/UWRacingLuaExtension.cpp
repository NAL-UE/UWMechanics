// Copyright NALWorlds Team. All Rights Reserved.

#include "UWRacingLuaExtension.h"

#include "Core/UWLuaExtensionRegistry.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameplayTagsManager.h"
#include "UWRaceSubsystem.h"
#include "UWRaceTrack.h"
#include "UWRacingAIComponent.h"
#include "UWRacingModule.h"

namespace UWRacingLuaPrivate
{
	const TCHAR* Fn_CreateRace = TEXT("create_race");
	const TCHAR* Fn_AddRacer = TEXT("add_racer");
	const TCHAR* Fn_Start = TEXT("start");
	const TCHAR* Fn_Standings = TEXT("standings");
	const TCHAR* Fn_GiveItem = TEXT("give_item");
	const TCHAR* Fn_UseItem = TEXT("use_item");
	const TCHAR* Fn_SetCatchUp = TEXT("set_catchup");
	const TCHAR* Fn_SetDifficulty = TEXT("set_difficulty");
	const TCHAR* Fn_Abort = TEXT("abort");

	TUniquePtr<FUWRacingLuaExtension> Instance;

	FString Arg(const TArray<FString>& Args, int32 Index)
	{
		return Args.IsValidIndex(Index) ? Args[Index].TrimStartAndEnd() : FString();
	}

	bool ParseBool(const FString& Value, bool bDefault)
	{
		if (Value.IsEmpty())
		{
			return bDefault;
		}
		return Value.Equals(TEXT("true"), ESearchCase::IgnoreCase) || Value == TEXT("1");
	}

	/** "Boost" -> UW.Racing.Item.Boost; anything dotted is taken as a full tag name. */
	FGameplayTag ParseItem(const FString& Value)
	{
		if (Value.IsEmpty())
		{
			return FGameplayTag();
		}
		const FString Name = Value.Contains(TEXT(".")) ? Value : FString(TEXT("UW.Racing.Item.")) + Value;
		return UGameplayTagsManager::Get().RequestGameplayTag(FName(*Name), /*ErrorIfNotFound=*/false);
	}
}

using namespace UWRacingLuaPrivate;

// ---------------------------------------------------------------------------------------------
// Registration
// ---------------------------------------------------------------------------------------------

void FUWRacingLuaExtension::AddSubsystem(UUWRaceSubsystem* Subsystem)
{
	if (!Subsystem)
	{
		return;
	}
	if (!Instance.IsValid())
	{
		Instance = MakeUnique<FUWRacingLuaExtension>();
		if (!FUWLuaExtensionRegistry::Register(Instance.Get()))
		{
			UE_LOG(LogUWRacing, Warning, TEXT("uw.racing could not be registered (table name taken)."));
		}
	}
	Instance->Subsystems.AddUnique(Subsystem);
}

void FUWRacingLuaExtension::RemoveSubsystem(UUWRaceSubsystem* Subsystem)
{
	if (!Instance.IsValid())
	{
		return;
	}
	Instance->Subsystems.RemoveAll([Subsystem](const TWeakObjectPtr<UUWRaceSubsystem>& S) { return !S.IsValid() || S.Get() == Subsystem; });
	if (Instance->Subsystems.IsEmpty())
	{
		FUWLuaExtensionRegistry::Unregister(Instance.Get());
		Instance.Reset();
	}
}

FUWRacingLuaExtension* FUWRacingLuaExtension::Get()
{
	return Instance.Get();
}

UUWRaceSubsystem* FUWRacingLuaExtension::ResolveSubsystem() const
{
	for (int32 i = Subsystems.Num() - 1; i >= 0; --i)
	{
		UUWRaceSubsystem* S = Subsystems[i].Get();
		if (S && S->GetWorld())
		{
			return S;
		}
	}
	return nullptr;
}

AActor* FUWRacingLuaExtension::FindActor(UWorld* World, const FString& NameOrLabel)
{
	if (!World || NameOrLabel.IsEmpty())
	{
		return nullptr;
	}
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (It->GetName() == NameOrLabel)
		{
			return *It;
		}
	}
#if WITH_EDITOR
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (It->GetActorLabel() == NameOrLabel)
		{
			return *It;
		}
	}
#endif
	return nullptr;
}

// ---------------------------------------------------------------------------------------------
// IUWLuaExtension
// ---------------------------------------------------------------------------------------------

FString FUWRacingLuaExtension::GetTableName() const
{
	return TEXT("racing");
}

TArray<FString> FUWRacingLuaExtension::GetFunctionNames() const
{
	return { Fn_CreateRace, Fn_AddRacer, Fn_Start, Fn_Standings, Fn_GiveItem, Fn_UseItem, Fn_SetCatchUp, Fn_SetDifficulty, Fn_Abort };
}

TArray<FString> FUWRacingLuaExtension::GetApiReferenceLines() const
{
	return {
		TEXT("  -- uw.racing: checkpoint/lap racing with position-weighted items, catch-up and AI racers."),
		TEXT("  -- Failing calls return nil, message. Actors are names as returned by uw.spawn."),
		TEXT("  uw.racing.create_race(track_actor, laps)   -- track_actor: an AUWRaceTrack name ('' = first track in the level); laps <= 0 uses the track's own"),
		TEXT("  uw.racing.add_racer(actor, is_ai [, display_name])  -- any pawn; AI racers get a UWRacingAIComponent, pawns without a vehicle get a kinematic adapter"),
		TEXT("  uw.racing.start([place_on_grid=true])      -- grid placement, 3 s countdown, then Racing"),
		TEXT("  uw.racing.standings()                      -- JSON {state, raceTime, totalLaps, standings=[{position, racer, laps, finished, dnf, finishTime, bestLap, item, ...}]}"),
		TEXT("  uw.racing.give_item(actor, item [, uses])  -- item: Boost | TripleBoost | Banana | Shield | Seeker | Storm, or any full tag for a custom item"),
		TEXT("  uw.racing.use_item(actor)                  -- fires the held item (Racing only)"),
		TEXT("  uw.racing.set_catchup(enabled, strength [, humans=false])  -- AI rubber-banding; strength 1 = default, caps still apply"),
		TEXT("  uw.racing.set_difficulty(actor, level)     -- Easy | Normal | Hard | Expert for an AI racer"),
		TEXT("  uw.racing.abort()                          -- ends the race now; unfinished racers are DNF"),
		TEXT("  -- Example:"),
		TEXT("  --   assert(uw.racing.create_race('', 3))"),
		TEXT("  --   for i = 1, 4 do uw.racing.add_racer(uw.spawn('/Script/Engine.DefaultPawn', 0, i * 400, 100), true) end"),
		TEXT("  --   uw.racing.set_catchup(true, 0.5)"),
		TEXT("  --   uw.racing.start()"),
		TEXT("  --   uw.progress(uw.racing.standings())")
	};
}

bool FUWRacingLuaExtension::CallFunction(const FString& FunctionName, const TArray<FString>& Args, FString& OutResult) const
{
	UUWRaceSubsystem* Race = ResolveSubsystem();
	UWorld* World = Race ? Race->GetWorld() : nullptr;
	if (!Race || !World)
	{
		OutResult = TEXT("no race subsystem: uw.racing needs a running game or PIE world");
		return false;
	}

	auto RequireActor = [&](int32 Index, AActor*& Out) -> bool
	{
		const FString Name = Arg(Args, Index);
		Out = FindActor(World, Name);
		if (!Out)
		{
			OutResult = FString::Printf(TEXT("actor '%s' not found"), *Name);
			return false;
		}
		return true;
	};

	if (FunctionName == Fn_CreateRace)
	{
		const FString TrackName = Arg(Args, 0);
		AUWRaceTrack* Track = nullptr;
		if (TrackName.IsEmpty())
		{
			TActorIterator<AUWRaceTrack> It(World);
			Track = It ? *It : nullptr;
		}
		else
		{
			Track = Cast<AUWRaceTrack>(FindActor(World, TrackName));
		}
		if (!Track)
		{
			OutResult = FString::Printf(TEXT("race track '%s' not found"), *TrackName);
			return false;
		}
		const int32 Laps = FCString::Atoi(*Arg(Args, 1));
		if (!Race->CreateRace(Track, Laps))
		{
			OutResult = TEXT("could not create the race (is one already running?)");
			return false;
		}
		OutResult = FString::Printf(TEXT("{\"ok\":true,\"track\":\"%s\",\"laps\":%d}"), *Track->GetName(), Race->GetTotalLaps());
		return true;
	}

	if (FunctionName == Fn_AddRacer)
	{
		AActor* Actor = nullptr;
		if (!RequireActor(0, Actor))
		{
			return false;
		}
		const bool bAI = ParseBool(Arg(Args, 1), false);
		if (!Race->AddParticipant(Actor, bAI, Arg(Args, 2)))
		{
			OutResult = FString::Printf(TEXT("could not add '%s' (no race in Setup, already racing, or not a pawn)"), *Actor->GetName());
			return false;
		}
		OutResult = FString::Printf(TEXT("{\"ok\":true,\"racer\":\"%s\",\"ai\":%s,\"count\":%d}"), *Actor->GetName(), bAI ? TEXT("true") : TEXT("false"), Race->GetNumParticipants());
		return true;
	}

	if (FunctionName == Fn_Start)
	{
		if (!Race->StartRace(ParseBool(Arg(Args, 0), true)))
		{
			OutResult = TEXT("could not start: create_race and add_racer first");
			return false;
		}
		OutResult = Race->StandingsToJson();
		return true;
	}

	if (FunctionName == Fn_Standings)
	{
		OutResult = Race->StandingsToJson();
		return true;
	}

	if (FunctionName == Fn_GiveItem)
	{
		AActor* Actor = nullptr;
		if (!RequireActor(0, Actor))
		{
			return false;
		}
		const FGameplayTag Item = ParseItem(Arg(Args, 1));
		if (!Item.IsValid())
		{
			OutResult = FString::Printf(TEXT("unknown item '%s'"), *Arg(Args, 1));
			return false;
		}
		if (!Race->GiveItem(Actor, Item, FCString::Atoi(*Arg(Args, 2))))
		{
			OutResult = FString::Printf(TEXT("'%s' is not an active racer"), *Actor->GetName());
			return false;
		}
		OutResult = FString::Printf(TEXT("{\"ok\":true,\"item\":\"%s\"}"), *Item.ToString());
		return true;
	}

	if (FunctionName == Fn_UseItem)
	{
		AActor* Actor = nullptr;
		if (!RequireActor(0, Actor))
		{
			return false;
		}
		const FGameplayTag Item = Race->GetHeldItem(Actor);
		if (!Race->UseItem(Actor))
		{
			OutResult = TEXT("nothing to use (no item held, or the race is not running)");
			return false;
		}
		OutResult = FString::Printf(TEXT("{\"ok\":true,\"item\":\"%s\"}"), *Item.ToString());
		return true;
	}

	if (FunctionName == Fn_SetCatchUp)
	{
		const bool bEnabled = ParseBool(Arg(Args, 0), true);
		const FString StrengthArg = Arg(Args, 1);
		const float Strength = StrengthArg.IsEmpty() ? 1.0f : FCString::Atof(*StrengthArg);
		if (Strength < 0.0f)
		{
			OutResult = TEXT("strength must be >= 0");
			return false;
		}
		const bool bHumans = ParseBool(Arg(Args, 2), false);
		Race->SetCatchUp(bEnabled, Strength, bHumans);
		OutResult = FString::Printf(TEXT("{\"ok\":true,\"enabled\":%s,\"strength\":%.3f,\"humans\":%s}"),
			bEnabled ? TEXT("true") : TEXT("false"), Strength, bHumans ? TEXT("true") : TEXT("false"));
		return true;
	}

	if (FunctionName == Fn_SetDifficulty)
	{
		AActor* Actor = nullptr;
		if (!RequireActor(0, Actor))
		{
			return false;
		}
		UUWRacingAIComponent* AI = Actor->FindComponentByClass<UUWRacingAIComponent>();
		if (!AI)
		{
			OutResult = FString::Printf(TEXT("'%s' is not an AI racer"), *Actor->GetName());
			return false;
		}
		const FString Level = Arg(Args, 1);
		const UEnum* Enum = StaticEnum<EUWRaceAIDifficulty>();
		const int64 Value = Enum->GetValueByNameString(Level);
		if (Value == INDEX_NONE)
		{
			OutResult = FString::Printf(TEXT("unknown difficulty '%s' (Easy, Normal, Hard, Expert)"), *Level);
			return false;
		}
		AI->ApplyDifficulty(static_cast<EUWRaceAIDifficulty>(Value));
		OutResult = FString::Printf(TEXT("{\"ok\":true,\"difficulty\":\"%s\"}"), *Level);
		return true;
	}

	if (FunctionName == Fn_Abort)
	{
		if (!Race->AbortRace())
		{
			OutResult = TEXT("no race is running");
			return false;
		}
		OutResult = Race->StandingsToJson();
		return true;
	}

	OutResult = FString::Printf(TEXT("unknown function uw.racing.%s"), *FunctionName);
	return false;
}
