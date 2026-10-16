# UWPlatformer: platformer feel for any ACharacter

`UWPlatformer` is a module of the `UWMechanics` plugin. It adds the controls players expect from
a platformer to a character that already exists: coyote time, a jump buffer, variable jump height,
apex hang, a fall speed cap, fast-fall, single/double/triple jump chains, air jumps, wall kicks,
wall slides, ledge grabs, a ground pound, a long jump, corner correction, and keeping a moving
platform's velocity when you jump off it.

It does **not** replace the movement component. `UUWPlatformerComponent` is a plain
`UActorComponent` that drives the owner's existing `UCharacterMovementComponent` (stock, ALS's
`UAlsCharacterMovementComponent`, or any other subclass) through public API only. When you turn
it off, it restores every value it changed.

Depends on: Core, CoreUObject, Engine, GameplayTags, UEWorldsCore, GameplayMessageRuntime, Json.
It has no dependency on ALS, UWCharacter or any other gameplay module.

The mechanics follow publicly documented platformer design (Mario 64-style jump chain, wall kick
and ledge grab, Celeste-style coyote time, buffering and corner correction). The code was written
from scratch. It does not adapt or consult any third-party or decompiled code.

---

## 1. Quick start

### Plain ACharacter (C++)

```cpp
// Constructor
Platformer = CreateDefaultSubobject<UUWPlatformerComponent>(TEXT("Platformer"));
Platformer->PresetName = TEXT("Classic3D");          // or assign Platformer->Profile = <asset>

// Input: send the jump button to the component, NOT to ACharacter::Jump / StopJumping.
void AMyCharacter::OnJumpPressed()  { Platformer->RequestJump(); }
void AMyCharacter::OnJumpReleased() { Platformer->ReleaseJump(); }
void AMyCharacter::OnCrouch(bool b) { Platformer->SetCrouchHeld(b); }      // long jump, ledge drop
void AMyCharacter::OnDown(bool b)   { Platformer->SetFastFallHeld(b); }    // when bFastFall
void AMyCharacter::OnPound()        { Platformer->RequestGroundPound(); }  // when bGroundPound
```

In Blueprint: add the "UW Platformer" component and call the same functions from your input
events (category `UW Mechanics|Platformer|Input`).

### From Lua / the AI Editor

```lua
uw.platformer.set_profile("", "Floaty")          -- "" = the local player's pawn; adds the component
uw.platformer.set_param("", "MaxAirJumps", 3)
print(uw.platformer.get_state(""))               -- JSON
```

---

## 2. Wiring to ALS (ALS-Refactored, `plugins/ThirdParty/ALS`)

ALS uses `UAlsCharacterMovementComponent` (a `UCharacterMovementComponent` subclass with custom
saved moves). The platformer runs on top of it unchanged. ALS has opinions about jumping, mantling
and rotation, so do the following to avoid doing the same thing twice:

