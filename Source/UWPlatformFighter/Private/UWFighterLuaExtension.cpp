// Copyright NALWorlds Team. All Rights Reserved.

#include "UWFighterLuaExtension.h"

#include "UWFighterComponent.h"
#include "UWFighterMatchSubsystem.h"

#include "EngineUtils.h"
#include "Engine/World.h"

namespace UWFighterLuaPrivate
{
	bool ParseNumber(const TArray<FString>& Args, int32 Index, const TCHAR* Name, double& Out, FString& OutError)
	{
		if (!Args.IsValidIndex(Index) || Args[Index].IsEmpty())
		{
			OutError = FString::Printf(TEXT("missing argument '%s'"), Name);
			return false;
		}
		if (!FCString::IsNumeric(*Args[Index]))
		{
			OutError = FString::Printf(TEXT("argument '%s' must be a number, got '%s'"), Name, *Args[Index]);
			return false;
		}
		Out = FCString::Atod(*Args[Index]);
		return true;
	}

	const TCHAR* StateName(EUWFighterState State)
	{
		switch (State)
		{
		case EUWFighterState::Idle: return TEXT("idle");
		case EUWFighterState::Hitlag: return TEXT("hitlag");
		case EUWFighterState::Hitstun: return TEXT("hitstun");
		case EUWFighterState::Tumble: return TEXT("tumble");
		case EUWFighterState::Shield: return TEXT("shield");
		case EUWFighterState::ShieldBreak: return TEXT("shield_break");
		case EUWFighterState::Invincible: return TEXT("invincible");
		case EUWFighterState::KO: return TEXT("ko");
		}
		return TEXT("unknown");
	}

	AActor* FindActorByName(UWorld* World, const FString& Name)
	{
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if (It->GetName() == Name)
			{
				return *It;
			}
#if WITH_EDITOR
			if (It->GetActorLabel() == Name)
			{
				return *It;
			}
#endif
		}
		return nullptr;
	}
}

TArray<FString> FUWFighterLuaExtension::GetFunctionNames() const
{
	return { TEXT("get_percent"), TEXT("set_percent"), TEXT("hit"), TEXT("get_stocks"),
	         TEXT("get_state"), TEXT("start_match") };
}

TArray<FString> FUWFighterLuaExtension::GetApiReferenceLines() const
{
	return {
		TEXT("  -- uw.fighter: platform-fighter combat (actors need a UWFighterComponent)"),
		TEXT("  uw.fighter.get_percent(actor) -> number            -- damage percent"),
		TEXT("  uw.fighter.set_percent(actor, percent) -> number   -- returns the clamped value"),
		TEXT("  uw.fighter.hit(attacker, victim, damage, angle, bkb, kbg) -> json"),
		TEXT("      -- angle in degrees (0 = away from attacker, 90 = up, 361 = Sakurai angle);"),
		TEXT("      -- attacker may be \"\" for a hazard. Returns {hit,shielded,ignored,damage,percent,"),
		TEXT("      --  knockback,angle,hitstun,hitlag,tumble}"),
		TEXT("  uw.fighter.get_stocks(actor) -> integer            -- -1 means infinite (time match)"),
		TEXT("  uw.fighter.get_state(actor) -> string              -- idle|hitlag|hitstun|tumble|shield|shield_break|invincible|ko"),
		TEXT("  uw.fighter.start_match(stocks, time_seconds) -> integer participants"),
		TEXT("      -- stocks <= 0 makes a time match (needs time_seconds > 0)"),
		TEXT("  Example:"),
		TEXT("    uw.fighter.start_match(3, 0)"),
		TEXT("    local r = uw.fighter.hit(\"Brawler_1\", \"Brawler_2\", 12, 361, 40, 90)"),
		TEXT("    uw.progress(\"Brawler_2 at \" .. uw.fighter.get_percent(\"Brawler_2\") .. \"%\")"),
	};
}

UUWFighterComponent* FUWFighterLuaExtension::FindFighter(UWorld* World, const FString& ActorName, FString& OutError)
{
	if (!World)
	{
		OutError = TEXT("no game world is running");
		return nullptr;
	}
	if (ActorName.IsEmpty())
	{
		OutError = TEXT("actor name is empty");
		return nullptr;
	}
	AActor* Actor = UWFighterLuaPrivate::FindActorByName(World, ActorName);
	if (!Actor)
	{
		OutError = FString::Printf(TEXT("no actor named '%s'"), *ActorName);
		return nullptr;
	}
	if (UUWFighterComponent* Fighter = Actor->FindComponentByClass<UUWFighterComponent>())
	{
		return Fighter;
	}
	OutError = FString::Printf(TEXT("actor '%s' has no UWFighterComponent"), *ActorName);
	return nullptr;
}

