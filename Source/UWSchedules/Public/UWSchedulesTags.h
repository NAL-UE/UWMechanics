// Copyright NALWorlds Team. All Rights Reserved.

#pragma once

#include "NativeGameplayTags.h"

/**
 * Gameplay tags owned by UWSchedules.
 *
 * Activity tags are what a schedule entry says an NPC is doing; animation, dialogue and
 * interaction code reads them instead of a C++ enum so a project can add its own leaves
 * under UW.Schedule.Activity.Custom without touching this module.
 *
 * Event tags are GameplayMessageSubsystem channels. Timed world events broadcast on their own
 * designer-chosen channel; the ones here are the clock's own lifecycle.
 */
namespace UWScheduleTags
{
	// ===== Activities (UW.Schedule.Activity.*) =====
	extern UWSCHEDULES_API FNativeGameplayTag Activity_Idle;
	extern UWSCHEDULES_API FNativeGameplayTag Activity_Sleep;
	extern UWSCHEDULES_API FNativeGameplayTag Activity_Work;
	extern UWSCHEDULES_API FNativeGameplayTag Activity_Eat;
	extern UWSCHEDULES_API FNativeGameplayTag Activity_Wander;
	extern UWSCHEDULES_API FNativeGameplayTag Activity_Travel;
	extern UWSCHEDULES_API FNativeGameplayTag Activity_Socialize;
	extern UWSCHEDULES_API FNativeGameplayTag Activity_Custom;

	// ===== Override reasons (UW.Schedule.Override.*) =====
	extern UWSCHEDULES_API FNativeGameplayTag Override_Conversation;
	extern UWSCHEDULES_API FNativeGameplayTag Override_Cutscene;
	extern UWSCHEDULES_API FNativeGameplayTag Override_Scripted;

	// ===== Clock lifecycle channels (UW.Schedule.Event.*) =====
	/** Parent of every schedule broadcast; listen with PartialMatch to hear all of them. */
	extern UWSCHEDULES_API FNativeGameplayTag Event;
	extern UWSCHEDULES_API FNativeGameplayTag Event_CycleReset;
	extern UWSCHEDULES_API FNativeGameplayTag Event_DayChanged;
	extern UWSCHEDULES_API FNativeGameplayTag Event_HourChanged;
	/** Default channel for a timed event that names none. */
	extern UWSCHEDULES_API FNativeGameplayTag Event_Timed;
}