| ALS feature | What to do | Why |
|---|---|---|
| `AAlsCharacter::Jump()` | Bind the jump input to `RequestJump/ReleaseJump` instead of `Jump/StopJumping` (in `AAlsCharacterExample::Input_OnJump`, replace the `Jump()` / `StopJumping()` calls; keep `StopRagdolling()` and `StartMantlingGrounded()` only if you want them). | ALS's `Jump()` only jumps while Grounded, Standing and with no locomotion action, so air jumps, wall kicks and coyote jumps would be refused. The component sets velocity and `MOVE_Falling` itself, and calls `ACharacter::OnJumped()` (`bNotifyCharacterOnJumped`), so ALS's jump animation and network event still fire. |
| In-air mantling (`StartMantlingInAir`, runs every tick while InAir) | If the profile has `bLedgeGrab`, set `UAlsCharacterSettings → Mantling → bAllowMantling = false`, or override `IsMantlingAllowedToStart` to return false while `GetPlatformerState()` is LedgeHang/LedgeClimb or while airborne. | Otherwise ALS mantles over the same ledge the platformer is trying to grab. If you prefer ALS mantling (it has proper animations), turn `bLedgeGrab` off instead. |
| Grounded mantling (`StartMantlingGrounded` on jump press) | Optional. Calling it before `RequestJump` lets ALS mantle low walls from the ground. | No conflict: during the mantle ALS is in `MOVE_Custom` with root motion, and the platformer goes Inactive. |
| Rolling, montages, mantling | Nothing to do. | Whenever the movement component has anim root motion, an active root motion source, or a mode other than Walking/NavWalking/Falling, the platformer switches to `Inactive`, gives `GravityScale` back to the base value and leaves velocity alone. |
| Rotation | Keep `bWallKickFaceAway = false`. `bLedgeFaceWall` sets yaw once, when the grab happens. | ALS owns actor rotation; a facing set every frame would fight it. |
| Locomotion mode during a hang | ALS reports an empty LocomotionMode while the platformer holds the character in `MOVE_Flying`. Drive a hang pose from the `UW.Platformer.State.LedgeHang` tag or `OnStateChanged`. | ALS has no hang animation of its own. |

The project's own `AUWCharacter` (UWCharacter, ALSXT) builds on ALS-Refactored. The same rules
apply to it.

---

## 3. What the component changes, and what it restores

When the component is enabled it saves `GravityScale`, `MaxFlySpeed` and `AirControl`. When it is
disabled (`SetPlatformerEnabled(false)`, `Deactivate`, `EndPlay`) it puts all three back. If the
character was hanging or climbing at that moment, it is left in `MOVE_Falling`.

| Value | When it changes |
|---|---|
| `GravityScale` | Every tick: base × profile multiplier (apex, fall, fast-fall). 0 during the ground pound hold. |
| `Velocity` | Jumps, jump cut, fall cap, wall kick, ground pound. Never while Inactive. |
| `AirControl` | Only when the profile sets `bOverrideAirControl`. |
| `MaxFlySpeed` | 0 while hanging, so stick input cannot move the body in `MOVE_Flying`. |
| `MovementMode` | `Falling` on a jump, `Flying` during a hang or climb, `Walking` when a climb ends. |
| Actor location | Hang and climb positions (teleport), and corner-correction nudges (swept). |

The component ticks in `TG_PrePhysics` and registers itself as a tick prerequisite of the movement
component, so a jump decided this frame is moved this frame.

If another system writes `GravityScale` while the platformer is active, the platformer overwrites
it on the next tick. Change the base by disabling, editing and re-enabling (re-enable saves the
new base), or use `GravityScaleMultiplier`.

The platformer assumes gravity points down -Z. Custom gravity directions are not supported.

---

## 4. Features and their settings (`FUWPlatformerSettings`)

Every feature has an on/off toggle in the profile. Units are cm, s and cm/s.

