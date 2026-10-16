# UWRacing — kart-racer layer

Module `UWRacing` (plugin UWMechanics). It adds the racing rules to whatever drives: laps,
positions, items whose odds depend on your position, catch-up (rubber-banding), AI drivers and
time-trial ghosts. It does not know how the car moves. Every effect goes through
`IUWRaceVehicle`.

Dependencies: Core, CoreUObject, Engine, GameplayTags, UEWorldsCore (public); GameplayMessageRuntime, Json, NetCore (private).
It does **not** depend on UWGameplay or VehicleAdvanced.

## Pieces

| Type | What it does |
|---|---|
| `IUWRaceVehicle` | The contract a car has to meet: `SetDriverInput(FUWDriverCommand)`, `GetSpeed()`, `ApplySpeedMultiplier(Mult, Duration, SourceTag)`, `ApplySpinOut(Duration)`. Optional overrides are `IsSpinningOut` and `SetInputLocked`. `UWRaceVehicle::Resolve(Actor)` checks the actor first, then its components. |
| `FUWSpeedModifierStack` | A helper for implementers. It keeps one multiplier per source tag; reapplying a source replaces its multiplier and a duration ≤ 0 removes it. The total is the product, clamped to [0.1, 4]. |
| `UUWPawnRaceVehicleComponent` | The fallback adapter. The subsystem adds it automatically to any pawn that has no vehicle. It has three modes. `MovementComponent` scales CMC `MaxWalkSpeed` or FloatingPawnMovement `MaxSpeed` and feeds `AddMovementInput`. `Kinematic` integrates its own speed and calls `AddActorWorldOffset`. `Auto` picks MovementComponent when the pawn has one. Spin-out and the multiplier replicate. |
| `UUWBlueprintRaceVehicleComponent` | An abstract base that turns the interface into BlueprintImplementableEvents, so a Blueprint vehicle can adapt itself. |
| `AUWRaceTrack` | The centre-line spline, as a closed loop or point-to-point. It also has an optional `RacingLine` spline for AI, `LapCount`, either generated checkpoints (`NumGeneratedCheckpoints`, `GateHalfWidth`) or placed `AUWRaceCheckpoint`s (sorted by `OrderIndex`; the box Y extent is the gate half-width), and a start grid (`GetGridTransform`). `SetTrackPoints` builds the track from code or Lua. |
| `UUWRaceSubsystem` | A tickable world subsystem and the server authority. It runs the state machine, lap counting, wrong-way detection, live positions, results, DNF handling, items, catch-up and the GameplayMessages. |
| `AUWRaceStateActor` | Spawned by the subsystem. It replicates the state, the clock, the standings and the results to clients, and `OnStandingsReplicated` fires on clients. |
| `UUWRaceItemTable` | A data asset of items, uses and weights per position band. Rolls are deterministic from a `FRandomStream`. |
| `AUWItemBox`, `AUWRaceHazard` | A respawning pickup and a dropped banana. Both are detected by distance (no overlaps), so they work headless. |
| `FUWCatchUpModel` | A pure function that maps the gap to a speed multiplier. |
| `FUWRaceAIProfile`, `EUWRaceAIDifficulty` | AI presets: Easy, Normal, Hard and Expert. |
| `UUWRacingAIComponent` | The AI driver. It follows the racing line with a lookahead that grows with speed, writes throttle, steer and brake, recovers when stuck and uses items. |
| `UUWRaceGhostRecorder`, `AUWRaceGhost`, `FUWGhostTrack` | Records the owner at a fixed rate and keeps the best lap and best race. Recordings save to compact bytes, base64 or JSON, and play back with interpolation. |

## Race flow

`Setup → Countdown → Racing → Finished`

```cpp
UUWRaceSubsystem* Race = World->GetSubsystem<UUWRaceSubsystem>();
Race->CreateRace(Track, /*Laps*/ 3);          // 0 = the track's LapCount
Race->AddParticipant(PlayerPawn, false);
Race->AddParticipant(BotPawn, true);           // adds UUWRacingAIComponent
Race->StartRace(/*bPlaceOnGrid*/ true);        // grid, locked inputs, countdown
```

