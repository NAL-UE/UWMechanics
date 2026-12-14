// Copyright NALWorlds Team. All Rights Reserved.

#include "UWLogicSolver.h"
#include "UWLogicAnalysis.h"
#include "UWLogicEntranceShuffle.h"
#include "UWLogicFill.h"
#include "UWLogicModel.h"
#include "UWLogicRule.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/PlatformTime.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Policies/CondensedJsonPrintPolicy.h"

DEFINE_LOG_CATEGORY_STATIC(LogUWLogicSolver, Log, All);

namespace UWLogicJsonPrivate
{
	// ── Reading ── (hand-written rather than FJsonObjectConverter: authors and LLMs write "event": true,
	// not "bEvent", and a wrong field type should name its path instead of being skipped silently)

	struct FReader
	{
		FString Error;

		bool Fail(const FString& Path, const FString& Message)
		{
			if (Error.IsEmpty()) { Error = FString::Printf(TEXT("%s: %s"), *Path, *Message); }
			return false;
		}

		bool Str(const TSharedPtr<FJsonObject>& O, const TCHAR* Key, FString& Out, const FString& Path)
		{
			const TSharedPtr<FJsonValue>* V = O->Values.Find(Key);
			if (!V || !V->IsValid() || (*V)->IsNull()) { return true; }
			if ((*V)->Type == EJson::String) { Out = (*V)->AsString(); return true; }
			if ((*V)->Type == EJson::Number) { Out = FString::Printf(TEXT("%lld"), FMath::RoundToInt64((*V)->AsNumber())); return true; }
			return Fail(Path + TEXT(".") + Key, TEXT("expected a string"));
		}

		bool Bool(const TSharedPtr<FJsonObject>& O, const TCHAR* Key, bool& Out, const FString& Path)
		{
			const TSharedPtr<FJsonValue>* V = O->Values.Find(Key);
			if (!V || !V->IsValid() || (*V)->IsNull()) { return true; }
			if ((*V)->Type == EJson::Boolean) { Out = (*V)->AsBool(); return true; }
			return Fail(Path + TEXT(".") + Key, TEXT("expected true or false"));
		}

		bool Int(const TSharedPtr<FJsonObject>& O, const TCHAR* Key, int32& Out, const FString& Path)
		{
			const TSharedPtr<FJsonValue>* V = O->Values.Find(Key);
			if (!V || !V->IsValid() || (*V)->IsNull()) { return true; }
			if ((*V)->Type == EJson::Number)
			{
				const double D = (*V)->AsNumber();
				if (D != FMath::FloorToDouble(D) || D < MIN_int32 || D > MAX_int32)
				{
					return Fail(Path + TEXT(".") + Key, TEXT("expected a whole number"));
				}
				Out = int32(D);
				return true;
			}
			return Fail(Path + TEXT(".") + Key, TEXT("expected a number"));
		}

		bool StrArray(const TSharedPtr<FJsonObject>& O, const TCHAR* Key, TArray<FString>& Out, const FString& Path)
		{
			const TSharedPtr<FJsonValue>* V = O->Values.Find(Key);
			if (!V || !V->IsValid() || (*V)->IsNull()) { return true; }
			if ((*V)->Type == EJson::String) { Out.Add((*V)->AsString()); return true; }
			if ((*V)->Type != EJson::Array) { return Fail(Path + TEXT(".") + Key, TEXT("expected an array of strings")); }
			for (const TSharedPtr<FJsonValue>& E : (*V)->AsArray())
			{
				if (!E.IsValid() || E->Type != EJson::String) { return Fail(Path + TEXT(".") + Key, TEXT("expected an array of strings")); }
				Out.Add(E->AsString());
			}
			return true;
		}

		template <typename TEnum>
		bool Enum(const TSharedPtr<FJsonObject>& O, const TCHAR* Key, TEnum& Out, const FString& Path,
		          std::initializer_list<TPair<const TCHAR*, TEnum>> Values)
		{
			FString S;
			if (!Str(O, Key, S, Path)) { return false; }
			if (S.IsEmpty()) { return true; }
			TArray<FString> Known;
			for (const TPair<const TCHAR*, TEnum>& Pair : Values)
			{
				if (S.Equals(Pair.Key, ESearchCase::IgnoreCase)) { Out = Pair.Value; return true; }
				Known.Add(Pair.Key);
			}
			return Fail(Path + TEXT(".") + Key, FString::Printf(TEXT("'%s' is not one of: %s"), *S, *FString::Join(Known, TEXT(", "))));
		}

