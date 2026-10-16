// Copyright NALWorlds Team. All Rights Reserved.

#include "UWPlatformFighterTags.h"

namespace UWFighterTags
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Message_Hit, "UW.Fighter.Message.Hit", "A fighter took a hit (FUWFighterHitMessage).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Message_KO, "UW.Fighter.Message.KO", "A fighter was knocked out of the blast zone (FUWFighterKOMessage).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Message_MatchStart, "UW.Fighter.Message.MatchStart", "A platform-fighter match started (FUWFighterMatchMessage).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Message_MatchEnd, "UW.Fighter.Message.MatchEnd", "A platform-fighter match ended (FUWFighterMatchMessage).");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Element_Normal, "UW.Fighter.Element.Normal", "Plain hitbox, hitlag multiplier 1.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Element_Electric, "UW.Fighter.Element.Electric", "Electric hitbox; most rulesets give it longer hitlag.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Element_Fire, "UW.Fighter.Element.Fire", "Fire hitbox.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Element_Ice, "UW.Fighter.Element.Ice", "Ice / freezing hitbox.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Element_Darkness, "UW.Fighter.Element.Darkness", "Darkness hitbox.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Element_Slash, "UW.Fighter.Element.Slash", "Sword / slash hitbox.");
}