bool FUWFighterLuaExtension::CallFunction(const FString& FunctionName, const TArray<FString>& Args, FString& OutResult) const
{
	using namespace UWFighterLuaPrivate;

	UUWFighterMatchSubsystem* Match = ResolveSubsystem();
	UWorld* World = Match ? Match->GetWorld() : nullptr;
	if (!World)
	{
		OutResult = TEXT("no game world with a fighter match is running");
		return false;
	}

	if (FunctionName == TEXT("start_match"))
	{
		double StocksArg = 0.0;
		double TimeArg = 0.0;
		if (!ParseNumber(Args, 0, TEXT("stocks"), StocksArg, OutResult))
		{
			return false;
		}
		if (Args.IsValidIndex(1) && !Args[1].IsEmpty() && !ParseNumber(Args, 1, TEXT("time_seconds"), TimeArg, OutResult))
		{
			return false;
		}
		if (!Match->StartMatch(FMath::TruncToInt(StocksArg), static_cast<float>(TimeArg)))
		{
			OutResult = TEXT("match not started: no fighters registered, or neither stocks nor a time limit given");
			return false;
		}
		OutResult = FString::FromInt(Match->GetFighters().Num());
		return true;
	}

	if (FunctionName == TEXT("hit"))
	{
		FString Error;
		UUWFighterComponent* Victim = FindFighter(World, Args.IsValidIndex(1) ? Args[1] : FString(), Error);
		if (!Victim)
		{
			OutResult = TEXT("victim: ") + Error;
			return false;
		}

		// The attacker does not have to be a fighter: a hazard or a projectile can hit too.
		AActor* Attacker = nullptr;
		if (Args.IsValidIndex(0) && !Args[0].IsEmpty())
		{
			Attacker = FindActorByName(World, Args[0]);
			if (!Attacker)
			{
				OutResult = FString::Printf(TEXT("attacker: no actor named '%s'"), *Args[0]);
				return false;
			}
		}

		double Damage = 0.0, Angle = 0.0, BKB = 0.0, KBG = 0.0;
		if (!ParseNumber(Args, 2, TEXT("damage"), Damage, OutResult)
			|| !ParseNumber(Args, 3, TEXT("angle"), Angle, OutResult)
			|| !ParseNumber(Args, 4, TEXT("bkb"), BKB, OutResult)
			|| !ParseNumber(Args, 5, TEXT("kbg"), KBG, OutResult))
		{
			return false;
		}

		FUWFighterHitbox Hitbox;
		Hitbox.MoveId = TEXT("Lua");
		Hitbox.Damage = static_cast<float>(FMath::Max(0.0, Damage));
		Hitbox.AngleDeg = static_cast<float>(Angle);
		Hitbox.BaseKnockback = static_cast<float>(FMath::Max(0.0, BKB));
		Hitbox.KnockbackGrowth = static_cast<float>(FMath::Max(0.0, KBG));

		const FUWHitResult R = Victim->ApplyHit(Attacker, Hitbox, FVector2D::ZeroVector);
		OutResult = FString::Printf(
			TEXT("{\"hit\":%s,\"shielded\":%s,\"ignored\":%s,\"damage\":%.3f,\"percent\":%.3f,\"knockback\":%.3f,\"angle\":%.3f,\"hitstun\":%d,\"hitlag\":%d,\"tumble\":%s}"),
			R.bHit ? TEXT("true") : TEXT("false"), R.bShielded ? TEXT("true") : TEXT("false"),
			R.bIgnored ? TEXT("true") : TEXT("false"), R.Damage, R.PercentAfter, R.Knockback,
			R.FinalAngleDeg, R.HitstunFrames, R.HitlagFrames, R.bTumble ? TEXT("true") : TEXT("false"));
		return true;
	}

	// The rest take one actor first.
	FString Error;
	UUWFighterComponent* Fighter = FindFighter(World, Args.IsValidIndex(0) ? Args[0] : FString(), Error);
	if (!Fighter)
	{
		OutResult = Error;
		return false;
	}

	if (FunctionName == TEXT("get_percent"))
	{
		OutResult = FString::SanitizeFloat(Fighter->GetPercent());
		return true;
	}
	if (FunctionName == TEXT("set_percent"))
	{
		double Value = 0.0;
		if (!ParseNumber(Args, 1, TEXT("percent"), Value, OutResult))
		{
			return false;
		}
		Fighter->SetPercent(static_cast<float>(Value));
		OutResult = FString::SanitizeFloat(Fighter->GetPercent());
		return true;
	}
	if (FunctionName == TEXT("get_stocks"))
	{
		OutResult = FString::FromInt(Fighter->GetStocks());
		return true;
	}
	if (FunctionName == TEXT("get_state"))
	{
		OutResult = StateName(Fighter->GetFighterState());
		return true;
	}

	OutResult = FString::Printf(TEXT("unknown function '%s'"), *FunctionName);
	return false;
}