		const TArray<TSharedPtr<FJsonValue>>* Array(const TSharedPtr<FJsonObject>& O, const TCHAR* Key, const FString& Path)
		{
			const TSharedPtr<FJsonValue>* V = O->Values.Find(Key);
			if (!V || !V->IsValid() || (*V)->IsNull()) { return nullptr; }
			if ((*V)->Type != EJson::Array) { Fail(Path + TEXT(".") + Key, TEXT("expected an array")); return nullptr; }
			return &(*V)->AsArray();
		}

		bool Item(const TSharedPtr<FJsonValue>& V, FUWLogicItemDef& Out, const FString& Path)
		{
			if (V->Type == EJson::String) { Out.Name = V->AsString(); return true; }
			if (V->Type != EJson::Object) { return Fail(Path, TEXT("expected an item object or a name")); }
			const TSharedPtr<FJsonObject> O = V->AsObject();
			return Str(O, TEXT("name"), Out.Name, Path)
				&& Enum(O, TEXT("classification"), Out.Classification, Path, {
					{ TEXT("progression"), EUWLogicItemClass::Progression }, { TEXT("useful"), EUWLogicItemClass::Useful },
					{ TEXT("filler"), EUWLogicItemClass::Filler }, { TEXT("trap"), EUWLogicItemClass::Trap } })
				&& StrArray(O, TEXT("groups"), Out.Groups, Path)
				&& Int(O, TEXT("count"), Out.Count, Path);
		}

