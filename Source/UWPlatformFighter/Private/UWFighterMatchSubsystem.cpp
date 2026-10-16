// Copyright NALWorlds Team. All Rights Reserved.

#include "UWFighterMatchSubsystem.h"

#include "UWBlastZone.h"
#include "UWFighterComponent.h"
#include "UWFighterLuaExtension.h"
#include "UWFighterRuleset.h"
#include "UWPlatformFighterModule.h"
#include "UWPlatformFighterTags.h"

#include "Core/UWLuaExtensionRegistry.h"
#include "Engine/World.h"
#include "GameFramework/GameplayMessageSubsystem.h"

namespace UWFighterMatchPrivate
{
	/**
	 * One `uw.fighter` table per process, shared by every live match subsystem.
	 *
	 * The editor world, a PIE world and a headless test world can all have a subsystem at once,
	 * and the registry refuses a second owner of one table name, so registration is ref-counted
	 * and the extension routes each call to the most recently created live world.
	 */
	TArray<TWeakObjectPtr<UUWFighterMatchSubsystem>>& LiveSubsystems()
	{
		static TArray<TWeakObjectPtr<UUWFighterMatchSubsystem>> List;
		return List;
	}

	TUniquePtr<FUWFighterLuaExtension>& Extension()
	{
		static TUniquePtr<FUWFighterLuaExtension> Instance;
		return Instance;
	}
}

UUWFighterMatchSubsystem* FUWFighterLuaExtension::ResolveSubsystem()
{
	TArray<TWeakObjectPtr<UUWFighterMatchSubsystem>>& List = UWFighterMatchPrivate::LiveSubsystems();
	for (int32 Index = List.Num() - 1; Index >= 0; --Index)
	{
		if (UUWFighterMatchSubsystem* Subsystem = List[Index].Get())
		{
			if (Subsystem->GetWorld())
			{
				return Subsystem;
			}
		}
	}
	return nullptr;
}

// ---------------------------------------------------------------------------------------------
// Lifecycle
// ---------------------------------------------------------------------------------------------

bool UUWFighterMatchSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer))
	{
		return false;
	}
	const UWorld* World = Cast<UWorld>(Outer);
	// Matches only happen in played worlds; the editor's own world never fights.
	return World && (World->WorldType == EWorldType::Game || World->WorldType == EWorldType::PIE);
}

void UUWFighterMatchSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	using namespace UWFighterMatchPrivate;
	LiveSubsystems().Add(this);
	if (!Extension().IsValid())
	{
		Extension() = MakeUnique<FUWFighterLuaExtension>();
		if (!FUWLuaExtensionRegistry::Register(Extension().Get()))
		{
			UE_LOG(LogUWPlatformFighter, Warning, TEXT("uw.fighter could not be registered; the table name is taken."));
			Extension().Reset();
		}
	}
}

void UUWFighterMatchSubsystem::Deinitialize()
{
	using namespace UWFighterMatchPrivate;
	LiveSubsystems().RemoveAll([this](const TWeakObjectPtr<UUWFighterMatchSubsystem>& Entry)
	{
		return !Entry.IsValid() || Entry.Get() == this;
	});
	if (LiveSubsystems().Num() == 0 && Extension().IsValid())
	{
		FUWLuaExtensionRegistry::Unregister(Extension().Get());
		Extension().Reset();
	}

	Fighters.Reset();
	BlastZones.Reset();
	bMatchActive = false;
	Super::Deinitialize();
}

void UUWFighterMatchSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	AdvanceMatchTime(DeltaTime);
}

TStatId UUWFighterMatchSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UUWFighterMatchSubsystem, STATGROUP_Tickables);
}

// ---------------------------------------------------------------------------------------------
// Registration
// ---------------------------------------------------------------------------------------------

void UUWFighterMatchSubsystem::RegisterFighter(UUWFighterComponent* Fighter)
{
	if (Fighter && !Fighters.Contains(Fighter))
	{
		Fighters.Add(Fighter);
	}
}

void UUWFighterMatchSubsystem::UnregisterFighter(UUWFighterComponent* Fighter)
{
	Fighters.RemoveAll([Fighter](const TWeakObjectPtr<UUWFighterComponent>& Entry)
	{
		return !Entry.IsValid() || Entry.Get() == Fighter;
	});
	if (bMatchActive && Mode == EUWFighterMatchMode::Stock)
	{
		// Someone leaving mid-match can hand the win to the last one standing.
		CheckStockWinner();
	}
}

