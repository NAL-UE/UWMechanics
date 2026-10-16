// Copyright NALWorlds Team. All Rights Reserved.

#include "UWScheduleLuaExtension.h"

#include "UWScheduleComponent.h"
#include "UWScheduleSubsystem.h"

#include "Core/UWLuaExtensionRegistry.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace
{
	const TCHAR* Fn_GetTime = TEXT("get_time");
	const TCHAR* Fn_SetTime = TEXT("set_time");
	const TCHAR* Fn_SkipTo = TEXT("skip_to");
	const TCHAR* Fn_ResetCycle = TEXT("reset_cycle");
	const TCHAR* Fn_SetFlag = TEXT("set_flag");
	const TCHAR* Fn_GetFlag = TEXT("get_flag");
	const TCHAR* Fn_NpcActivity = TEXT("npc_activity");
	const TCHAR* Fn_Pause = TEXT("pause");
	const TCHAR* Fn_Resume = TEXT("resume");
	const TCHAR* Fn_SetScale = TEXT("set_scale");

	/** "13.5" or "13:30" -> 13.5. Anything else fails; a silently-zero hour would send the
	 *  world to midnight on a typo. */
	bool ParseHour(const FString& Text, float& OutHour)
	{
		FString Hours, Minutes;
		if (Text.Split(TEXT(":"), &Hours, &Minutes))
		{
			if (!Hours.IsNumeric() || !Minutes.IsNumeric())
			{
				return false;
			}
			OutHour = FCString::Atof(*Hours) + FCString::Atof(*Minutes) / 60.f;
			return true;
		}
		if (!Text.IsNumeric())
		{
			return false;
		}
		OutHour = FCString::Atof(*Text);
		return true;
	}

	bool ParseDay(const FString& Text, int32& OutDay)
	{
		if (!Text.IsNumeric())
		{
			return false;
		}
		OutDay = FMath::RoundToInt32(FCString::Atof(*Text));
		return true;
	}

	bool ParseFlagValue(const FString& Text, int32& OutValue)
	{
		if (Text.IsEmpty() || Text.Equals(TEXT("true"), ESearchCase::IgnoreCase))
		{
			// set_flag("MetKafei") with no value means "set it", the overwhelmingly common case.
			OutValue = 1;
			return true;
		}
		if (Text.Equals(TEXT("false"), ESearchCase::IgnoreCase))
		{
			OutValue = 0;
			return true;
		}
		if (!Text.IsNumeric())
		{
			return false;
		}
		OutValue = FMath::RoundToInt32(FCString::Atof(*Text));
		return true;
	}

	FString ToJson(const TSharedRef<FJsonObject>& Object)
	{
		FString Out;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
		FJsonSerializer::Serialize(Object, Writer);
		return Out;
	}

	TUniquePtr<FUWScheduleLuaExtension> GRegisteredExtension;
	int32 GRegistrationRefs = 0;
}

namespace UWScheduleLua
{
	void AddRef()
	{
		if (GRegistrationRefs++ == 0)
		{
			GRegisteredExtension = MakeUnique<FUWScheduleLuaExtension>();
			if (!FUWLuaExtensionRegistry::Register(GRegisteredExtension.Get()))
			{
				GRegisteredExtension.Reset();
			}
		}
	}

	void Release()
	{
		if (GRegistrationRefs <= 0)
		{
			return;
		}
		if (--GRegistrationRefs == 0 && GRegisteredExtension.IsValid())
		{
			FUWLuaExtensionRegistry::Unregister(GRegisteredExtension.Get());
			GRegisteredExtension.Reset();
		}
	}
}

FUWScheduleLuaExtension::FUWScheduleLuaExtension(UUWScheduleSubsystem* InBoundSubsystem)
	: BoundSubsystem(InBoundSubsystem)
{
}

FString FUWScheduleLuaExtension::GetTableName() const
{
	return TEXT("schedule");
}

TArray<FString> FUWScheduleLuaExtension::GetFunctionNames() const
{
	return { Fn_GetTime, Fn_SetTime, Fn_SkipTo, Fn_ResetCycle, Fn_SetFlag, Fn_GetFlag,
	         Fn_NpcActivity, Fn_Pause, Fn_Resume, Fn_SetScale };
}