- **Lap counting.** Each racer's position is projected onto the spline. Only the *next* gate in order counts, and only when the racer crosses it within the gate's half-width. Crossing gate 0 on a loop completes a lap; on point-to-point the gate at the end of the track finishes. It does not count:
  - a gate taken out of order (cutting past a checkpoint),
  - a jump of more than `MaxStepDistance` in one tick (teleports, or the projection snapping across a hairpin),
  - backing over a gate and driving through it again.

  A racer who misses a gate also gets no ranking credit past it.
- **Lap and finish times** are interpolated within the tick in which the crossing happened, so the results do not depend on the frame rate.
- **Positions.** Finished racers come first, ordered by time. Racers still going are ordered by gates passed, then by distance since the last gate. DNFs come last.
- **Wrong way** is raised after 1 s of driving against the track direction above 150 cm/s. The flag holds while the racer is slow.
- **DNF.** Anyone still racing `DNFTimeoutAfterFirstFinish` seconds (default 30) after the first finisher is marked DNF. `MaxRaceTime` is an optional hard cap.
- **Timing.** `StepRace(dt)` is the whole race step. `Tick` calls it, and tests call it directly.

### GameplayMessages (GameplayMessageSubsystem)

| Channel | Payload |
|---|---|
| `UW.Racing.Message.StateChanged` | `FUWRaceStateMessage` |
| `UW.Racing.Message.LapCompleted` | `FUWRaceLapMessage` |
| `UW.Racing.Message.PositionChanged` | `FUWRacePositionMessage` |
| `UW.Racing.Message.Finished` | `FUWRaceFinishedMessage` |
| `UW.Racing.Message.WrongWay` | `FUWRaceWrongWayMessage` |
| `UW.Racing.Message.ItemPickedUp` / `ItemUsed` | `FUWRaceItemMessage` |
| `UW.Racing.Message.Hit` | `FUWRaceHitMessage` |

The same events also exist as dynamic delegates on the subsystem. State, lap and finish events
also have native delegates, which the ghost recorder uses.

## Items

Each racer has one held-item slot. `GiveItem` replaces whatever is held, while an item box gives
something only to a racer whose slot is empty.

| Item | Effect |
|---|---|
| `UW.Racing.Item.Boost` | `ApplySpeedMultiplier(BoostMultiplier 1.5, BoostDuration 1.5 s, Effect.Boost)` |
| `UW.Racing.Item.TripleBoost` | Three uses of Boost |
| `UW.Racing.Item.Banana` | Drops an `AUWRaceHazard` `HazardDropDistance` behind the racer. Whoever touches it spins out. The dropper is immune for 1 s. |
| `UW.Racing.Item.Shield` | Absorbs one hit within `ShieldDuration` (8 s) |
| `UW.Racing.Item.Seeker` | Homes in on the racer one place ahead. The hit lands after gap / `SeekerSpeed` seconds. |
| `UW.Racing.Item.Storm` | Every racer *ahead* of the user gets `StormMultiplier` 0.6 for 3 s |
| any other tag | Custom: only broadcast on `ItemUsed`, for game code to handle |

**Odds by position.** Each position maps to a band: `band = floor((pos−1)/(n−1) · NumBands)`.
The default table (`UUWRaceItemTable::CreateDefaultTable`) has these weights, and each band sums to 100:

| Item | Front | Upper mid | Lower mid | Back |
|---|---|---|---|---|
| Banana | 40 | 25 | 10 | 2 |
| Shield | 35 | 25 | 15 | 5 |
| Boost | 20 | 30 | 25 | 15 |
| Seeker | 0 | 15 | 20 | 18 |
| TripleBoost (3 uses) | 5 | 5 | 25 | 35 |
| Storm | 0 | 0 | 5 | 25 |

`RollItem` draws exactly one number from the stream per roll. The stream is seeded with
`RandomSeed` at `StartRace`, so the same race replays with the same items.

## Catch-up

`FUWCatchUpModel::ComputeMultiplier(Settings, GapBehindReference)`:

- If catch-up is disabled, `Strength ≤ 0`, or `|gap| ≤ DeadZone`, the multiplier is 1.
- Otherwise `n = (|gap| − DeadZone) / (FullEffectGap − DeadZone)`, and `effect = Shape(n) · Strength`. `Shape` uses the `Curve` if it has keys, and `n^Exponent` otherwise.
- A racer behind gets `1 + min(effect · MaxBoost, MaxBoost)`. A racer ahead gets `1 − min(effect · MaxSlowdown, MaxSlowdown)`.

The AI and humans have separate settings:

| Setting | AI (`AICatchUp`, on by default) | Humans (`HumanCatchUp`, off by default) |
|---|---|---|
| Dead zone | 5 m | 15 m |
| Full effect | 100 m | 150 m |
| Max boost | +15 % | +4 % |
| Max slowdown | −8 % | 0 |

Humans are never slowed for leading. Each AI racer is measured against the best human still
racing, or against the leader when there are no humans, and its strength is scaled by its
profile's `CatchUpStrength`. Catch-up is applied as a speed modifier with source
`UW.Racing.Effect.CatchUp`. `SetCatchUp(bEnabled, Strength, bAlsoHumans)` changes it at runtime.

Harder bots also chase harder: a higher catch-up strength keeps an Expert on the leader's tail.

| Preset | Top speed | Corner throttle | Item delay | Catch-up strength |
|---|---|---|---|---|
| Easy | 0.85 | lowest | longest | 0.6 |
| Normal | 1.00 | | | 1.0 |
| Hard | 1.05 | | | 1.2 |
| Expert | 1.10 | highest | shortest | 1.5 |

## AI driver

`UWRacingAI::ComputeCommand` is a pure function that is tested for its sign. UE axes are X
forward, Y right, Z up, and positive steer turns right.

- **Steering** is proportional to the heading error and saturates at `FullLockAngle`.
- **Throttle** drops to `CornerThrottle` when the track direction `BrakeLookaheadTime` seconds ahead turns by more than `CornerAngleThreshold`. The AI brakes hard when the heading error is above 45° at speed.
- **Lookahead** is `LookaheadBase + Speed · LookaheadTime`.
- **Stuck recovery.** After 1.5 s at a crawl, the AI reverses for 1 s.
- **Items** follow `ShouldUseItem` rules:
  - Boost only on straights.
  - Banana when a chaser is close.
  - Seeker when a target is in range.
  - Shield and Storm after `ItemUseDelay`.

## Ghosts

`UUWRaceGhostRecorder` samples at a fixed `SampleRate` (20 Hz by default). With
`bAutoBindToRace` it starts at the green light, cuts each lap of its owner, and keeps
`GetBestLap()` and `GetBestRace()`. If `SaveName` is set, it saves them to
`Saved/Ghosts/<SaveName>_Lap|_Race.uwghost`.

The binary format (v1) is a header, then frame 0 as absolute int32 cm, then each later frame as
int16 deltas plus three uint16 angles, which is 12 bytes a frame. A delta that does not fit is
escaped with the −32768 marker and an absolute frame. Deltas are taken against the
reconstructed previous frame, so the error stays within 0.5 cm per axis and never drifts.
`ToBase64` / `ToJson` carry the same bytes for HTTP or save games. `AUWRaceGhost::LoadGhost` +
`Play` interpolates position with lerp and rotation with quaternion slerp; it is local only.

## Lua — `uw.racing`

```lua
uw.racing.create_race("RaceTrack_1", 3)        -- "" = first track in the world; 0 laps = track default
uw.racing.add_racer("BP_Kart_C_0", false)
uw.racing.add_racer("BP_Kart_C_1", true)       -- AI
uw.racing.set_catchup(true, 0.7)               -- AI catch-up on at 70 %
uw.racing.set_difficulty("BP_Kart_C_1", "Hard")
uw.racing.start()                               -- returns standings JSON
local s = uw.racing.standings()                 -- {"state":..,"raceTime":..,"standings":[{position,racer,name,laps,...}]}
uw.racing.give_item("BP_Kart_C_0", "Banana")   -- short name or full tag
uw.racing.use_item("BP_Kart_C_0")
uw.racing.abort()
```