		bool Player(const TSharedPtr<FJsonObject>& O, FUWLogicPlayerDef& Out, const FString& Path)
		{
			if (!Str(O, TEXT("name"), Out.Name, Path) || !Str(O, TEXT("startRegion"), Out.StartRegion, Path)
				|| !Str(O, TEXT("goal"), Out.Goal, Path)
				|| !Enum(O, TEXT("accessibility"), Out.Accessibility, Path, {
					{ TEXT("full"), EUWLogicAccessibility::Full }, { TEXT("minimal"), EUWLogicAccessibility::Minimal } }))
			{
				return false;
			}
			if (const TArray<TSharedPtr<FJsonValue>>* Rs = Array(O, TEXT("regions"), Path))
			{
				for (int32 I = 0; I < Rs->Num(); ++I)
				{
					const FString P = FString::Printf(TEXT("%s.regions[%d]"), *Path, I);
					const TSharedPtr<FJsonValue>& V = (*Rs)[I];
					FUWLogicRegionDef R;
					if (V->Type == EJson::String) { R.Name = V->AsString(); }
					else if (V->Type == EJson::Object) { if (!Str(V->AsObject(), TEXT("name"), R.Name, P)) { return false; } }
					else { return Fail(P, TEXT("expected a region name or object")); }
					Out.Regions.Add(R);
				}
			}
			if (const TArray<TSharedPtr<FJsonValue>>* Es = Array(O, TEXT("entrances"), Path))
			{
				for (int32 I = 0; I < Es->Num(); ++I)
				{
					const FString P = FString::Printf(TEXT("%s.entrances[%d]"), *Path, I);
					if ((*Es)[I]->Type != EJson::Object) { return Fail(P, TEXT("expected an object")); }
					const TSharedPtr<FJsonObject> E = (*Es)[I]->AsObject();
					FUWLogicEntranceDef D;
					if (!Str(E, TEXT("name"), D.Name, P) || !Str(E, TEXT("from"), D.From, P) || !Str(E, TEXT("to"), D.To, P)
						|| !Str(E, TEXT("rule"), D.Rule, P) || !Str(E, TEXT("reverse"), D.Reverse, P)
						|| !Str(E, TEXT("shuffleGroup"), D.ShuffleGroup, P))
					{
						return false;
					}
					Out.Entrances.Add(D);
				}
			}
			if (const TArray<TSharedPtr<FJsonValue>>* Ls = Array(O, TEXT("locations"), Path))
			{
				for (int32 I = 0; I < Ls->Num(); ++I)
				{
					const FString P = FString::Printf(TEXT("%s.locations[%d]"), *Path, I);
					if ((*Ls)[I]->Type != EJson::Object) { return Fail(P, TEXT("expected an object")); }
					const TSharedPtr<FJsonObject> L = (*Ls)[I]->AsObject();
					FUWLogicLocationDef D;
					if (!Str(L, TEXT("name"), D.Name, P) || !Str(L, TEXT("region"), D.Region, P) || !Str(L, TEXT("rule"), D.Rule, P)
						|| !Str(L, TEXT("item"), D.Item, P) || !Str(L, TEXT("itemPlayer"), D.ItemPlayer, P)
						|| !Bool(L, TEXT("event"), D.bEvent, P)
						|| !Enum(L, TEXT("type"), D.Type, P, {
							{ TEXT("default"), EUWLogicLocationType::Default }, { TEXT("priority"), EUWLogicLocationType::Priority },
							{ TEXT("excluded"), EUWLogicLocationType::Excluded } })
						|| !StrArray(L, TEXT("allowedItems"), D.AllowedItems, P) || !StrArray(L, TEXT("allowedGroups"), D.AllowedGroups, P)
						|| !StrArray(L, TEXT("forbiddenGroups"), D.ForbiddenGroups, P) || !Bool(L, TEXT("ownItemsOnly"), D.bOwnItemsOnly, P))
					{
						return false;
					}
					Out.Locations.Add(D);
				}
			}
			if (const TArray<TSharedPtr<FJsonValue>>* Is = Array(O, TEXT("items"), Path))
			{
				for (int32 I = 0; I < Is->Num(); ++I)
				{
					FUWLogicItemDef D;
					if (!Item((*Is)[I], D, FString::Printf(TEXT("%s.items[%d]"), *Path, I))) { return false; }
					Out.Items.Add(D);
				}
			}
			if (const TArray<TSharedPtr<FJsonValue>>* Ss = Array(O, TEXT("startInventory"), Path))
			{
				for (int32 I = 0; I < Ss->Num(); ++I)
				{
					FUWLogicItemDef D;
					if (!Item((*Ss)[I], D, FString::Printf(TEXT("%s.startInventory[%d]"), *Path, I))) { return false; }
					Out.StartInventory.Add(D);
				}
			}
			return Error.IsEmpty();
		}
	};

	// ── Writing ── (defaults are omitted so a round trip stays small and readable)

	static const TCHAR* ClassName(EUWLogicItemClass C)
	{
		switch (C)
		{
		case EUWLogicItemClass::Progression: return TEXT("progression");
		case EUWLogicItemClass::Useful: return TEXT("useful");
		case EUWLogicItemClass::Trap: return TEXT("trap");
		default: return TEXT("filler");
		}
	}

	static void SetIfNotEmpty(const TSharedRef<FJsonObject>& O, const TCHAR* Key, const FString& V)
	{
		if (!V.IsEmpty()) { O->SetStringField(Key, V); }
	}

	static TArray<TSharedPtr<FJsonValue>> Strings(const TArray<FString>& In)
	{
		TArray<TSharedPtr<FJsonValue>> Out;
		for (const FString& S : In) { Out.Add(MakeShared<FJsonValueString>(S)); }
		return Out;
	}

	static void SetArrayIfNotEmpty(const TSharedRef<FJsonObject>& O, const TCHAR* Key, const TArray<FString>& V)
	{
		if (V.Num()) { O->SetArrayField(Key, Strings(V)); }
	}

	static TSharedRef<FJsonObject> ItemToJson(const FUWLogicItemDef& I, bool bWithClass)
	{
		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetStringField(TEXT("name"), I.Name);
		if (bWithClass && I.Classification != EUWLogicItemClass::Filler) { O->SetStringField(TEXT("classification"), ClassName(I.Classification)); }
		SetArrayIfNotEmpty(O, TEXT("groups"), I.Groups);
		if (I.Count != 1) { O->SetNumberField(TEXT("count"), I.Count); }
		return O;
	}