void UUWFighterMatchSubsystem::RegisterBlastZone(AUWBlastZone* Zone)
{
	if (Zone && !BlastZones.Contains(Zone))
	{
		BlastZones.Add(Zone);
	}
}

void UUWFighterMatchSubsystem::UnregisterBlastZone(AUWBlastZone* Zone)
{
	BlastZones.RemoveAll([Zone](const TWeakObjectPtr<AUWBlastZone>& Entry)
	{
		return !Entry.IsValid() || Entry.Get() == Zone;
	});
}

TArray<UUWFighterComponent*> UUWFighterMatchSubsystem::GetFighters() const
{
	TArray<UUWFighterComponent*> Out;
	for (const TWeakObjectPtr<UUWFighterComponent>& Entry : Fighters)
	{
		if (UUWFighterComponent* Fighter = Entry.Get())
		{
			Out.Add(Fighter);
		}
	}
	return Out;
}

bool UUWFighterMatchSubsystem::IsOneVsOne() const
{
	return GetFighters().Num() == 2;
}

const FUWFighterRules* UUWFighterMatchSubsystem::GetRulesOverride() const
{
	return DefaultRuleset ? &DefaultRuleset->Rules : nullptr;
}

int32 UUWFighterMatchSubsystem::GetScore(const UUWFighterComponent* Fighter)
{
	return Fighter ? Fighter->GetKOCount() - Fighter->GetFallCount() : 0;
}

// ---------------------------------------------------------------------------------------------
// Match flow
// ---------------------------------------------------------------------------------------------

bool UUWFighterMatchSubsystem::StartMatch(int32 StocksPerFighter, float InTimeLimitSeconds)
{
	const TArray<UUWFighterComponent*> Current = GetFighters();
	if (Current.Num() == 0)
	{
		UE_LOG(LogUWPlatformFighter, Warning, TEXT("StartMatch: no fighters registered."));
		return false;
	}
	if (StocksPerFighter <= 0 && InTimeLimitSeconds <= 0.f)
	{
		UE_LOG(LogUWPlatformFighter, Warning, TEXT("StartMatch: a match needs stocks or a time limit."));
		return false;
	}

	Mode = StocksPerFighter > 0 ? EUWFighterMatchMode::Stock : EUWFighterMatchMode::Time;
	TimeLimitSeconds = FMath::Max(0.f, InTimeLimitSeconds);
	TimeRemaining = TimeLimitSeconds;
	Winner.Reset();
	bMatchActive = true;

	for (UUWFighterComponent* Fighter : Current)
	{
		Fighter->ResetForMatch(Mode == EUWFighterMatchMode::Stock ? StocksPerFighter : INDEX_NONE);
	}

	FUWFighterMatchMessage Message;
	Message.Mode = Mode;
	Message.ParticipantCount = Current.Num();
	Broadcast(UWFighterTags::Message_MatchStart, Message);
	return true;
}

void UUWFighterMatchSubsystem::AdvanceMatchTime(float DeltaSeconds)
{
	if (!bMatchActive || TimeLimitSeconds <= 0.f)
	{
		return;
	}
	TimeRemaining -= DeltaSeconds;
	if (TimeRemaining <= 0.f)
	{
		TimeRemaining = 0.f;
		EndMatchOnTime();
	}
}

void UUWFighterMatchSubsystem::NotifyFighterHit(UUWFighterComponent* Victim, AActor* Attacker, const FUWHitResult& Result)
{
	const UWorld* World = GetWorld();
	if (!Victim || !World || !UGameplayMessageSubsystem::HasInstance(World))
	{
		return;
	}
	FUWFighterHitMessage Message;
	Message.Victim = Victim->GetOwner();
	Message.Attacker = Attacker;
	Message.Result = Result;
	UGameplayMessageSubsystem::Get(World).BroadcastMessage(UWFighterTags::Message_Hit.GetTag(), Message);
}

void UUWFighterMatchSubsystem::NotifyFighterKO(UUWFighterComponent* Victim, AActor* Killer)
{
	if (!Victim)
	{
		return;
	}
	OnFighterKO.Broadcast(Victim->GetOwner(), Killer, Victim->GetStocks());

	const UWorld* World = GetWorld();
	if (World && UGameplayMessageSubsystem::HasInstance(World))
	{
		FUWFighterKOMessage Message;
		Message.Victim = Victim->GetOwner();
		Message.Killer = Killer;
		Message.StocksRemaining = Victim->GetStocks();
		UGameplayMessageSubsystem::Get(World).BroadcastMessage(UWFighterTags::Message_KO.GetTag(), Message);
	}

	if (bMatchActive && Mode == EUWFighterMatchMode::Stock)
	{
		CheckStockWinner();
	}
}