| Feature | Key fields | Behaviour |
|---|---|---|
| Coyote time | `bCoyoteTime`, `CoyoteTime` | For `CoyoteTime` seconds after walking off an edge, a jump still counts as a ground jump. Leaving the ground by jumping does not start this window. |
| Jump buffer | `bJumpBuffer`, `JumpBufferTime` | A press that cannot jump yet is remembered. It fires as soon as a jump becomes possible (landing, wall contact) within the window, and is used only once. A press older than the window is dropped. |
| Variable height | `bVariableJumpHeight`, `JumpCutFactor`, `MinJumpHoldTime` | Releasing the button while rising multiplies upward speed by `JumpCutFactor`, once per jump. A tap is held for at least `MinJumpHoldTime` first. |
| Apex hang | `bApexHang`, `ApexVelocityThreshold`, `ApexGravityMultiplier`, `bApexHangRequiresHeld` | Gravity is reduced while \|Vz\| is under the threshold, optionally only while the button is held. |
| Fall | `FallGravityMultiplier`, `bFallSpeedCap`, `MaxFallSpeed` | Gravity is heavier while falling, and fall speed is capped. |
| Fast fall | `bFastFall`, `FastFallGravityMultiplier`, `FastFallMaxSpeed` | While `SetFastFallHeld(true)` and not rising fast. |
| Jump chain | `bJumpChain`, `JumpChainWindow`, `JumpChainMinGroundSpeed`, `JumpChainVelocities` | A jump within the window after landing, at the minimum ground speed or faster, moves to the next stage. The number of stages is the length of the array. After the last stage the chain starts again at the first. Wall kicks, ledge grabs, ground pounds and long jumps reset the chain. |
| Air jumps | `MaxAirJumps`, `AirJumpVelocity` | Extra jumps in the air. Landing, a ledge grab or a wall kick (`bWallKickRestoresAirJumps`) gives them back. |
| Wall kick | `bWallKick`, `WallKickWindow`, `WallKickUpVelocity`, `WallKickMinAwaySpeed`, `WallKickMinHorizontalSpeed`, `WallKickMinIncomingSpeed`, `WallKickLockout` | A capsule sweep finds walls (\|normal.Z\| ≤ `WallMaxNormalZ`). A jump while touching a wall, or within the window after touching it, reflects the horizontal velocity **at the moment contact began** off the wall. That value is used because the movement component has already slid the velocity along the wall by the next tick. The away speed and total speed are then raised to their minimums and Vz is set. The same wall cannot be kicked again until the lockout ends; the opposite wall of a corridor can. |
| Wall slide | `bWallSlide`, `WallSlideMaxFallSpeed`, `bWallSlideRequiresInput` | While falling against a wall (optionally only while steering into it), fall speed is capped. |
| Ledge grab | `bLedgeGrab`, `LedgeReach`, `LedgeMin/MaxHeightAboveCenter`, `LedgeMaxSlopeAngle`, `LedgeHangOffsetBelowTop`, `LedgeWallGap`, `LedgeClimbInset`, `LedgeClimbDuration`, `LedgeRegrabCooldown`, `LedgeMaxUpSpeedToGrab`, `bLedgeJumpClimbs`, `bLedgeFaceWall` | A horizontal trace finds the wall just under the height band. A downward trace just behind the wall face finds the top. The top must be inside the band and flatter than the slope limit, and the hang spot and the standing spot must both be free (capsule overlap). The character then hangs in `MOVE_Flying` with zero fly speed. Jump (or `RequestLedgeClimb`) climbs: it rises first, then moves onto the ledge. Crouch (or `RequestLedgeDrop`) drops, and the regrab cooldown starts. A ledge on a movable component is followed while hanging and climbing. |
| Ground pound | `bGroundPound`, `GroundPoundHangTime`, `GroundPoundSpeed` | `RequestGroundPound()` in the air freezes the character for the hang time, then drops it at constant speed. Landing sends `GroundPoundLand`. |
| Long jump | `bLongJump`, `LongJumpMinGroundSpeed`, `LongJumpHorizontalSpeed`, `LongJumpVelocity` | A ground jump with crouch held, at the minimum speed or faster, launches along the current direction of travel. |
| Corner correction | `bCornerCorrection`, `CornerCorrectionMaxNudge` | While rising, the capsule is swept up by one frame of travel. If it hits the edge of a ceiling and moving sideways by up to N cm clears the head (the edge ends up at least one radius from the capsule axis), the character is moved sideways. The move only happens if the new position and the sweep up from it are both clear. A flat ceiling is never nudged. |
| Moving platforms | `bInheritPlatformVelocity`, `PlatformVelocityScale`, `bInheritPlatformUpwardOnly` | Before leaving the base, the platformer reads the base velocity and what the movement component will impart (`bImpartBaseVelocityX/Y/Z`). After `SetMovementMode(MOVE_Falling)` it adds the difference, so the total is exactly the share you set. It never doubles, and does not depend on the impart flags. |