	static TSharedRef<FJsonObject> WorldToObject(const FUWLogicWorldDef& W)
	{
		TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
		TArray<TSharedPtr<FJsonValue>> Players;
		for (const FUWLogicPlayerDef& P : W.Players)
		{
			TSharedRef<FJsonObject> PO = MakeShared<FJsonObject>();
			PO->SetStringField(TEXT("name"), P.Name);
			PO->SetStringField(TEXT("startRegion"), P.StartRegion);
			SetIfNotEmpty(PO, TEXT("goal"), P.Goal);
			if (P.Accessibility != EUWLogicAccessibility::Full) { PO->SetStringField(TEXT("accessibility"), TEXT("minimal")); }
			if (P.Regions.Num())
			{
				TArray<TSharedPtr<FJsonValue>> Rs;
				for (const FUWLogicRegionDef& R : P.Regions) { Rs.Add(MakeShared<FJsonValueString>(R.Name)); }
				PO->SetArrayField(TEXT("regions"), Rs);
			}
			TArray<TSharedPtr<FJsonValue>> Es;
			for (const FUWLogicEntranceDef& E : P.Entrances)
			{
				TSharedRef<FJsonObject> EO = MakeShared<FJsonObject>();
				SetIfNotEmpty(EO, TEXT("name"), E.Name);
				EO->SetStringField(TEXT("from"), E.From);
				EO->SetStringField(TEXT("to"), E.To);
				SetIfNotEmpty(EO, TEXT("rule"), E.Rule);
				SetIfNotEmpty(EO, TEXT("reverse"), E.Reverse);
				SetIfNotEmpty(EO, TEXT("shuffleGroup"), E.ShuffleGroup);
				Es.Add(MakeShared<FJsonValueObject>(EO));
			}
			PO->SetArrayField(TEXT("entrances"), Es);
			TArray<TSharedPtr<FJsonValue>> Ls;
			for (const FUWLogicLocationDef& L : P.Locations)
			{
				TSharedRef<FJsonObject> LO = MakeShared<FJsonObject>();
				LO->SetStringField(TEXT("name"), L.Name);
				LO->SetStringField(TEXT("region"), L.Region);
				SetIfNotEmpty(LO, TEXT("rule"), L.Rule);
				SetIfNotEmpty(LO, TEXT("item"), L.Item);
				SetIfNotEmpty(LO, TEXT("itemPlayer"), L.ItemPlayer);
				if (L.bEvent) { LO->SetBoolField(TEXT("event"), true); }
				if (L.Type == EUWLogicLocationType::Priority) { LO->SetStringField(TEXT("type"), TEXT("priority")); }
				if (L.Type == EUWLogicLocationType::Excluded) { LO->SetStringField(TEXT("type"), TEXT("excluded")); }
				SetArrayIfNotEmpty(LO, TEXT("allowedItems"), L.AllowedItems);
				SetArrayIfNotEmpty(LO, TEXT("allowedGroups"), L.AllowedGroups);
				SetArrayIfNotEmpty(LO, TEXT("forbiddenGroups"), L.ForbiddenGroups);
				if (L.bOwnItemsOnly) { LO->SetBoolField(TEXT("ownItemsOnly"), true); }
				Ls.Add(MakeShared<FJsonValueObject>(LO));
			}
			PO->SetArrayField(TEXT("locations"), Ls);
			TArray<TSharedPtr<FJsonValue>> Is;
			for (const FUWLogicItemDef& I : P.Items) { Is.Add(MakeShared<FJsonValueObject>(ItemToJson(I, true))); }
			PO->SetArrayField(TEXT("items"), Is);
			if (P.StartInventory.Num())
			{
				TArray<TSharedPtr<FJsonValue>> Ss;
				for (const FUWLogicItemDef& I : P.StartInventory) { Ss.Add(MakeShared<FJsonValueObject>(ItemToJson(I, true))); }
				PO->SetArrayField(TEXT("startInventory"), Ss);
			}
			Players.Add(MakeShared<FJsonValueObject>(PO));
		}
		Root->SetArrayField(TEXT("players"), Players);
		if (W.bShuffleEntrances) { Root->SetBoolField(TEXT("shuffleEntrances"), true); }
		if (!W.bCrossWorldItems) { Root->SetBoolField(TEXT("crossWorldItems"), false); }
		if (!W.bPadWithFiller) { Root->SetBoolField(TEXT("padWithFiller"), false); }
		if (W.FillerItemName != TEXT("Nothing")) { Root->SetStringField(TEXT("fillerItem"), W.FillerItemName); }
		if (W.MaxAttempts != 10) { Root->SetNumberField(TEXT("maxAttempts"), W.MaxAttempts); }
		return Root;
	}

