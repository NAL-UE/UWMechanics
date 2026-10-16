# UWTargeting — Zelda-style lock-on (Z-targeting)

Module `UWTargeting` of the `UWMechanics` plugin. Depends only on engine modules (`Engine`,
`GameplayTags`, `NetCore`, `Json`), `GameplayMessageRuntime` and `UEWorldsCore` (the Lua extension
seam and actor-id resolution). Works on any actor: a pawn, an ALS character, or a controller.

The behaviour is the familiar action-adventure lock-on. One button locks the best target in view.
While locked, the camera stays on the target and the character strafes around it. A stick flick or
a button hops to the next target left or right. The lock lets go when the target gets too far
away, stays hidden too long, or is disabled or destroyed.

## Pieces

| Type | Kind | Role |
|---|---|---|
| `UUWTargetableComponent` | component | Makes its owner lockable: target points, enable flag, priority, capacity, tags, per-target lock distance, `OnLocked` / `OnUnlocked`. |
| `UUWLockOnComponent` | component | The locker: acquire, switch, break, control rotation, strafe mode, soft target, replication, events. |
| `UUWTargetingSubsystem` | world subsystem | Registry of live targetables, so selection never scans actors. |
| `FUWTargetScoring` | pure | Weighted scoring, ranking, best pick, screen-space switch pick. |
| `FUWLockBreakEvaluator` | pure | Break policy (destroyed / disabled / range / lost-sight timeout). |
| `FUWSwitchInputGate` | pure | Turns analog look input into discrete switches (threshold, window, cooldown, release). |
| `FUWLockOnRotationMath` | pure | Look-at with pitch offset and clamp, distance-based pitch, interpolation with sleep tolerance. |
| `FUWTargetingLuaExtension` / `UUWTargetingLuaSubsystem` | Lua | `uw.targeting.*`, registered per game instance. |

Tags (`UWTargetingTags::`): `UW.Targeting.Targetable`, `UW.Targeting.State.Locked` (on the locker
while it holds a target), `UW.Targeting.State.Targeted` (on a targetable while it is held), and
`UW.Targeting.Message.LockChanged` (the GameplayMessage channel).

## Quick setup

```cpp
// Enemy
UUWTargetableComponent* T = CreateDefaultSubobject<UUWTargetableComponent>(TEXT("Targetable"));
T->TargetPoints = { {TEXT("spine_03"), FVector::ZeroVector}, {TEXT("head"), FVector(0, 0, 10)} };
T->AssociatedComponentName = TEXT("CharacterMesh0");   // sockets are looked up on this component
T->Priority = 0.8f;                                     // bosses higher
T->MaxLockers = 1;                                      // duel: one locker at a time (0 = unlimited)

// Player pawn (or its controller)
UUWLockOnComponent* L = CreateDefaultSubobject<UUWLockOnComponent>(TEXT("LockOn"));
// Input: Z / LT -> L->ToggleLock();  look axis every frame -> L->AddSwitchInput(Axis);
// or discrete buttons -> L->SwitchLeft() / L->SwitchRight().
```

With no target points configured, the targetable has one implicit point at the associated
component (or the root). Each point is `Socket` + `Offset`, and the offset is in actor space.

## Selection

Candidates are every registered targetable point, except points on the locker's own actor or pawn.
Each candidate is first checked against cheap state, in this order: disabled, filtered out,
at capacity. Geometry is checked next: out of range (distance from the pawn), too close, outside
the view cone (angle from the camera). A candidate that survives gets a weighted score:

```
score = (wD * (1 - (d - Min)/(Max - Min)) + wA * (1 - angle/cone) + wP * priority) / (wD + wA + wP)
```

The defaults are `wD 0.6`, `wA 0.4`, `wP 0.25`, `Min 50`, `Max 2000` and `cone 45°`. Distance is
measured from the pawn (the pivot) and angle from the view origin, so a third-person camera boom
does not shorten the range. Ties are broken by nearer first, then lower id, so the result never
depends on input order.

Line of sight is checked only after ranking: candidates are traced in rank order, and the first
visible one wins. A crowd therefore costs one or two traces instead of N. This is LockOnTarget's
secondary pass.

`TargetFilter` is an `FGameplayTagQuery` matched against `GetTargetTags()`. Those tags are the
component's `TargetTags`, plus `UW.Targeting.Targetable`, plus `State.Targeted` while the target is
held, plus the owner's `IGameplayTagAssetInterface` tags. An empty query accepts everything.

## Switching

