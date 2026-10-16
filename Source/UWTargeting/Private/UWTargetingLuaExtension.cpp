// Copyright NALWorlds Team. All Rights Reserved.

#include "UWTargetingLuaExtension.h"
#include "UWLockOnComponent.h"
#include "UWTargetableComponent.h"
#include "UWTargetingSubsystem.h"

#include "Agent/UWAgentTarget.h"
#include "Dom/JsonObject.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace UWTargetingLuaPrivate
{
	const TCHAR* Fn_ListTargetables = TEXT("list_targetables");
	const TCHAR* Fn_Lock = TEXT("lock");
	const TCHAR* Fn_Unlock = TEXT("unlock");
	const TCHAR* Fn_GetTarget = TEXT("get_target");
	const TCHAR* Fn_SetTargetable = TEXT("set_targetable");
	const TCHAR* Fn_SoftTarget = TEXT("soft_target");

	FString Arg(const TArray<FString>& Args, int32 Index)
	{
		return Args.IsValidIndex(Index) ? Args[Index].TrimStartAndEnd() : FString();
	}

	bool ParseBool(const FString& Value, bool& bOut)
	{
		if (Value.Equals(TEXT("true"), ESearchCase::IgnoreCase) || Value == TEXT("1"))
		{
			bOut = true;
			return true;
		}
		if (Value.Equals(TEXT("false"), ESearchCase::IgnoreCase) || Value == TEXT("0"))
		{
			bOut = false;
			return true;
		}
		return false;
	}

	FString RejectText(EUWTargetRejectReason Reason)
	{
		switch (Reason)
		{
		case EUWTargetRejectReason::Disabled:    return TEXT("target is not targetable (no UUWTargetableComponent, disabled, or lock-on disabled)");
		case EUWTargetRejectReason::OutOfRange:  return TEXT("target is out of lock range");
		case EUWTargetRejectReason::FilteredOut: return TEXT("target does not pass the lock-on tag filter");
		case EUWTargetRejectReason::AtCapacity:  return TEXT("target already has its maximum number of lockers");
		case EUWTargetRejectReason::Self:        return TEXT("cannot lock onto yourself");
		default:                                 return TEXT("lock refused");
		}
	}
}

using namespace UWTargetingLuaPrivate;

FUWTargetingLuaExtension::FUWTargetingLuaExtension(TFunction<UWorld*()> InWorldProvider)
	: WorldProvider(MoveTemp(InWorldProvider))
{
}

FString FUWTargetingLuaExtension::GetTableName() const
{
	return TEXT("targeting");
}

TArray<FString> FUWTargetingLuaExtension::GetFunctionNames() const
{
	return { Fn_ListTargetables, Fn_Lock, Fn_Unlock, Fn_GetTarget, Fn_SetTargetable, Fn_SoftTarget };
}

TArray<FString> FUWTargetingLuaExtension::GetApiReferenceLines() const
{
	// Written for the model: the two things it cannot guess are the optional trailing locker
	// argument and that lock() ignores the view cone while TryLockBest-style acquisition does not.
	return {
		TEXT("  -- Lock-on (Z-targeting). Failing calls return nil, message. [locker] = actor with UUWLockOnComponent (default: player pawn)."),
		TEXT("  uw.targeting.list_targetables() -> JSON array [{id,label,targetable,x,y,z,priority,lockers,max_lockers,points}]"),
		TEXT("  uw.targeting.lock(target_id [, locker]) -> locked target id   (checks enabled/filter/capacity/range, not view cone or sight)"),
		TEXT("  uw.targeting.unlock([locker]) -> true"),
		TEXT("  uw.targeting.get_target([locker]) -> target id, or \"\" when nothing is locked"),
		TEXT("  uw.targeting.set_targetable(actor_id, true|false) -> true|false (new state; disabling releases current lockers)"),
		TEXT("  uw.targeting.soft_target(cone_deg, range_cm [, locker]) -> best visible target id in the cone without locking, or \"\""),
		TEXT("  Example: local t = assert(uw.targeting.lock(\"Goblin_2\")); uw.progress(\"locked \" .. t); uw.targeting.set_targetable(t, false)"),
	};
}

AActor* FUWTargetingLuaExtension::FindActor(UWorld* World, const FString& ActorId)
{
	return ActorId.IsEmpty() ? nullptr : UUWAgentTarget::FindActorById(World, ActorId);
}

UUWLockOnComponent* FUWTargetingLuaExtension::FindLockOn(UWorld* World, const FString& LockerId)
{
	if (!World)
	{
		return nullptr;
	}

	auto FromActor = [](AActor* Actor) -> UUWLockOnComponent*
	{
		if (!Actor)
		{
			return nullptr;
		}
		if (UUWLockOnComponent* Direct = Actor->FindComponentByClass<UUWLockOnComponent>())
		{
			return Direct;
		}
		// The component may sit on the controller while the id names the pawn, or vice versa.
		if (const APawn* Pawn = Cast<APawn>(Actor))
		{
			return Pawn->GetController() ? Pawn->GetController()->FindComponentByClass<UUWLockOnComponent>() : nullptr;
		}
		if (const AController* Controller = Cast<AController>(Actor))
		{
			return Controller->GetPawn() ? Controller->GetPawn()->FindComponentByClass<UUWLockOnComponent>() : nullptr;
		}
		return nullptr;
	};

	if (!LockerId.IsEmpty())
	{
		return FromActor(UUWAgentTarget::FindActorById(World, LockerId));
	}
	if (UUWLockOnComponent* Player = FromActor(UUWAgentTarget::Resolve(World, FString())))
	{
		return Player;
	}
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (UUWLockOnComponent* Any = It->FindComponentByClass<UUWLockOnComponent>())
		{
			return Any;
		}
	}
	return nullptr;
}

