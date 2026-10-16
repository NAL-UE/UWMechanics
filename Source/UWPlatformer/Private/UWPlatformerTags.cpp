// Copyright NALWorlds Team. All Rights Reserved.

#include "UWPlatformerTags.h"

namespace UWPlatformerTags
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Grounded, "UW.Platformer.State.Grounded", "Standing or walking on a floor.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Airborne, "UW.Platformer.State.Airborne", "Jumping or falling freely.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_WallSlide, "UW.Platformer.State.WallSlide", "Falling against a wall with capped fall speed.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_LedgeHang, "UW.Platformer.State.LedgeHang", "Hanging from a ledge.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_LedgeClimb, "UW.Platformer.State.LedgeClimb", "Climbing from a hang onto the ledge top.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_GroundPound, "UW.Platformer.State.GroundPound", "Ground pound: mid-air hold, then a fast drop.");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Move_Jump, "UW.Platformer.Move.Jump", "Airborne from a plain ground jump.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Move_ChainJump, "UW.Platformer.Move.ChainJump", "Airborne from the second or later jump of a chain.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Move_AirJump, "UW.Platformer.Move.AirJump", "Airborne after an extra mid-air jump.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Move_WallKick, "UW.Platformer.Move.WallKick", "Airborne after kicking off a wall.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Move_LongJump, "UW.Platformer.Move.LongJump", "Airborne in a long jump.");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event, "UW.Platformer.Event", "Parent channel of every platformer event message.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_Jump, "UW.Platformer.Event.Jump", "A ground or coyote jump left the floor; Stage carries the chain stage (0-based).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_AirJump, "UW.Platformer.Event.AirJump", "An extra mid-air jump; Stage is the air jump index (1-based).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_LongJump, "UW.Platformer.Event.LongJump", "A long jump started.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_WallKick, "UW.Platformer.Event.WallKick", "Kicked off a wall; Direction is the wall normal.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_WallSlideStart, "UW.Platformer.Event.WallSlideStart", "Started sliding down a wall.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_LedgeGrab, "UW.Platformer.Event.LedgeGrab", "Grabbed a ledge; Location is the ledge point.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_LedgeClimb, "UW.Platformer.Event.LedgeClimb", "Started climbing up from a hang.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_LedgeDrop, "UW.Platformer.Event.LedgeDrop", "Let go of a ledge.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_GroundPoundStart, "UW.Platformer.Event.GroundPoundStart", "Ground pound began its mid-air hold.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_GroundPoundLand, "UW.Platformer.Event.GroundPoundLand", "Ground pound hit the floor.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_CornerCorrect, "UW.Platformer.Event.CornerCorrect", "A jump was nudged around a ceiling edge; Direction is the nudge.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_Land, "UW.Platformer.Event.Land", "Touched down on a floor.");
}