TArray<FString> FUWScheduleLuaExtension::GetApiReferenceLines() const
{
	return
	{
		TEXT("  -- World clock, loop and memory (time-loop / farming-calendar style). Failing calls"),
		TEXT("  -- return nil plus a message: local ok, err = uw.schedule.<fn>(...)"),
		TEXT("  json = uw.schedule.get_time()        -- {\"day\":1,\"hour\":13.5,\"cycle\":0,\"paused\":false,"),
		TEXT("  --       \"mode\":\"Loop\"|\"Calendar\",\"daysPerCycle\":3,\"weekday\":0,\"season\":0,\"timeScale\":1}"),
		TEXT("  ok   = uw.schedule.set_time(day, hour)   -- jump; events in between do NOT fire;"),
		TEXT("  --       hour is 0-23.99 or \"HH:MM\". NPCs are placed where their schedules say."),
		TEXT("  ok   = uw.schedule.skip_to(day, hour)    -- FORWARD only, as if time passed: timed events"),
		TEXT("  --       in between fire, NPCs are caught up mid-walk. Fails for a moment in the past."),
		TEXT("  ok   = uw.schedule.reset_cycle()         -- back to day 1; Cycle flags wiped, events re-armed"),
		TEXT("  ok   = uw.schedule.set_flag(name, value, scope) -- value true/false/integer (default true);"),
		TEXT("  --       scope \"cycle\" (default, wiped on reset) or \"permanent\" (survives the loop)"),
		TEXT("  n    = uw.schedule.get_flag(name)        -- integer as string; unset flags read \"0\""),
		TEXT("  tag  = uw.schedule.npc_activity(actor)   -- e.g. \"UW.Schedule.Activity.Work\"; \"\" if none;"),
		TEXT("  --       actor is the id uw.spawn returned (name or label of an NPC with a UW Schedule)"),
		TEXT("  ok   = uw.schedule.pause()  /  uw.schedule.resume()  /  uw.schedule.set_scale(x)"),
		TEXT("  -- Example: the postman only delivers after the player fixed the bridge, for good."),
		TEXT("  --   uw.schedule.set_flag(\"BridgeFixed\", true, \"permanent\")"),
		TEXT("  --   uw.schedule.skip_to(2, \"06:00\")"),
		TEXT("  --   if uw.schedule.npc_activity(\"Postman_1\") == \"UW.Schedule.Activity.Work\" then"),
		TEXT("  --     uw.progress(\"Postman is on his round\") end")
	};
}

UUWScheduleSubsystem* FUWScheduleLuaExtension::ResolveSubsystem() const
{
	if (BoundSubsystem.IsValid())
	{
		return BoundSubsystem.Get();
	}
	if (!GEngine)
	{
		return nullptr;
	}
	UUWScheduleSubsystem* ClientFallback = nullptr;
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		UWorld* World = Context.World();
		if (!World || (Context.WorldType != EWorldType::PIE && Context.WorldType != EWorldType::Game))
		{
			continue;
		}
		if (UUWScheduleSubsystem* Subsystem = World->GetSubsystem<UUWScheduleSubsystem>())
		{
			// The authority is where writes mean something; a client copy would refuse them.
			if (!Subsystem->IsClientMirror())
			{
				return Subsystem;
			}
			ClientFallback = ClientFallback ? ClientFallback : Subsystem;
		}
	}
	return ClientFallback;
}

