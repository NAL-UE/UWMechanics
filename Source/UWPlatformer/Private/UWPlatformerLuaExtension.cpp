// Copyright NALWorlds Team. All Rights Reserved.

#include "UWPlatformerLuaExtension.h"

#include "Agent/UWAgentTarget.h"
#include "Dom/JsonObject.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UWPlatformerComponent.h"
#include "UWPlatformerProfile.h"

namespace
{
	const TCHAR* Fn_SetProfile = TEXT("set_profile");
	const TCHAR* Fn_GetState = TEXT("get_state");
	const TCHAR* Fn_SetParam = TEXT("set_param");
	const TCHAR* Fn_GetParam = TEXT("get_param");
	const TCHAR* Fn_Enable = TEXT("enable");
	const TCHAR* Fn_ListPresets = TEXT("list_presets");
	const TCHAR* Fn_ListParams = TEXT("list_params");

	FString StateName(EUWPlatformerState State)
	{
		const UEnum* Enum = StaticEnum<EUWPlatformerState>();
		return Enum ? Enum->GetNameStringByValue(static_cast<int64>(State)) : FString();
	}

	bool ParseBool(const FString& Text, bool& bOut)
	{
		const FString T = Text.TrimStartAndEnd();
		if (T.Equals(TEXT("true"), ESearchCase::IgnoreCase) || T == TEXT("1") || T.Equals(TEXT("on"), ESearchCase::IgnoreCase))
		{
			bOut = true;
			return true;
		}
		if (T.Equals(TEXT("false"), ESearchCase::IgnoreCase) || T == TEXT("0") || T.Equals(TEXT("off"), ESearchCase::IgnoreCase))
		{
			bOut = false;
			return true;
		}
		return false;
	}
}

FUWPlatformerLuaExtension::FUWPlatformerLuaExtension(TFunction<UWorld*()> InWorldGetter)
	: WorldGetter(MoveTemp(InWorldGetter))
{
}

FString FUWPlatformerLuaExtension::GetTableName() const
{
	return TEXT("platformer");
}

TArray<FString> FUWPlatformerLuaExtension::GetFunctionNames() const
{
	return { Fn_SetProfile, Fn_GetState, Fn_SetParam, Fn_GetParam, Fn_Enable, Fn_ListPresets, Fn_ListParams };
}

TArray<FString> FUWPlatformerLuaExtension::GetApiReferenceLines() const
{
	// Written for a model: it cannot guess that set_profile ADDS the component, that "" is the
	// player, or the exact field names, so all three are spelled out with a worked example.
	return {
		TEXT("  -- Platformer movement (coyote time, jump buffer, triple jump, wall kick, ledge grab) on any character."),
		TEXT("  -- actor: id/name/label from uw.spawn or uw.get_actors; \"\" = the local player's pawn."),
		TEXT("  uw.platformer.set_profile(actor, preset) -> preset   -- presets: Classic3D | Precision2D | Floaty; adds the component if missing"),
		TEXT("  uw.platformer.get_state(actor) -> json   -- {state, grounded, jump_stage, air_jumps_used, move, velocity, preset, tags}"),
		TEXT("  uw.platformer.set_param(actor, name, value) -> value   -- any FUWPlatformerSettings field, e.g. MaxAirJumps, CoyoteTime, bWallSlide"),
		TEXT("  uw.platformer.get_param(actor, name) -> value"),
		TEXT("  uw.platformer.enable(actor, true|false) -> bool   -- off restores the character's original movement values"),
		TEXT("  uw.platformer.list_presets() -> \"Classic3D,Precision2D,Floaty\""),
		TEXT("  uw.platformer.list_params() -> comma-separated settings field names"),
		TEXT("  -- example: floaty player with a triple air jump"),
		TEXT("  --   uw.platformer.set_profile(\"\", \"Floaty\")"),
		TEXT("  --   uw.platformer.set_param(\"\", \"MaxAirJumps\", 3)"),
		TEXT("  --   local s = uw.platformer.get_state(\"\")"),
		TEXT("  -- errors return nil, message: local ok, err = uw.platformer.set_param(\"\", \"Nope\", 1)"),
	};
}