`SwitchTarget(dir)` projects every candidate onto the view plane. It keeps the candidates that
are eligible under the wider `SwitchConeHalfAngle` (80°) and lie within
`SwitchMaxDirectionDeviation` (60°) of the wanted direction. The winner has the lowest
`screenDistance * (1 + penalty * deviation/maxDeviation)`, so a target straight to the right beats
a slightly nearer diagonal one. If nothing lies that way, the call returns false and keeps the
current lock.

Analog switching goes through `FUWSwitchInputGate`. Input below `DeadZone` (0.05) is ignored.
`|axis| * dt` accumulates, and a switch fires when the total exceeds `Threshold` (0.08). The buffer
empties every `BufferWindow` (0.2 s), so a slow camera pan never switches. After a switch comes a
`Cooldown` (0.25 s), and `bRequireReleaseBetweenSwitches` makes it one flick, one switch.

## Breaking

Break conditions are evaluated every update while a target is held, in order:

1. **TargetDestroyed**: the component or its actor is gone. This also arrives as an event from
   the targetable's `EndPlay`.
2. **TargetDisabled**: `SetTargetable(false)`. This is an event too, and it is replicated.
3. **OutOfRange**: the target is beyond `MaxDistance * LostDistanceScale` (1.1 hysteresis, so the
   lock does not flicker at the edge). A per-target `MaxLockDistanceOverride` replaces
   `MaxDistance`.
4. **LineOfSightLost**: the target stays hidden for `LostSightTimeout` seconds in a row. The
   default is 2 s, and 0 or less breaks at once. Seeing the target again resets the timer.

`SetLockEnabled(false)` releases with `LockDisabled`, and `Unlock()` / `ToggleLock()` release with
`Manual`. With `bAutoLockNextOnTargetLost`, a non-manual loss immediately tries the next best
target. `GetLastUnlockReason()` reports why the last lock ended.

## Camera and movement while locked

- **Control rotation** (`Rotation`). For a locally controlled controller, the control rotation is
  interpolated toward the target point.
  - The look-at pitch gets `PitchOffset` added (-10°, a slight look-down) and is clamped to
    [`PitchMin`, `PitchMax`].
  - `bAdjustPitchByDistance` swaps in TargetSystem's distance pitch,
    `(Distance * Coefficient + Offset) * -1`, clamped the same way.
  - Inside `SleepTolerance` (0.5°) the rotation is left alone, so the camera does not jitter.
  - The component ticks in `TG_PostPhysics` and is a tick prerequisite of the owner's
    `USpringArmComponent`, so the camera reads this frame's rotation.
- **Look input**. `bBlockLookInput` calls `SetIgnoreLookInput(true)` once on lock and undoes
  exactly that one increment on unlock.
- **Strafe**. `bStrafeWhileLocked` applies to an owner with a `UCharacterMovementComponent`. It
  saves `bOrientRotationToMovement`, `bUseControllerDesiredRotation` and
  `bUseControllerRotationYaw`, then sets them to strafe (face the controller, smoothly). Unlock
  restores the saved values. Switching targets does not re-save them.

ALS: put the lock-on on the pawn. ALS's rotation mode can follow `OnTargetLocked` /
`OnTargetUnlocked`, or the `State.Locked` tag; the strafe flags above cover plain CMC characters.

## Soft target (aim assist)

`FindSoftTarget(coneHalfAngle, range, bRequireLineOfSight)` returns the best target inside a cone
without locking it. Use it for melee swing direction or projectile aim assist.
`FindSoftTargetPoint` also returns the chosen point. Capacity and per-target lock distance are
ignored, because nothing is held and the caller's range is the question.

## Networking

The locally controlled owner decides and predicts:

- **Owner applies first.** The lock is applied locally right away, and an owning client sends
  `Server_SetLockTarget(Actor, Point)`. That RPC is reliable and `WithValidation`, but the
  validation is structural only (the point index is in range).
- **Server re-checks.** The server re-checks enabled, self, filter, capacity, and distance
  against `allowed * ServerDistanceTolerance` (1.25, to absorb latency).
- **On rejection.** The server clears its copy and sends `Client_LockRejected(Actor)`. The owner
  drops the lock only if it still holds that same actor, so a later accepted switch is not undone
  by a stale rejection.
- **Everyone else follows the server.** `ReplicatedLock {Actor, PointIndex}` is replicated
  `COND_SkipOwner`.
- **Server-initiated locks.** A lock started on the server for a remote owner (Lua, server
  gameplay) is pushed to that owner with `Client_ForceLock`.
- **Server safety check.** The server keeps checking that a remote owner's lock is still within
  range, and clears an impossible one.