## Adapter for UWGameplay's AUWAdvancedVehicle (Pacejka)

UWRacing cannot depend on UWGameplay. The adapter therefore lives in a module that may depend
on both, such as a game module or a small bridge module. It is a component on the vehicle:

```cpp
UCLASS(meta = (BlueprintSpawnableComponent))
class UUWAdvancedVehicleRaceAdapter : public UActorComponent, public IUWRaceVehicle
{
    GENERATED_BODY()
public:
    virtual void SetDriverInput(const FUWDriverCommand& C) override
    {
        if (bLocked) { Vehicle()->SetThrottleInput(0); Vehicle()->SetBrakeInput(1); return; }
        Vehicle()->SetThrottleInput(C.Throttle);    // the vehicle's own input API
        Vehicle()->SetSteeringInput(C.Steer);
        Vehicle()->SetBrakeInput(C.Brake);
    }
    virtual float GetSpeed() const override { return Vehicle()->GetVelocity().Size(); }
    virtual void ApplySpeedMultiplier(float Mult, float Duration, FGameplayTag Source) override
    {
        Mods.Apply(Source, Mult, Duration);         // FUWSpeedModifierStack
    }
    virtual void ApplySpinOut(float Duration) override { SpinRemaining = Duration; }
    virtual bool IsSpinningOut() const override { return SpinRemaining > 0.f; }
    virtual void SetInputLocked(bool b) override { bLocked = b; }

    virtual void TickComponent(float Dt, ...) override
    {
        Mods.Tick(Dt);
        // Scale drive torque / top speed by the stacked multiplier.
        Vehicle()->SetEngineTorqueScale(Mods.GetMultiplier());
        if (SpinRemaining > 0.f) { SpinRemaining -= Dt; Vehicle()->AddYawImpulse(...); /* and cut throttle */ }
    }
private:
    FUWSpeedModifierStack Mods; float SpinRemaining = 0.f; bool bLocked = false;
};
```

Map the names above to the actual input and torque setters of `AUWAdvancedVehicle`. The
contract only needs four things:

1. Input reaches the wheels.
2. `GetSpeed` is forward speed in cm/s.
3. The multiplier scales achievable speed.
4. A spin-out takes control away for its duration.

`UWRaceVehicle::Resolve` finds the component automatically, and the subsystem then adds no
fallback adapter.

## Tests (`UWMechanics.Racing.*`)

| Test | Covers |
|---|---|
| `Tags.Registered` | Native tags are valid and distinct |
| `Positions.Overtake` | Ranking keys, finish, DNF and tie order; an overtake happens exactly when the gap closes |
| `Laps.InOrder` | 3 laps = 12 gates, interpolated crossing fraction, no double count after reversing, point-to-point finish |
| `Laps.SkippedGateNotCounted` | A missed gate, out-of-order gates and a teleport all count nothing. A positive control is included. |
| `Laps.WrongWay` | Hold time, slow hold, dead band; wobbles never flag |
| `Items.Distribution` | 10k rolls per position within 0.02 of the table, a zero-weight item never drawn, seed determinism, all-zero table rolls nothing |
| `CatchUp.CurveAndCaps` | Exact multipliers, caps, monotonicity, exponent and curve, disabled/zero/human defaults, preset ordering |
| `Ghost.RoundTrip` | Byte size, ≤ 0.87 cm and ≤ 0.006° error, base64 and JSON, corrupt input rejected, interpolation, yaw seam |
| `State.Machine` | Countdown overshoot, DNF deadline fixed by the first finisher, race-time cap |
| `AI.SteerSign` | Right is positive, left is negative, proportional and saturating, rotated frame, throttle/brake rules, item rules |
| `World.AIRaceOnSplineTrack` | A spline circle and three AI pawns (Easy, Normal, Expert). Expert starts P3, overtakes and wins. Covers the state flow, 6 lap messages, finish order, lap times summing to the total, and the JSON. |
| `World.ItemEffects` | Boost, triple boost, shield vs seeker, spin-out, banana hazard, storm hitting only racers ahead, item box roll and respawn |
| `World.LuaApi` | The `uw.racing` functions end to end, including rejections |