void UUWFighterMatchSubsystem::CheckStockWinner()
{
	const TArray<UUWFighterComponent*> Current = GetFighters();
	TArray<UUWFighterComponent*> Alive;
	for (UUWFighterComponent* Fighter : Current)
	{
		if (Fighter->GetStocks() != 0)
		{
			Alive.Add(Fighter);
		}
	}

	if (Current.Num() >= 2 && Alive.Num() <= 1)
	{
		EndMatch(Alive.Num() == 1 ? Alive[0]->GetOwner() : nullptr);
	}
	else if (Current.Num() == 1 && Alive.Num() == 0)
	{
		// Solo practice: running out of stocks ends it with nobody winning.
		EndMatch(nullptr);
	}
}

void UUWFighterMatchSubsystem::EndMatchOnTime()
{
	const TArray<UUWFighterComponent*> Current = GetFighters();
	UUWFighterComponent* Best = nullptr;
	bool bTie = false;

	for (UUWFighterComponent* Fighter : Current)
	{
		if (!Best)
		{
			Best = Fighter;
			bTie = false;
			continue;
		}

		// Stock match on time: more stocks, then lower percent. Time match: higher score.
		int32 Compare = 0;
		if (Mode == EUWFighterMatchMode::Stock)
		{
			Compare = Fighter->GetStocks() - Best->GetStocks();
			if (Compare == 0)
			{
				const float Diff = Best->GetPercent() - Fighter->GetPercent();
				Compare = FMath::IsNearlyZero(Diff) ? 0 : (Diff > 0.f ? 1 : -1);
			}
		}
		else
		{
			Compare = GetScore(Fighter) - GetScore(Best);
		}

		if (Compare > 0)
		{
			Best = Fighter;
			bTie = false;
		}
		else if (Compare == 0)
		{
			bTie = true;
		}
	}

	// A tie is reported as a draw; sudden death is a game-mode decision layered on top.
	EndMatch((Best && !bTie) ? Best->GetOwner() : nullptr);
}

void UUWFighterMatchSubsystem::EndMatch(AActor* InWinner)
{
	if (!bMatchActive)
	{
		return;
	}
	bMatchActive = false;
	Winner = InWinner;

	UE_LOG(LogUWPlatformFighter, Log, TEXT("Match ended; winner %s"), *GetNameSafe(InWinner));
	OnMatchEnded.Broadcast(InWinner);

	FUWFighterMatchMessage Message;
	Message.Mode = Mode;
	Message.Winner = InWinner;
	Message.ParticipantCount = GetFighters().Num();
	Broadcast(UWFighterTags::Message_MatchEnd, Message);
}

void UUWFighterMatchSubsystem::Broadcast(const FGameplayTag& Channel, const FUWFighterMatchMessage& Message) const
{
	const UWorld* World = GetWorld();
	if (World && UGameplayMessageSubsystem::HasInstance(World))
	{
		UGameplayMessageSubsystem::Get(World).BroadcastMessage(Channel, Message);
	}
}

// ---------------------------------------------------------------------------------------------
// Respawn
// ---------------------------------------------------------------------------------------------

bool UUWFighterMatchSubsystem::GetRespawnLocation(const UUWFighterComponent* Fighter, FVector& OutLocation) const
{
	TArray<FVector> Candidates;
	for (const TWeakObjectPtr<AUWBlastZone>& Entry : BlastZones)
	{
		if (const AUWBlastZone* Zone = Entry.Get())
		{
			Candidates.Append(Zone->GetRespawnLocations());
		}
	}
	if (Candidates.Num() == 0)
	{
		return false;
	}

	TArray<FVector> Others;
	for (const UUWFighterComponent* Other : GetFighters())
	{
		if (Other != Fighter && Other->GetOwner() && Other->GetFighterState() != EUWFighterState::KO)
		{
			Others.Add(Other->GetOwner()->GetActorLocation());
		}
	}

	// Farthest from the nearest opponent, so nobody respawns into a waiting attack.
	int32 BestIndex = 0;
	double BestDistance = -1.0;
	for (int32 Index = 0; Index < Candidates.Num(); ++Index)
	{
		double Nearest = TNumericLimits<double>::Max();
		for (const FVector& Other : Others)
		{
			Nearest = FMath::Min(Nearest, FVector::DistSquared(Candidates[Index], Other));
		}
		if (Nearest > BestDistance)
		{
			BestDistance = Nearest;
			BestIndex = Index;
		}
	}
	OutLocation = Candidates[BestIndex];
	return true;
}