- **Replicated targetability.** `bTargetable` on the targetable is replicated, and `OnRep`
  dispatches `TargetDisabled` to the lockers on that machine.

## Events

- Locker delegates: `OnTargetLocked(Actor, Targetable)`, `OnTargetUnlocked(PreviousActor, Reason)`
  and `OnTargetSwitched(Previous, New)`. A switch is not reported as an unlock.
- Targetable delegates: `OnLocked(LockOn, PointIndex)` and `OnUnlocked(LockOn, Reason)`. When the
  locker merely switched away, `Reason` is `None`.
- GameplayMessage: an `FUWLockChangedMessage {Instigator, LockOnComponent, PreviousTarget,
  NewTarget, TargetPointIndex, ChangeType, UnlockReason}` is broadcast on
  `UW.Targeting.Message.LockChanged` for every lock, unlock and switch. A world without a game
  instance (a headless test world) skips the broadcast.

## Lua — `uw.targeting`

Failing calls return `nil, message`. `[locker]` names the actor that carries the lock-on (pawn or
controller). If it is omitted, the first local player's pawn is used, or, in a world without
players, the first lock-on component found.

| Function | Returns |
|---|---|
| `list_targetables()` | JSON array `[{id,label,targetable,x,y,z,priority,lockers,max_lockers,points}]` |
| `lock(target [, locker])` | the locked id. Checks enabled, filter, capacity and range, but not the view cone or sight |
| `unlock([locker])` | `true` |
| `get_target([locker])` | target id, or `""` |
| `set_targetable(actor, true\|false)` | the new state. Disabling releases current lockers |
| `soft_target(cone_deg, range_cm [, locker])` | best visible target id in the cone, without locking, or `""` |

```lua
local t = assert(uw.targeting.lock("Goblin_2"))
uw.progress("locked " .. t)
uw.targeting.set_targetable(t, false)   -- releases the lock (TargetDisabled)
```

Lua registration is process-wide, and the registry refuses a second table with the same name. A
second simultaneous game instance (multi-client PIE) therefore logs a warning, and Lua keeps
acting on the first instance's world.

## Debug

`uw.targeting.debug 1` draws the current target (an orange sphere while it is out of sight).
`uw.targeting.debug 2` also draws every candidate point (green = eligible, with its score; red =
rejected) and the acquisition cone. The CVar is a cheat CVar.

## Tests (`UWMechanics.Targeting.*`, 16)

- **Pure logic:**
  - `Scoring.Order`, `Scoring.PriorityBias`, `Scoring.Rejections`, `Scoring.SoftTargetCone`;
  - `Switch.LeftRight`, `Switch.InputGate`;
  - `Break.Policy`;
  - `Rotation.Math`.
- **World (headless game world, stepped with `UpdateLockOn`, since test worlds never tick):**
  - `World.Registry`;
  - `World.AcquireSwitchBreak` (acquire, switch L/R, analog flick, distance break with
    hysteresis, auto-next, lock disable, delegates);
  - `World.LineOfSight` (a real blocking box; timeout, regain reset, acquisition skips hidden
    targets);
  - `World.Capacity`;
  - `World.InvalidationAndFilter`;
  - `World.SoftTarget`;
  - `World.StrafeRestore` (an `ACharacter`'s movement flags are saved and restored);
  - `World.Lua`.

The tests include negative controls (no target that way, dead-zone noise, regained sight, wrong
filter, at capacity, bad Lua arguments). A mutation run that inverted the switch direction and
loosened the distance break made `Break.Policy`, `Switch.LeftRight` and `World.AcquireSwitchBreak`
fail as expected.

## Provenance

Adapted from two MIT plugins. The licenses are in `ThirdPartyLicenses/`, and every adapted file
carries a header.

- **LockOnTarget** (J1blCblu / Ivan Baktenkov), file `LockOnTarget-J1blCblu-MIT.txt`:
  - weighted target handler (primary rejection, rank, then a secondary LOS pass);
  - TargetComponent (points, capacity, delegates) and the TargetManager-style registry;
  - input buffer and freeze, which became `FUWSwitchInputGate`;
  - ControllerRotationExtension (sleep tolerance, spring-arm tick prerequisite);
  - the server RPC with validation and `COND_SkipOwner` replication.
- **TargetSystem** (Mickael Daniel), file `TargetSystem-mklabs-MIT.txt`:
  - toggle and axis-threshold switching;
  - the LOS break delay (0 or less means immediate);
  - control-rotation and strafe flags;
  - the distance pitch formula.

Both were rewritten to our naming and to UE 5.8 APIs. Neither plugin is a dependency.
