# UWSchedules — time loops, calendars and NPC timetables

Module `UWSchedules` of the `UWMechanics` plugin. Depends only on engine modules (`AIModule`,
`NetCore`, `Json`), `GameplayMessageRuntime` and `UEWorldsCore` (for the Lua extension seam).

The design follows two publicly known game structures:

- **Time loop** (Majora's Mask style): a fixed multi-day cycle, NPCs whose timetables branch on
  what has happened *this* loop, events pinned to a time that happen once per loop, and a small
  set of things the player keeps when the loop restarts.
- **Calendar** (Harvest Moon style): days keep counting, with weekdays and seasons, and NPCs
  follow weekly routines.

## Pieces

| Type | Kind | Role |
|---|---|---|
| `FUWCycleClock` | pure struct | The clock. Hours since day 1 as one `double`; day, clock hour, weekday, season derived from it. `Advance(dt)` returns every hour / day / cycle boundary crossed plus per-cycle segments. |
| `FUWWorldFlags` | pure struct | Named int flags (bool = 0/1), each `Cycle` (wiped on loop reset) or `Permanent`. Missing flags read 0. Native `OnChanged`. |
| `FUWScheduleEntry` / `FUWScheduleEvaluator` | pure | One timetable line and the deterministic picker. |
| `UUWScheduleAsset` | `UPrimaryDataAsset` | An NPC's timetable (entries + `DefaultActivity`). Shareable. |
| `AUWScheduleAnchor` | actor | A named place (`AnchorName`) entries can send NPCs to. |
| `UUWScheduleComponent` | component | Puts an actor on a timetable: activity, movement, catch-up, override stack. |
| `UUWScheduleSubsystem` | tickable world subsystem | Owns clock, flags, events, components; budgeted evaluation; save/load; replication. |
| `AUWScheduleReplicationInfo` | replicated `AInfo` | Carries clock + flags to clients. |
| `IUWScheduleTimeSource` / `UUWManualScheduleTimeSource` | interface / object | Drive the clock from something else. |
| `FUWScheduleLuaExtension` | `IUWLuaExtension` | `uw.schedule.*` |

## The clock

```cpp
FUWCycleClock Clock;
Clock.Mode = EUWCycleMode::Loop;        // or Calendar
Clock.DaysPerCycle = 3;
Clock.DayStartHour = 6;                 // the day (and the loop) begins at 06:00
Clock.SecondsPerDay = 1440.f;           // 24 real minutes per game day at TimeScale 1
Clock.EndBehavior = EUWCycleEndBehavior::Wrap;   // or Hold: stop at the end until ResetCycle()
Subsystem->ConfigureClock(Clock);
```

- **`DayStartHour`** decides when the day number changes. With 6, 00:00–05:59 still belongs to
  the previous day ("the night of the first day"), and a 3-day loop runs from day 1 06:00 to
  day 3 → 06:00 the next morning. Day masks and timed-event days use the same convention.
- **Loop** — at the end of `DaysPerCycle` the clock wraps to day 1 (`Wrap`) or holds at the
  end (`Hold`, so the game can play its "world ends" sequence and then call `ResetCycle()`).
  A wrap resets `Cycle` flags and re-arms timed events.
- **Calendar** — no end. `GetWeekday()`, `GetSeason()`, `GetDayOfSeason()`, `GetYear()` from
  `DaysPerWeek`, `DaysPerSeason`, `SeasonsPerYear`.
- `Advance` reports at most 512 boundaries (`bBoundariesTruncated`), but the counters
  (`HoursCrossed`, `DaysChanged`, `CyclesEnded`) are always exact, even for a 1000-day step.
- `GetRealSecondsPerGameHour()` turns walking speed into game time (used by catch-up).

## Schedules

An entry: `DayMask` (bit d-1 = schedule day d; 0 = every day), `StartHour`/`EndHour` (clock
hours; end ≤ start wraps past midnight, end == start = 24 h), `Activity`
(`UW.Schedule.Activity.*`), `Destination` (None / Anchor name / actor tag / explicit
location), `RequiredFlags`, `ForbiddenFlags`, numeric `Conditions`, `Priority`.

- The **schedule day** is the cycle day in Loop mode and weekday + 1 in Calendar mode.
- The mask refers to the day the entry **starts**: a 22:00–06:00 entry on day 1 is still active
  at 03:00 on day 2. Nothing spills into day 1 of a loop from the erased previous loop.
- **Selection** (deterministic): highest `Priority`, then highest specificity
  (2 × number of flag tests + 1 if a day mask is set), then lowest index. This is how
  branching is authored: add a more specific entry for the same window
  (`RequiredFlags = MoonFalling` → hide instead of deliver) or a higher-priority one
  (festival on day 3 overrides everything).

## Component behaviour

- **Server-authoritative.** The server evaluates; `CurrentActivity` and the entry index
  replicate; clients get `OnActivityChanged` from the OnRep.
- **Movement.** With an `AAIController` on the owning pawn: `MoveToLocation`. Without one, or
  when the path request fails (no navmesh), straight-line travel at `TravelSpeed` (cm per real
  second) in the component's tick; `TravelSpeed = 0` places instantly.
- **Catch-up.** When time jumps (`SetTime`, `SkipTo`, `ResetCycle`, `LoadState`, first
  evaluation if `bCatchUpOnFirstEvaluation`) or the NPC is not relevant (no player pawn within
  `RelevanceDistance`; 0 = always relevant), the NPC is placed where its schedule says it is by
  now: the walk from the previous entry's destination (found by evaluating the schedule just
  before the current occurrence began — no history is stored, so a cold save load and
  continuous play agree) towards the current destination, interpolated along a straight line
  at `TravelSpeed`. Mid-road and relevant → it keeps walking from there.