bool FUWTargetingLuaExtension::CallFunction(const FString& FunctionName, const TArray<FString>& Args, FString& OutResult) const
{
	UWorld* World = WorldProvider ? WorldProvider() : nullptr;
	if (!World)
	{
		OutResult = TEXT("no game world");
		return false;
	}

	if (FunctionName == Fn_ListTargetables)
	{
		TArray<TSharedPtr<FJsonValue>> Items;
		if (const UUWTargetingSubsystem* Subsystem = World->GetSubsystem<UUWTargetingSubsystem>())
		{
			for (const UUWTargetableComponent* Targetable : Subsystem->GetTargetables())
			{
				const AActor* Owner = Targetable->GetOwner();
				if (!Owner)
				{
					continue;
				}
				const FVector Location = Targetable->GetTargetPointLocation(0);
				const TSharedRef<FJsonObject> Item = MakeShared<FJsonObject>();
				Item->SetStringField(TEXT("id"), Owner->GetName());
				Item->SetStringField(TEXT("label"), Owner->GetActorNameOrLabel());
				Item->SetBoolField(TEXT("targetable"), Targetable->IsTargetable());
				Item->SetNumberField(TEXT("x"), Location.X);
				Item->SetNumberField(TEXT("y"), Location.Y);
				Item->SetNumberField(TEXT("z"), Location.Z);
				Item->SetNumberField(TEXT("priority"), Targetable->Priority);
				Item->SetNumberField(TEXT("lockers"), Targetable->GetLockerCount());
				Item->SetNumberField(TEXT("max_lockers"), Targetable->MaxLockers);
				Item->SetNumberField(TEXT("points"), Targetable->GetNumTargetPoints());
				Items.Add(MakeShared<FJsonValueObject>(Item));
			}
		}
		FString Json;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json);
		FJsonSerializer::Serialize(Items, Writer);
		OutResult = Json;
		return true;
	}

	if (FunctionName == Fn_SetTargetable)
	{
		AActor* Actor = FindActor(World, Arg(Args, 0));
		UUWTargetableComponent* Targetable = Actor ? Actor->FindComponentByClass<UUWTargetableComponent>() : nullptr;
		if (!Targetable)
		{
			OutResult = FString::Printf(TEXT("'%s' has no UUWTargetableComponent"), *Arg(Args, 0));
			return false;
		}
		bool bValue = false;
		if (!ParseBool(Arg(Args, 1), bValue))
		{
			OutResult = TEXT("second argument must be true or false");
			return false;
		}
		Targetable->SetTargetable(bValue);
		OutResult = Targetable->IsTargetable() ? TEXT("true") : TEXT("false");
		return true;
	}

	// Everything else acts through a lock-on component named by the last, optional argument.
	const int32 LockerArg = (FunctionName == Fn_Lock) ? 1 : (FunctionName == Fn_SoftTarget ? 2 : 0);
	UUWLockOnComponent* LockOn = FindLockOn(World, Arg(Args, LockerArg));
	if (!LockOn)
	{
		OutResult = Arg(Args, LockerArg).IsEmpty()
			? FString(TEXT("no UUWLockOnComponent on the player pawn/controller or anywhere in the world"))
			: FString::Printf(TEXT("'%s' has no UUWLockOnComponent"), *Arg(Args, LockerArg));
		return false;
	}

	if (FunctionName == Fn_Lock)
	{
		AActor* Target = FindActor(World, Arg(Args, 0));
		if (!Target)
		{
			OutResult = FString::Printf(TEXT("actor '%s' not found"), *Arg(Args, 0));
			return false;
		}
		const EUWTargetRejectReason Reason = LockOn->CanLockOnto(Target);
		if (Reason != EUWTargetRejectReason::None)
		{
			OutResult = RejectText(Reason);
			return false;
		}
		if (!LockOn->LockOnto(Target))
		{
			OutResult = TEXT("lock refused: this machine does not control the locker");
			return false;
		}
		OutResult = Target->GetName();
		return true;
	}

	if (FunctionName == Fn_Unlock)
	{
		LockOn->Unlock();
		OutResult = TEXT("true");
		return true;
	}

	if (FunctionName == Fn_GetTarget)
	{
		const AActor* Target = LockOn->GetTargetActor();
		OutResult = Target ? Target->GetName() : FString();
		return true;
	}

	if (FunctionName == Fn_SoftTarget)
	{
		const FString ConeText = Arg(Args, 0);
		const FString RangeText = Arg(Args, 1);
		if (!ConeText.IsNumeric() || !RangeText.IsNumeric())
		{
			OutResult = TEXT("soft_target(cone_deg, range_cm [, locker]) needs two numbers");
			return false;
		}
		const AActor* Target = LockOn->FindSoftTarget(FCString::Atof(*ConeText), FCString::Atof(*RangeText), true);
		OutResult = Target ? Target->GetName() : FString();
		return true;
	}

	OutResult = FString::Printf(TEXT("unknown function '%s'"), *FunctionName);
	return false;
}
