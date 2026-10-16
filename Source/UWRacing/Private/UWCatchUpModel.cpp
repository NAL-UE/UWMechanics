// Copyright NALWorlds Team. All Rights Reserved.

#include "UWCatchUpModel.h"

FUWCatchUpSettings FUWCatchUpSettings::MakeAIDefault()
{
	FUWCatchUpSettings S;
	S.bEnabled = true;
	S.Strength = 1.0f;
	S.DeadZone = 500.0f;
	S.FullEffectGap = 10000.0f;
	S.MaxBoost = 0.15f;
	S.MaxSlowdown = 0.08f;
	S.Exponent = 1.0f;
	return S;
}

FUWCatchUpSettings FUWCatchUpSettings::MakeHumanDefault()
{
	FUWCatchUpSettings S;
	S.bEnabled = false;
	S.Strength = 1.0f;
	S.DeadZone = 1500.0f;
	S.FullEffectGap = 15000.0f;
	S.MaxBoost = 0.04f;
	S.MaxSlowdown = 0.0f;
	S.Exponent = 1.5f;
	return S;
}

float FUWCatchUpModel::Shape(const FUWCatchUpSettings& Settings, float NormalisedGap)
{
	const float N = FMath::Clamp(NormalisedGap, 0.0f, 1.0f);
	const FRichCurve* Rich = Settings.Curve.GetRichCurveConst();
	if (Rich && Rich->GetNumKeys() > 0)
	{
		return FMath::Clamp(Rich->Eval(N), 0.0f, 1.0f);
	}
	return FMath::Pow(N, FMath::Max(Settings.Exponent, 0.1f));
}

float FUWCatchUpModel::ComputeMultiplier(const FUWCatchUpSettings& Settings, float GapBehindReference)
{
	if (!Settings.bEnabled || Settings.Strength <= 0.0f)
	{
		return 1.0f;
	}

	const float AbsGap = FMath::Abs(GapBehindReference);
	if (AbsGap <= Settings.DeadZone)
	{
		return 1.0f;
	}

	const float Span = FMath::Max(Settings.FullEffectGap - Settings.DeadZone, 1.0f);
	const float Effect = Shape(Settings, (AbsGap - Settings.DeadZone) / Span) * Settings.Strength;

	if (GapBehindReference > 0.0f)
	{
		const float Cap = FMath::Max(Settings.MaxBoost, 0.0f);
		return 1.0f + FMath::Clamp(Effect * Cap, 0.0f, Cap);
	}
	const float Cap = FMath::Clamp(Settings.MaxSlowdown, 0.0f, 0.9f);
	return 1.0f - FMath::Clamp(Effect * Cap, 0.0f, Cap);
}

FUWRaceAIProfile FUWRaceAIProfile::ForDifficulty(EUWRaceAIDifficulty Difficulty)
{
	FUWRaceAIProfile P;
	switch (Difficulty)
	{
	case EUWRaceAIDifficulty::Easy:
		P.TopSpeedScale = 0.85f;
		P.LookaheadBase = 700.0f;
		P.FullLockAngle = 45.0f;
		P.CornerAngleThreshold = 30.0f;
		P.CornerThrottle = 0.4f;
		P.ItemUseDelay = 3.0f;
		P.CatchUpStrength = 0.6f;
		P.LineOffsetRange = 300.0f;
		break;
	case EUWRaceAIDifficulty::Normal:
		break;
	case EUWRaceAIDifficulty::Hard:
		P.TopSpeedScale = 1.05f;
		P.LookaheadBase = 550.0f;
		P.FullLockAngle = 30.0f;
		P.CornerAngleThreshold = 50.0f;
		P.CornerThrottle = 0.7f;
		P.ItemUseDelay = 0.8f;
		P.CatchUpStrength = 1.2f;
		P.LineOffsetRange = 100.0f;
		break;
	case EUWRaceAIDifficulty::Expert:
		P.TopSpeedScale = 1.1f;
		P.LookaheadBase = 500.0f;
		P.FullLockAngle = 25.0f;
		P.CornerAngleThreshold = 60.0f;
		P.CornerThrottle = 0.8f;
		P.ItemUseDelay = 0.4f;
		P.CatchUpStrength = 1.5f;
		P.LineOffsetRange = 50.0f;
		break;
	}
	return P;
}