- **Overrides.** `PushOverride(Reason, Activity)` stops movement and shows `Activity`
  (empty keeps the current one); they stack and can be popped in any order. While overridden
  the schedule keeps its bookkeeping. Popping the last one restores the scheduled activity and
  walks on from where the NPC stands — no teleport in front of the player.

## Subsystem

- **Budget**: `MaxEvaluationsPerTick` (default 16). Dirty components (flag changed, new
  schedule, just registered) first, then round-robin. Time jumps evaluate everyone at once.
- **Timed events** (`FUWTimedEvent`): `Day` (cycle day in Loop, absolute day in Calendar;
  0 = every day), `Hour`, `Channel`, flag conditions. Fired once per cycle per (event, day);
  conditions are judged at the moment the time comes — failing them is a miss for this cycle,
  not a postponement. Broadcast through `OnTimedEvent`/`OnTimedEventNative` and on the
  GameplayMessageSubsystem channel (`UW.Schedule.Event.Timed` if none) with an
  `FUWScheduleMessage` payload.
- **Lifecycle channels**: `UW.Schedule.Event.CycleReset`, `.DayChanged`, `.HourChanged`
  (hour messages can be turned off with `bBroadcastHourMessages`). Listen to
  `UW.Schedule.Event` with partial match to hear all of them.
- **API**: `SetTime(day, hour)` (jump, no events), `SkipTo(day, hour, bFireSkippedEvents)`
  (forward only, boundaries + events fire, NPCs caught up), `ResetCycle()`, `Pause/Resume`,
  `SetTimeScale`, `SetFlagInt/Bool`, `ClearFlag`, `RegisterTimedEvent`, `HasEventFired`,
  `SaveState()` / `LoadState()` (`FUWScheduleSaveState`: time, cycle, scale, pause, hold,
  flags, fired events — fields marked `SaveGame`).

## Multiplayer

On a listen or dedicated server the subsystem spawns `AUWScheduleReplicationInfo`
(always relevant). It replicates `FUWReplicatedClockState` (hours, cycle, scale, lengths,
pause/hold, stamped with `GetServerWorldTimeSeconds()`) every `ClockReplicationInterval`
seconds and immediately after any discontinuity, and the flag records whenever they change.
Clients adopt it, apply the clock extrapolated by the packet's latency, and advance locally
between updates. A client never runs past the end of a loop on its own (the wrap carries a
flag reset only the server performs) and never fires timed events; hour/day delegates do fire
on clients for HUD clocks. All write APIs are no-ops on clients.

## Driving the clock from UWEnvironment (or anything else)