	static TSharedRef<FJsonObject> PlacementToJson(const FUWLogicPlacement& P)
	{
		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetStringField(TEXT("player"), P.Player);
		if (!P.Location.IsEmpty()) { O->SetStringField(TEXT("location"), P.Location); }
		O->SetStringField(TEXT("itemPlayer"), P.ItemPlayer);
		O->SetStringField(TEXT("item"), P.Item);
		O->SetStringField(TEXT("classification"), ClassName(P.Classification));
		return O;
	}

	static TArray<TSharedPtr<FJsonValue>> SpheresArray(const TArray<FUWLogicSphere>& Spheres)
	{
		TArray<TSharedPtr<FJsonValue>> Out;
		for (const FUWLogicSphere& S : Spheres)
		{
			TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
			O->SetNumberField(TEXT("index"), S.Index);
			TArray<TSharedPtr<FJsonValue>> Es;
			for (const FUWLogicPlacement& P : S.Entries) { Es.Add(MakeShared<FJsonValueObject>(PlacementToJson(P))); }
			O->SetArrayField(TEXT("entries"), Es);
			Out.Add(MakeShared<FJsonValueObject>(O));
		}
		return Out;
	}

	static FString Serialize(const TSharedRef<FJsonObject>& O)
	{
		FString Out;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
		FJsonSerializer::Serialize(O, Writer);
		return Out;
	}

	static bool ParseObject(const FString& Json, TSharedPtr<FJsonObject>& Out, FString& OutError)
	{
		const TSharedRef<TJsonReader<TCHAR>> Reader = TJsonReaderFactory<TCHAR>::Create(Json);
		if (!FJsonSerializer::Deserialize(Reader, Out) || !Out.IsValid())
		{
			OutError = FString::Printf(TEXT("invalid JSON: %s"), *Reader->GetErrorMessage());
			return false;
		}
		return true;
	}

	static bool WorldFromObject(const TSharedPtr<FJsonObject>& Root, FUWLogicWorldDef& OutWorld, FString& OutError)
	{
		OutWorld = FUWLogicWorldDef();
		FReader R;
		const TArray<TSharedPtr<FJsonValue>>* Players = R.Array(Root, TEXT("players"), TEXT("world"));
		if (!Players)
		{
			OutError = R.Error.IsEmpty() ? FString(TEXT("world: missing 'players' array")) : R.Error;
			return false;
		}
		for (int32 I = 0; I < Players->Num(); ++I)
		{
			const FString Path = FString::Printf(TEXT("players[%d]"), I);
			if ((*Players)[I]->Type != EJson::Object)
			{
				OutError = Path + TEXT(": expected an object");
				return false;
			}
			FUWLogicPlayerDef P;
			if (!R.Player((*Players)[I]->AsObject(), P, Path))
			{
				OutError = R.Error;
				return false;
			}
			OutWorld.Players.Add(MoveTemp(P));
		}
		const bool bOk = R.Bool(Root, TEXT("shuffleEntrances"), OutWorld.bShuffleEntrances, TEXT("world"))
			&& R.Bool(Root, TEXT("crossWorldItems"), OutWorld.bCrossWorldItems, TEXT("world"))
			&& R.Bool(Root, TEXT("padWithFiller"), OutWorld.bPadWithFiller, TEXT("world"))
			&& R.Str(Root, TEXT("fillerItem"), OutWorld.FillerItemName, TEXT("world"))
			&& R.Int(Root, TEXT("maxAttempts"), OutWorld.MaxAttempts, TEXT("world"));
		if (!bOk)
		{
			OutError = R.Error;
			return false;
		}
		OutWorld.MaxAttempts = FMath::Clamp(OutWorld.MaxAttempts, 1, 1000);
		return true;
	}
}