bool FUWPlatformerLuaExtension::CallFunction(const FString& FunctionName, const TArray<FString>& Args, FString& OutResult) const
{
	auto Arg = [&Args](int32 Index) -> FString { return Args.IsValidIndex(Index) ? Args[Index] : FString(); };
	auto Fail = [&OutResult](const FString& Message) { OutResult = Message; return false; };

	if (FunctionName == Fn_ListPresets)
	{
		TArray<FString> Names;
		for (const FName& Name : UUWPlatformerProfile::GetPresetNames())
		{
			Names.Add(Name.ToString());
		}
		OutResult = FString::Join(Names, TEXT(","));
		return true;
	}
	if (FunctionName == Fn_ListParams)
	{
		OutResult = FString::Join(UUWPlatformerComponent::GetSettingsParamNames(), TEXT(","));
		return true;
	}

	UWorld* World = WorldGetter ? WorldGetter() : nullptr;
	if (!World)
	{
		return Fail(TEXT("uw.platformer: no world"));
	}
	const FString ActorId = Arg(0);
	ACharacter* Character = UUWAgentTarget::ResolveCharacter(World, ActorId);
	if (!Character)
	{
		return Fail(FString::Printf(TEXT("uw.platformer: '%s' is not a character"), ActorId.IsEmpty() ? TEXT("<player>") : *ActorId));
	}
	if (!Character->HasAuthority())
	{
		return Fail(TEXT("uw.platformer: changes must run on the server"));
	}

	if (FunctionName == Fn_SetProfile)
	{
		const FName Preset(*Arg(1));
		FUWPlatformerSettings Probe;
		if (!UUWPlatformerProfile::MakePreset(Preset, Probe))
		{
			return Fail(FString::Printf(TEXT("uw.platformer: unknown preset '%s' (Classic3D, Precision2D, Floaty)"), *Arg(1)));
		}
		UUWPlatformerComponent* Comp = UUWPlatformerComponent::FindOrAddPlatformerComponent(Character);
		if (!Comp || !Comp->ApplyPreset(Preset))
		{
			return Fail(TEXT("uw.platformer: could not apply the preset"));
		}
		OutResult = Comp->PresetName.ToString();
		return true;
	}

	UUWPlatformerComponent* Comp = UUWPlatformerComponent::FindPlatformerComponent(Character);
	if (!Comp)
	{
		return Fail(TEXT("uw.platformer: no platformer on this character; call set_profile first"));
	}

	if (FunctionName == Fn_SetParam)
	{
		FString Error;
		if (!Comp->SetParam(FName(*Arg(1)), Arg(2), Error))
		{
			return Fail(TEXT("uw.platformer: ") + Error);
		}
		Comp->GetParam(FName(*Arg(1)), OutResult);
		return true;
	}
	if (FunctionName == Fn_GetParam)
	{
		if (!Comp->GetParam(FName(*Arg(1)), OutResult))
		{
			return Fail(FString::Printf(TEXT("uw.platformer: unknown platformer parameter '%s'"), *Arg(1)));
		}
		return true;
	}
	if (FunctionName == Fn_Enable)
	{
		bool bOn = true;
		if (!ParseBool(Arg(1), bOn))
		{
			return Fail(TEXT("uw.platformer: enable expects true or false"));
		}
		Comp->SetPlatformerEnabled(bOn);
		OutResult = Comp->IsPlatformerEnabled() ? TEXT("true") : TEXT("false");
		return true;
	}
	if (FunctionName == Fn_GetState)
	{
		const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		const UCharacterMovementComponent* Move = Character->GetCharacterMovement();
		Json->SetStringField(TEXT("actor"), Character->GetName());
		Json->SetBoolField(TEXT("enabled"), Comp->IsPlatformerEnabled());
		Json->SetStringField(TEXT("state"), StateName(Comp->GetPlatformerState()));
		Json->SetBoolField(TEXT("grounded"), Move && Move->IsMovingOnGround());
		Json->SetNumberField(TEXT("jump_stage"), Comp->GetJumpStage());
		Json->SetNumberField(TEXT("air_jumps_used"), Comp->GetAirJumpsUsed());
		Json->SetNumberField(TEXT("air_jumps_max"), Comp->ActiveSettings.MaxAirJumps);
		Json->SetStringField(TEXT("move"), Comp->GetMoveTag().ToString());
		Json->SetStringField(TEXT("preset"), Comp->Profile ? FString() : Comp->PresetName.ToString());
		Json->SetStringField(TEXT("profile"), Comp->Profile ? Comp->Profile->GetPathName() : FString());
		Json->SetNumberField(TEXT("overrides"), Comp->GetParamOverrides().Num());
		const FVector Velocity = Move ? Move->Velocity : FVector::ZeroVector;
		const TSharedRef<FJsonObject> Vel = MakeShared<FJsonObject>();
		Vel->SetNumberField(TEXT("x"), Velocity.X);
		Vel->SetNumberField(TEXT("y"), Velocity.Y);
		Vel->SetNumberField(TEXT("z"), Velocity.Z);
		Json->SetObjectField(TEXT("velocity"), Vel);
		TArray<TSharedPtr<FJsonValue>> Tags;
		for (const FGameplayTag& Tag : Comp->GetStateTags())
		{
			Tags.Add(MakeShared<FJsonValueString>(Tag.ToString()));
		}
		Json->SetArrayField(TEXT("tags"), Tags);

		OutResult.Reset();
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&OutResult);
		FJsonSerializer::Serialize(Json, Writer);
		return true;
	}

	return Fail(FString::Printf(TEXT("uw.platformer: unknown function '%s'"), *FunctionName));
}