UWSchedules may not depend on UEWorldsCore's UWEnvironment module, so the adapter lives in the
project (or any module that may depend on both). It is ten lines:

```cpp
UCLASS()
class UMyDayNightScheduleSource : public UObject, public IUWScheduleTimeSource
{
    GENERATED_BODY()
public:
    UPROPERTY() TObjectPtr<AUWDayNightCycle> Sky;          // UWEnvironment
    UPROPERTY() TObjectPtr<UUWCalendarSubsystem> Calendar; // UWEnvironment
    // AUWDayNightCycle::GetTimeOfDay() is normalised 0..1; the schedule wants clock hours.
    virtual float GetScheduleClockHour_Implementation() const override { return Sky ? Sky->GetTimeOfDay() * 24.f : 0.f; }
    virtual int32 GetScheduleDay_Implementation() const override { return Calendar ? Calendar->TotalDaysElapsed + 1 : 1; }
};
// ...
Source->Sky = DayNight; Source->Calendar = Calendar;
GetWorld()->GetSubsystem<UUWScheduleSubsystem>()->SetExternalTimeSource(Source);
```

For a Loop clock driven by an ever-counting calendar, return
`(TotalDaysElapsed % DaysPerCycle) + 1` instead.

With a source set, the subsystem stops running its own clock and each tick advances to where
the source is, reporting every boundary and firing the events in between. A day number that
drops is taken as the source starting its next loop (Loop + Wrap: the wrap and its reset
happen as usual); a rewind within the day is applied with `SetTime`. `UUWManualScheduleTimeSource`
is a ready-made source whose `Day`/`ClockHour` you simply set (sequencer, debug menus).

## Lua (`uw.schedule`)

```lua
local t = uw.schedule.get_time()     -- {"day":1,"hour":13.5,"cycle":0,"paused":false,"held":false,
                                      --  "mode":"Loop","daysPerCycle":3,"weekday":0,"season":0,"timeScale":1}
uw.schedule.set_time(2, "13:30")     -- jump, no events
uw.schedule.skip_to(3, 6)            -- forward only; events fire, NPCs caught up
uw.schedule.reset_cycle()            -- day 1, cycle flags wiped, events re-armed
uw.schedule.set_flag("BridgeFixed", true, "permanent")   -- value true/false/int, scope cycle|permanent
local n = uw.schedule.get_flag("Coins")                   -- "0" when unset
local a = uw.schedule.npc_activity("Postman_1")           -- "UW.Schedule.Activity.Work" or ""
uw.schedule.pause(); uw.schedule.resume(); uw.schedule.set_scale(4)
```

Failing calls return `nil, message` (`local ok, err = uw.schedule.skip_to(1, 0)`). The table is
registered by the first schedule subsystem to initialize and resolves the running game world
per call (the authority is preferred in multi-client PIE).

## Tags

`UW.Schedule.Activity.{Idle,Sleep,Work,Eat,Wander,Travel,Socialize,Custom}`,
`UW.Schedule.Override.{Conversation,Cutscene,Scripted}`,
`UW.Schedule.Event.{CycleReset,DayChanged,HourChanged,Timed}` (declared in
`UWSchedulesTags.h`, namespace `UWScheduleTags`). Projects add their own activities under
`UW.Schedule.Activity.Custom.*`.

## Tests

`UWMechanics.Schedules.*` (19 tests) in `Source/UWSchedules/Private/Tests/`:
clock boundaries, loop wrap / hold, 1000-day step, day-start hour and validation, calendar
derivation; flag scopes, conditions and record round-trip; evaluator priority / flags /
order, midnight wrap (both day-start conventions), travel interpolation; world tests for
fixture + registration, anchor resolution + Lua `npc_activity`, skip-to catch-up positions,
override push/pop/resume, AI controller without navmesh falling back to direct travel, timed
events once per cycle (and re-firing after wrap and `ResetCycle`), save/load round trip,
budgeted evaluation, external time source, and the Lua surface.

Negative control performed: removing the `Cycle` flag reset from the loop restart and turning
the specificity tie-break from `>` into `>=` failed exactly `TimedEventsOncePerCycle`,
`LuaSurface` and `PriorityFlagsAndOrder`, and nothing else.