bool FUWLogicSolver::CheckRule(const FString& Rule, FString& OutCanonical, FString& OutError)
{
	FUWLogicAst Ast;
	FUWLogicParseError Error;
	if (!FUWLogicRuleParser::Parse(Rule, Ast, Error))
	{
		OutError = Error.ToString();
		return false;
	}
	OutCanonical = Ast.ToString();
	return true;
}

FUWLogicValidationReport FUWLogicSolver::Validate(const FUWLogicWorldDef& World)
{
	FUWLogicValidationReport Report;
	FUWLogicModel Model;
	TArray<FString> Errors, Warnings;
	if (!Model.Compile(World, Errors, Warnings))
	{
		Report.bValid = false;
		Report.Errors = MoveTemp(Errors);
		Report.Warnings = MoveTemp(Warnings);
		return Report;
	}
	FUWLogicAnalysis::Validate(Model, Report);
	Report.Warnings.Insert(Warnings, 0);
	return Report;
}

bool FUWLogicSolver::Playthrough(const FUWLogicWorldDef& World, TArray<FUWLogicSphere>& OutSpheres, FString& OutError)
{
	FUWLogicModel Model;
	TArray<FString> Errors, Warnings;
	if (!Model.Compile(World, Errors, Warnings))
	{
		OutError = FString::Join(Errors, TEXT("; "));
		return false;
	}
	return FUWLogicAnalysis::CreatePlaythrough(Model, OutSpheres, OutError);
}

FUWLogicGenerateResult FUWLogicSolver::Generate(const FUWLogicWorldDef& World, int32 Seed)
{
	const double Start = FPlatformTime::Seconds();
	FUWLogicGenerateResult Result;
	Result.Seed = Seed;

	{
		// Structural errors do not get better with retries.
		FUWLogicModel Probe;
		TArray<FString> Errors;
		if (!Probe.Compile(World, Errors, Result.Warnings))
		{
			Result.Error = FString::Join(Errors, TEXT("; "));
			Result.ElapsedMs = (FPlatformTime::Seconds() - Start) * 1000.0;
			return Result;
		}
	}

	FRandomStream Rng(Seed);
	FString LastError;
	const int32 MaxAttempts = FMath::Max(1, World.MaxAttempts);
	for (int32 Attempt = 1; Attempt <= MaxAttempts; ++Attempt)
	{
		Result.Attempts = Attempt;
		FUWLogicWorldDef Work = World;
		TArray<FUWLogicEntranceAssignment> Assignments;
		if (World.bShuffleEntrances)
		{
			if (!FUWLogicEntranceShuffle::Shuffle(Work, Rng, 20, Assignments, LastError))
			{
				continue;
			}
		}

		FUWLogicModel Model;
		TArray<FString> Errors, Warnings;
		if (!Model.Compile(Work, Errors, Warnings))
		{
			LastError = FString::Join(Errors, TEXT("; "));
			continue;
		}
		FUWLogicFiller Filler(Model, Rng, World.bPadWithFiller, World.FillerItemName);
		TArray<FString> FillWarnings;
		if (!Filler.DistributeItems(LastError, FillWarnings))
		{
			UE_LOG(LogUWLogicSolver, Verbose, TEXT("seed %d attempt %d failed: %s"), Seed, Attempt, *LastError);
			continue;
		}

		Result.Warnings.Append(FillWarnings);
		Result.Entrances = MoveTemp(Assignments);
		for (int32 L = 0; L < Model.Locations.Num(); ++L)
		{
			if (!Model.Locations[L].bEvent)
			{
				Result.Placements.Add(FUWLogicAnalysis::MakePlacement(Model, L));
			}
		}
		FString PlaythroughError;
		if (!FUWLogicAnalysis::CreatePlaythrough(Model, Result.Spheres, PlaythroughError))
		{
			// The fill verified beatability; disagreement here would be a solver bug, so retry and report.
			LastError = TEXT("playthrough disagrees with fill: ") + PlaythroughError;
			Result.Placements.Reset();
			Result.Spheres.Reset();
			continue;
		}

		// The filled world: every location fixed, pools emptied (their items are now at locations).
		for (int32 L = 0; L < Model.Locations.Num(); ++L)
		{
			const FUWLogicLocation& Loc = Model.Locations[L];
			if (Loc.bEvent || Loc.Item == INDEX_NONE) { continue; }
			FUWLogicLocationDef& Def = Work.Players[Loc.Player].Locations[Loc.DefIndex];
			const FUWLogicItemInstance& Inst = Model.Instances[Loc.Item];
			Def.Item = Model.Players[Inst.Player].Items[Inst.Id].Name;
			Def.ItemPlayer = Inst.Player == Loc.Player ? FString() : Model.Players[Inst.Player].Name;
		}
		// Pool counts drop to zero but the declarations stay: groups and classifications live on them, and
		// a rule like group(Keys, 3) must still mean the same thing when the filled world is validated.
		for (FUWLogicPlayerDef& P : Work.Players)
		{
			for (FUWLogicItemDef& I : P.Items) { I.Count = 0; }
		}
		Work.bShuffleEntrances = false;
		Result.World = MoveTemp(Work);
		Result.bSuccess = true;
		break;
	}
	if (!Result.bSuccess)
	{
		Result.Error = FString::Printf(TEXT("generation failed after %d attempt(s): %s"), Result.Attempts, *LastError);
	}
	Result.ElapsedMs = (FPlatformTime::Seconds() - Start) * 1000.0;
	return Result;
}