### Presets

The plugin carries no content, so the presets are defined in code
(`UUWPlatformerProfile::MakePreset`). To get one as an asset, create a `UUWPlatformerProfile`,
pick `PresetToLoad` and click **Load Preset**.

| | Classic3D | Precision2D | Floaty |
|---|---|---|---|
| Gravity × | 2.0 | 2.5 | 0.7 |
| Jump (cm/s) | chain 1000 / 1250 / 1550 | 1100 | 600 |
| Coyote / buffer (s) | 0.10 / 0.12 | 0.10 / 0.10 | 0.20 / 0.20 |
| Jump cut | 0.55 | 0.40 | 0.60 |
| Max fall (cm/s) | 2600 | 1600 (fast fall 2400) | 900 |
| Air jumps | 0 | 0 | 2 |
| Wall kick / slide | kick / no | kick / slide 300 | kick / slide 200 |
| Ledge grab | yes | no | yes |
| Ground pound / long jump | yes / yes | no / no | no / no |
| Corner nudge (cm) | 15 | 20 | 25 |

For a 2D game, also turn on the movement component's own `bConstrainToPlane`. The platformer
only works on velocity, so the plane constraint stays in effect.

---

## 5. State, tags, events

- `GetPlatformerState()` returns one of `EUWPlatformerState`: Inactive, Grounded, Airborne,
  WallSlide, LedgeHang, LedgeClimb or GroundPound.
- `GetStateTags()` returns one `UW.Platformer.State.*` tag, plus the `UW.Platformer.Move.*` tag of
  the current airborne motion (Jump, ChainJump, AirJump, WallKick, LongJump). The component also
  implements `IGameplayTagAssetInterface`.
- **Tags on the owner.** The module does not depend on GAS. To get the tags on the owner's
  AbilitySystemComponent, mirror them in `OnStateChanged`: remove the old state tag and add the
  new one with `AddLooseGameplayTag`/`RemoveLooseGameplayTag`, using
  `UUWPlatformerComponent::GetStateTag(State)`.
- `OnStateChanged(New, Old)` fires on the server, on the owning client and on simulated proxies
  (from replication).
- `OnPlatformerEvent(FUWPlatformerEventMessage)` fires for every one-shot event. The same payload
  goes to `UGameplayMessageSubsystem` on its `EventTag` channel. Listen on `UW.Platformer.Event`
  to get all of them:
  `Jump` (Stage = chain stage, 0-based), `AirJump` (Stage = air jump index), `LongJump`,
  `WallKick` (Direction = wall normal), `WallSlideStart`, `LedgeGrab` / `LedgeClimb` / `LedgeDrop`
  (Location = ledge point), `GroundPoundStart` / `GroundPoundLand`, `CornerCorrect`
  (Direction = nudge), `Land`.

---

## 6. Networking: what works and what does not

- The logic runs on the authority and on the locally controlled client. It does not run on
  simulated proxies.
- Input calls (`RequestJump`, `ReleaseJump`, `SetCrouchHeld`, `SetFastFallHeld`,
  `RequestGroundPound`, `RequestLedgeDrop`, `RequestLedgeClimb`) run locally first. On a remote
  client they are also sent to the server as reliable server RPCs, and the server runs the same
  logic.
- `Profile`, `PresetName` and the param overrides replicate, so the client simulates with the
  server's numbers. `State` and `MoveTag` replicate to everyone except the owner (`COND_SkipOwner`),
  so simulated proxies can animate. Events reach simulated proxies through an unreliable multicast.
- **A listen-server host is exact.** Logic and movement run in one process.
- **Remote clients are best effort.** The velocity, gravity and movement-mode changes are not part
  of the movement component's saved moves. Each side applies them at its own tick, a few frames
  apart, so under latency the server can correct the client (small snaps at jump start, wall kicks,
  and the start and end of a hang). Fully predicted platforming would need a
  `UCharacterMovementComponent` subclass with custom saved-move flags. That would replace the
  character's movement component (ALS already ships its own subclass), which this module avoids
  by design.
