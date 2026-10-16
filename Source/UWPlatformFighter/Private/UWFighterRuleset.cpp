// Copyright NALWorlds Team. All Rights Reserved.

#include "UWFighterRuleset.h"

#include "UWPlatformFighterTags.h"

FUWFighterRules FUWFighterRules::MakePreset(EUWFighterRulesetPreset Preset)
{
	FUWFighterRules R;

	// Electric hitboxes hold the victim noticeably longer in every series entry; the others are
	// cosmetic by default and stay at 1 unless a game tunes them.
	R.ElementHitlagMultipliers.Add(UWFighterTags::Element_Electric.GetTag(), 1.5f);

	switch (Preset)
	{
	case EUWFighterRulesetPreset::MeleeLike:
		R.KnockbackCap = 0.f;
		R.CrouchCancelKBMultiplier = 2.f / 3.f;
		R.CrouchCancelHitlagMultiplier = 2.f / 3.f;
		R.bApply1v1Multipliers = false;
		R.bRageEnabled = false;
		R.HitlagDamageScale = 1.f / 3.f;
		R.HitlagBase = 3.f;
		R.HitlagCap = 20;
		R.SakuraiAirAngle = 45.f;
		R.SakuraiGroundLowAngle = 0.f;
		R.SakuraiGroundHighAngle = 44.f;
		R.SakuraiGroundKBMin = 32.f;
		R.SakuraiGroundKBMax = 32.f;
		R.SDIDistance = 6.f;
		R.FreshBonus = 1.f;
		R.ShieldMaxHealth = 60.f;
		R.ShieldRegenPerFrame = 0.07f;
		R.ShieldDepletionPerFrame = 0.28f;
		R.ShieldDamageMultiplier = 1.f;
		// (d + 4.45) / 2.235 rearranged into the multiplier/base form.
		R.ShieldstunMultiplier = 1.f / 2.235f;
		R.ShieldstunBase = 4.45f / 2.235f;
		R.ShieldHitlagMultiplier = 1.f;
		R.ShieldBreakFrames = 400;
		R.RespawnInvincibilitySeconds = 2.f;
		break;

	case EUWFighterRulesetPreset::UltimateLike:
	case EUWFighterRulesetPreset::Casual:
		R.KnockbackCap = 2500.f;
		R.CrouchCancelKBMultiplier = 0.85f;
		R.CrouchCancelHitlagMultiplier = 1.f;
		R.bApply1v1Multipliers = true;
		R.OneVOneDamageMultiplier = 1.2f;
		R.OneVOneKnockbackMultiplier = 1.f;
		R.bRageEnabled = true;
		R.HitlagDamageScale = 0.65f;
		R.HitlagBase = 6.f;
		R.HitlagCap = 30;
		R.SakuraiAirAngle = 38.f;
		R.SakuraiGroundLowAngle = 0.f;
		R.SakuraiGroundHighAngle = 40.f;
		R.SakuraiGroundKBMin = 60.f;
		R.SakuraiGroundKBMax = 88.f;
		R.SDIDistance = 3.f;
		R.FreshBonus = 1.05f;
		R.ShieldMaxHealth = 50.f;
		R.ShieldRegenPerFrame = 0.08f;
		R.ShieldDepletionPerFrame = 0.15f;
		R.ShieldDamageMultiplier = 1.19f;
		R.ShieldstunMultiplier = 0.8f * 0.725f;
		R.ShieldstunBase = 2.f;
		R.ShieldHitlagMultiplier = 0.67f;
		R.ShieldBreakFrames = 400;
		R.RespawnInvincibilitySeconds = 2.f;

		if (Preset == EUWFighterRulesetPreset::Casual)
		{
			// Party settings: nothing that punishes a newcomer for spamming one move or
			// for not knowing a tech skill.
			R.KnockbackScale = 0.85f;
			R.bApply1v1Multipliers = false;
			R.bRageEnabled = false;
			R.StaleReductions.Reset();
			R.FreshBonus = 1.f;
			R.bSDIEnabled = false;
			R.HitlagCap = 15;
			R.ShieldRegenPerFrame = 0.12f;
			R.RespawnInvincibilitySeconds = 3.f;
		}
		break;
	}
	return R;
}

void UUWFighterRuleset::ApplyPreset(EUWFighterRulesetPreset Preset)
{
	Rules = FUWFighterRules::MakePreset(Preset);
}

UUWFighterRuleset* UUWFighterRuleset::CreateFromPreset(UObject* Outer, EUWFighterRulesetPreset Preset)
{
	UUWFighterRuleset* Asset = NewObject<UUWFighterRuleset>(Outer ? Outer : GetTransientPackage());
	Asset->ApplyPreset(Preset);
	return Asset;
}