bool FUWLogicSolver::WorldFromJson(const FString& Json, FUWLogicWorldDef& OutWorld, FString& OutError)
{
	TSharedPtr<FJsonObject> Root;
	return UWLogicJsonPrivate::ParseObject(Json, Root, OutError) && UWLogicJsonPrivate::WorldFromObject(Root, OutWorld, OutError);
}

FString FUWLogicSolver::WorldToJson(const FUWLogicWorldDef& World)
{
	return UWLogicJsonPrivate::Serialize(UWLogicJsonPrivate::WorldToObject(World));
}

FString FUWLogicSolver::ReportToJson(const FUWLogicValidationReport& Report)
{
	using namespace UWLogicJsonPrivate;
	TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
	O->SetBoolField(TEXT("valid"), Report.bValid);
	O->SetBoolField(TEXT("beatable"), Report.bBeatable);
	O->SetBoolField(TEXT("allLocationsReachable"), Report.bAllLocationsReachable);
	O->SetBoolField(TEXT("hasUnplacedPool"), Report.bHasUnplacedPool);
	O->SetBoolField(TEXT("beatableWithPool"), Report.bBeatableWithPool);
	O->SetNumberField(TEXT("numLocations"), Report.NumLocations);
	O->SetNumberField(TEXT("numReachable"), Report.NumReachable);
	TArray<TSharedPtr<FJsonValue>> Us;
	for (const FUWLogicUnreachable& U : Report.Unreachable)
	{
		TSharedRef<FJsonObject> UO = MakeShared<FJsonObject>();
		UO->SetStringField(TEXT("player"), U.Player);
		UO->SetStringField(TEXT("location"), U.Location);
		UO->SetStringField(TEXT("region"), U.Region);
		UO->SetBoolField(TEXT("regionReachable"), U.bRegionReachable);
		UO->SetStringField(TEXT("reason"), U.Reason);
		UO->SetArrayField(TEXT("missing"), Strings(U.MissingItems));
		Us.Add(MakeShared<FJsonValueObject>(UO));
	}
	O->SetArrayField(TEXT("unreachable"), Us);
	O->SetArrayField(TEXT("unreachableRegions"), Strings(Report.UnreachableRegions));
	O->SetArrayField(TEXT("unmetGoals"), Strings(Report.UnmetGoals));
	O->SetArrayField(TEXT("spheres"), SpheresArray(Report.Spheres));
	O->SetArrayField(TEXT("errors"), Strings(Report.Errors));
	O->SetArrayField(TEXT("warnings"), Strings(Report.Warnings));
	return Serialize(O);
}

