// Copyright NALWorlds Team. All Rights Reserved.

#include "UWRacingTags.h"

namespace UWRacingTags
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Message_StateChanged, "UW.Racing.Message.StateChanged", "Race state machine changed (Setup/Countdown/Racing/Finished). Payload FUWRaceStateMessage.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Message_LapCompleted, "UW.Racing.Message.LapCompleted", "A racer completed a lap. Payload FUWRaceLapMessage.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Message_PositionChanged, "UW.Racing.Message.PositionChanged", "A racer's live position changed. Payload FUWRacePositionMessage.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Message_Finished, "UW.Racing.Message.Finished", "A racer finished or was marked DNF. Payload FUWRaceFinishedMessage.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Message_WrongWay, "UW.Racing.Message.WrongWay", "A racer started or stopped driving the wrong way. Payload FUWRaceWrongWayMessage.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Message_ItemPickedUp, "UW.Racing.Message.ItemPickedUp", "A racer received an item. Payload FUWRaceItemMessage.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Message_ItemUsed, "UW.Racing.Message.ItemUsed", "A racer used an item; custom items are implemented by listening here. Payload FUWRaceItemMessage.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Message_Hit, "UW.Racing.Message.Hit", "An item effect reached a racer (possibly blocked by a shield). Payload FUWRaceHitMessage.");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Item_Boost, "UW.Racing.Item.Boost", "Single speed boost.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Item_TripleBoost, "UW.Racing.Item.TripleBoost", "Three speed boosts, one per use.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Item_Banana, "UW.Racing.Item.Banana", "Hazard dropped behind the user; spins out whoever drives into it.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Item_Shield, "UW.Racing.Item.Shield", "Blocks the next hit for a limited time.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Item_Seeker, "UW.Racing.Item.Seeker", "Homes in on the racer directly ahead and spins it out.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Item_Storm, "UW.Racing.Item.Storm", "Slows every racer ahead of the user.");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Effect_Boost, "UW.Racing.Effect.Boost", "Speed multiplier source: boost items.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Effect_CatchUp, "UW.Racing.Effect.CatchUp", "Speed multiplier source: catch-up / rubber-banding.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Effect_Storm, "UW.Racing.Effect.Storm", "Speed multiplier source: storm slowdown.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Effect_AIProfile, "UW.Racing.Effect.AIProfile", "Speed multiplier source: AI difficulty top-speed scale.");
}