- Lua configuration (`uw.platformer.*`) only runs on the server.

---

## 7. Lua: `uw.platformer`

| Function | Returns |
|---|---|
| `set_profile(actor, preset)` | the preset name in its proper spelling. Adds and enables the component if it is missing. Clears overrides. |
| `get_state(actor)` | JSON `{actor, enabled, state, grounded, jump_stage, air_jumps_used, air_jumps_max, move, preset, profile, overrides, velocity{x,y,z}, tags[]}` |
| `set_param(actor, name, value)` | the value now in effect. `name` is any `FUWPlatformerSettings` field, case-insensitive. Booleans must be `true/false/1/0`, numbers must be numeric, and arrays and vectors use UE text form (`"(700,850,1050)"`). An invalid value changes nothing. |
| `get_param(actor, name)` | the value |
| `enable(actor, bool)` | `"true"` / `"false"` |
| `list_presets()` | `"Classic3D,Precision2D,Floaty"` |
| `list_params()` | the field names, comma-separated |

`actor` is an actor id, name or label. `""` means the local player's pawn (the `UUWAgentTarget`
rules). Errors follow the usual `nil, message` convention. In multi-client PIE only the first game
instance owns the table.

---

## 8. Code map

| File | Contents |
|---|---|
| `Public/UWPlatformerLogic.h` | Pure, world-free logic: `FUWJumpBuffer`, `FUWCoyoteTimer`, `FUWJumpChain`, `FUWVariableJump`, `FUWWallKickWindow` (+ kick velocity), `FUWLedgeGeometry` (traces, evaluation of hit results, climb path), `FUWCornerCorrection`, `FUWPlatformerAirMath` (gravity, fall cap, platform correction) |
| `Public/UWPlatformerTypes.h` | `EUWPlatformerState`, `FUWPlatformerSettings`, `FUWPlatformerParamOverride`, `FUWPlatformerEventMessage` |
| `Public/UWPlatformerProfile.h` | `UUWPlatformerProfile` data asset + presets |
| `Public/UWPlatformerComponent.h` | The component: world queries, movement edits, replication |
| `Public/UWPlatformerSubsystem.h` | Game-instance subsystem that registers `uw.platformer` |
| `Public/UWPlatformerTags.h` | `UW.Platformer.State/Move/Event.*` |
| `Private/Tests/` | 20 automation tests (`UWMechanics.Platformer.*`) |

## 9. Tests

`UWMechanics.Platformer.Logic.*` tests every timer and state machine at its window edges, ledge
evaluation on made-up hit results (including slope, height band, facing and start-penetrating
cases), the climb path, the corner-correction numbers and the gravity math.
`UWMechanics.Platformer.Profile.*` tests the preset values and the by-name parameter
reflection. `UWMechanics.Platformer.World.*` uses a real `ACharacter` on box collision in a
`CreateWorld` world, stepped by hand in production order (platformer step, then the movement
component's tick):

- a jump buffered in the air leaves the ground on landing; a press after the window has closed
  does not
- a coyote jump 2 frames after walking off an edge works; one 8 frames after does not
- a real ledge is grabbed, held for half a second and climbed; a ledge out of reach is ignored
  until the band is widened; dropping starts the regrab cooldown
- disabling restores gravity, air control and fly speed

Trap found while writing these tests: in the editor, `UCharacterMovementComponent::StartFalling`
will not leave a floor until the world has begun play **and** `GetTimeSeconds() >= 1` (a guard
for the first frame of PIE). A test that walks off an edge in a `CreateWorld` world must
`SetBegunPlay(true)` and move `TimeSeconds` forward, and set begun-play back before
`DestroyWorld`.