bool FUWScheduleLuaExtension::CallFunction(const FString& FunctionName, const TArray<FString>& Args, FString& OutResult) const
{
	UUWScheduleSubsystem* Subsystem = ResolveSubsystem();
	if (!Subsystem)
	{
		OutResult = TEXT("No running game world with a schedule subsystem.");
		return false;
	}
	auto Arg = [&Args](int32 Index) -> FString { return Args.IsValidIndex(Index) ? Args[Index].TrimStartAndEnd() : FString(); };

	if (FunctionName == Fn_GetTime)
	{
		const FUWCycleClock& Clock = Subsystem->GetClock();
		const TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetNumberField(TEXT("day"), Clock.GetDay());
		Object->SetNumberField(TEXT("hour"), FMath::RoundToDouble(Clock.GetTimeOfDay() * 1000.0) / 1000.0);
		Object->SetNumberField(TEXT("cycle"), Clock.CycleIndex);
		Object->SetBoolField(TEXT("paused"), Clock.bPaused);
		Object->SetBoolField(TEXT("held"), Clock.bHeldAtCycleEnd);
		Object->SetStringField(TEXT("mode"), Clock.Mode == EUWCycleMode::Loop ? TEXT("Loop") : TEXT("Calendar"));
		Object->SetNumberField(TEXT("daysPerCycle"), Clock.SafeDaysPerCycle());
		Object->SetNumberField(TEXT("weekday"), Clock.GetWeekday());
		Object->SetNumberField(TEXT("season"), Clock.GetSeason());
		Object->SetNumberField(TEXT("timeScale"), Clock.TimeScale);
		OutResult = ToJson(Object);
		return true;
	}

	if (FunctionName == Fn_SetTime || FunctionName == Fn_SkipTo)
	{
		int32 Day = 0;
		float Hour = 0.f;
		if (!ParseDay(Arg(0), Day) || !ParseHour(Arg(1), Hour))
		{
			OutResult = FString::Printf(TEXT("%s expects (day, hour) - e.g. (2, 13.5) or (2, \"13:30\")."), *FunctionName);
			return false;
		}
		const bool bOk = FunctionName == Fn_SetTime ? Subsystem->SetTime(Day, Hour) : Subsystem->SkipTo(Day, Hour, true);
		if (!bOk)
		{
			OutResult = FunctionName == Fn_SetTime
				? FString::Printf(TEXT("set_time: day %d hour %.2f is outside the cycle (days 1-%d, hours 0-23.99)."), Day, Hour, Subsystem->GetClock().SafeDaysPerCycle())
				: FString::Printf(TEXT("skip_to: day %d hour %.2f is not ahead of now (day %d, %.2f) in this cycle; use set_time or reset_cycle."),
					Day, Hour, Subsystem->GetDay(), Subsystem->GetTimeOfDay());
			return false;
		}
		OutResult = TEXT("true");
		return true;
	}

	if (FunctionName == Fn_ResetCycle)
	{
		Subsystem->ResetCycle();
		OutResult = TEXT("true");
		return true;
	}

	if (FunctionName == Fn_SetFlag)
	{
		const FString Name = Arg(0);
		int32 Value = 0;
		if (Name.IsEmpty() || !ParseFlagValue(Arg(1), Value))
		{
			OutResult = TEXT("set_flag expects (name, true|false|integer, \"cycle\"|\"permanent\").");
			return false;
		}
		const FString ScopeText = Arg(2);
		EUWFlagScope Scope = EUWFlagScope::Cycle;
		if (ScopeText.Equals(TEXT("permanent"), ESearchCase::IgnoreCase))
		{
			Scope = EUWFlagScope::Permanent;
		}
		else if (!ScopeText.IsEmpty() && !ScopeText.Equals(TEXT("cycle"), ESearchCase::IgnoreCase))
		{
			OutResult = FString::Printf(TEXT("set_flag: unknown scope \"%s\" (use \"cycle\" or \"permanent\")."), *ScopeText);
			return false;
		}
		Subsystem->SetFlagInt(FName(*Name), Value, Scope);
		OutResult = TEXT("true");
		return true;
	}

	if (FunctionName == Fn_GetFlag)
	{
		if (Arg(0).IsEmpty())
		{
			OutResult = TEXT("get_flag expects a flag name.");
			return false;
		}
		OutResult = FString::FromInt(Subsystem->GetFlagInt(FName(*Arg(0))));
		return true;
	}

	if (FunctionName == Fn_NpcActivity)
	{
		const FString Id = Arg(0);
		if (Id.IsEmpty())
		{
			OutResult = TEXT("npc_activity expects an actor id.");
			return false;
		}
		// Only actors that actually have a schedule: a substring search over the whole world
		// would happily answer for the wrong "Guard".
		for (UUWScheduleComponent* Component : Subsystem->GetScheduleComponents())
		{
			const AActor* Owner = Component->GetOwner();
			if (Owner && (Owner->GetName() == Id || Owner->GetActorNameOrLabel() == Id))
			{
				OutResult = Component->GetCurrentActivity().IsValid() ? Component->GetCurrentActivity().ToString() : FString();
				return true;
			}
		}
		OutResult = FString::Printf(TEXT("npc_activity: no actor \"%s\" with a UW Schedule component."), *Id);
		return false;
	}

	if (FunctionName == Fn_Pause)
	{
		Subsystem->Pause();
		OutResult = TEXT("true");
		return true;
	}

	if (FunctionName == Fn_Resume)
	{
		Subsystem->Resume();
		OutResult = TEXT("true");
		return true;
	}

	if (FunctionName == Fn_SetScale)
	{
		const FString Text = Arg(0);
		if (!Text.IsNumeric() || FCString::Atof(*Text) < 0.f)
		{
			OutResult = TEXT("set_scale expects a number >= 0.");
			return false;
		}
		Subsystem->SetTimeScale(FCString::Atof(*Text));
		OutResult = TEXT("true");
		return true;
	}

	OutResult = FString::Printf(TEXT("uw.schedule has no function \"%s\"."), *FunctionName);
	return false;
}
