// Copyright NALWorlds Team. All Rights Reserved.

#include "UWSchedulesTags.h"

namespace UWScheduleTags
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Activity_Idle, "UW.Schedule.Activity.Idle", "NPC stands or loiters where it is.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Activity_Sleep, "UW.Schedule.Activity.Sleep", "NPC sleeps; usually unreachable for dialogue.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Activity_Work, "UW.Schedule.Activity.Work", "NPC performs its job at the destination.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Activity_Eat, "UW.Schedule.Activity.Eat", "NPC eats or drinks.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Activity_Wander, "UW.Schedule.Activity.Wander", "NPC roams around its destination.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Activity_Travel, "UW.Schedule.Activity.Travel", "NPC is walking between places as its activity.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Activity_Socialize, "UW.Schedule.Activity.Socialize", "NPC chats with others.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Activity_Custom, "UW.Schedule.Activity.Custom", "Parent for project-defined activities.");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Override_Conversation, "UW.Schedule.Override.Conversation", "Schedule suspended for a conversation.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Override_Cutscene, "UW.Schedule.Override.Cutscene", "Schedule suspended for a cutscene.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Override_Scripted, "UW.Schedule.Override.Scripted", "Schedule suspended by script or Lua.");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event, "UW.Schedule.Event", "Parent of all schedule broadcasts.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_CycleReset, "UW.Schedule.Event.CycleReset", "The loop wrapped or ResetCycle was called.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_DayChanged, "UW.Schedule.Event.DayChanged", "A new day began.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_HourChanged, "UW.Schedule.Event.HourChanged", "The clock crossed a whole hour.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_Timed, "UW.Schedule.Event.Timed", "Default channel for timed world events.");
}