FString FUWLogicSolver::GenerateResultToJson(const FUWLogicGenerateResult& Result)
{
	using namespace UWLogicJsonPrivate;
	TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
	O->SetBoolField(TEXT("success"), Result.bSuccess);
	O->SetNumberField(TEXT("seed"), Result.Seed);
	O->SetNumberField(TEXT("attempts"), Result.Attempts);
	// %.17g would print timing noise like 3.1400000000000001; two decimals is all a millisecond figure carries.
	O->SetField(TEXT("elapsedMs"), MakeShared<FJsonValueNumberString>(FString::Printf(TEXT("%.2f"), Result.ElapsedMs)));
	if (!Result.Error.IsEmpty()) { O->SetStringField(TEXT("error"), Result.Error); }
	TArray<TSharedPtr<FJsonValue>> Ps;
	for (const FUWLogicPlacement& P : Result.Placements) { Ps.Add(MakeShared<FJsonValueObject>(PlacementToJson(P))); }
	O->SetArrayField(TEXT("placements"), Ps);
	TArray<TSharedPtr<FJsonValue>> Es;
	for (const FUWLogicEntranceAssignment& A : Result.Entrances)
	{
		TSharedRef<FJsonObject> AO = MakeShared<FJsonObject>();
		AO->SetStringField(TEXT("player"), A.Player);
		AO->SetStringField(TEXT("entrance"), A.Entrance);
		AO->SetStringField(TEXT("from"), A.From);
		AO->SetStringField(TEXT("to"), A.To);
		Es.Add(MakeShared<FJsonValueObject>(AO));
	}
	O->SetArrayField(TEXT("entrances"), Es);
	O->SetArrayField(TEXT("spheres"), SpheresArray(Result.Spheres));
	O->SetArrayField(TEXT("warnings"), Strings(Result.Warnings));
	if (Result.bSuccess) { O->SetObjectField(TEXT("world"), WorldToObject(Result.World)); }
	return Serialize(O);
}

FString FUWLogicSolver::SpheresToJson(const TArray<FUWLogicSphere>& Spheres)
{
	using namespace UWLogicJsonPrivate;
	TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
	O->SetArrayField(TEXT("spheres"), SpheresArray(Spheres));
	return Serialize(O);
}

bool FUWLogicSolver::ValidateJson(const FString& WorldJson, FString& OutJson)
{
	FUWLogicWorldDef World;
	FString Error;
	if (!WorldFromJson(WorldJson, World, Error))
	{
		OutJson = Error;
		return false;
	}
	OutJson = ReportToJson(Validate(World));
	return true;
}

bool FUWLogicSolver::GenerateJson(const FString& WorldJson, int32 Seed, FString& OutJson)
{
	FUWLogicWorldDef World;
	FString Error;
	if (!WorldFromJson(WorldJson, World, Error))
	{
		OutJson = Error;
		return false;
	}
	const FUWLogicGenerateResult Result = Generate(World, Seed);
	OutJson = GenerateResultToJson(Result);
	return Result.bSuccess;
}

bool FUWLogicSolver::PlaythroughJson(const FString& Json, FString& OutJson)
{
	TSharedPtr<FJsonObject> Root;
	FString Error;
	if (!UWLogicJsonPrivate::ParseObject(Json, Root, Error))
	{
		OutJson = Error;
		return false;
	}
	const TSharedPtr<FJsonObject>* WorldObject = nullptr;
	if (Root->TryGetObjectField(TEXT("world"), WorldObject) && WorldObject)
	{
		Root = *WorldObject;
	}
	FUWLogicWorldDef World;
	if (!UWLogicJsonPrivate::WorldFromObject(Root, World, Error))
	{
		OutJson = Error;
		return false;
	}
	TArray<FUWLogicSphere> Spheres;
	if (!Playthrough(World, Spheres, Error))
	{
		OutJson = Error;
		return false;
	}
	OutJson = SpheresToJson(Spheres);
	return true;
}
