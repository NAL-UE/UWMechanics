# UWPlatformFighter — platform-fighter combat rules

Percent damage, knockback that scales with percent, hitlag, hitstun, launch decay, DI/SDI,
stale-move negation, shields, blast zones, stocks and matches. Built from the publicly documented
formulas of the genre (community wikis), not from any game's code. Every constant is data in a
ruleset, because each game tunes them differently.

Module: `Source/UWPlatformFighter` (Runtime). Depends on engine modules, `UEWorldsCore` (Lua
extension seam only) and `GameplayMessageRuntime`. No dependency on other UEWorldsCore or
UWMechanics modules.

## Layers

| Layer | Type | What it does |
|---|---|---|
| Rules data | `FUWFighterRules`, `UUWFighterRuleset` (data asset) | Every constant: knockback formula, multipliers, hitlag, DI, staling, shield, respawn |
| Pure math | `FUWFighterMath`, `FUWStaleMoveQueue`, `FUWShieldState` | Frame-based (60 Hz) formulas, no world |
| Fighter | `UUWFighterComponent` | Put it on any pawn: `ApplyHit`, launch integration, states, replication |
| Stage | `AUWBlastZone` | Box; leaving it KOs |
| Referee | `UUWFighterMatchSubsystem` (world subsystem, Game/PIE worlds) | Participants, stock/time matches, winner, messages, `uw.fighter` |

## Formulas (defaults; all in `FUWFighterRules`)

- **Knockback**: `KB = ((((p/10 + p*d/20) * 200/(w+100) * 1.4) + 18) * KBG/100) + BKB`, with
  `p` = victim percent **after** the hit, `d` = damage after staling, `w` = weight.
  Then, in order: crouch cancel (`CrouchCancelKBMultiplier`), rage (attacker percent, linear
  35%→150% to x1.1 or a `RageCurve`), 1v1 multiplier (`bApply1v1Multipliers`, exactly two
  fighters registered), `KnockbackScale`, `KnockbackCap`.
- **Set knockback** (`bUseSetKnockback`): `((((1 + 10*SKB/20) * 200/(w+100) * 1.4) + 18) * KBG/100) + BKB`
  — percent-independent, still weight-dependent. `bWeightIndependent` forces `w = 100`.
- **Hitstun** frames = `floor(KB * HitstunMultiplier)` (0.4). **Tumble** when `KB >= TumbleThreshold` (80).
- **Hitlag** frames = `floor((d * HitlagDamageScale + HitlagBase) * element * hitbox mult [* crouch])`,
  capped at `HitlagCap`. Melee-like: `d/3 + 3`, cap 20. Ultimate-like: `d*0.65 + 6`, cap 30.
  Element multipliers are a `TMap<FGameplayTag,float>` (presets give `UW.Fighter.Element.Electric` 1.5).
- **Launch**: speed = `KB * 0.03` units/frame; each frame the launch magnitude loses
  `LaunchDecayPerFrame` (0.051), direction kept. Gravity runs on a separate fall channel
  (`Gravity`, capped by `FallSpeed`, both per fighter). `UnitToCm` maps units to Unreal cm.
- **Angles** (0 = away from attacker, 90 = up): `361` Sakurai angle — airborne victim gets
  `SakuraiAirAngle`; grounded gets `SakuraiGroundLowAngle` below `SakuraiGroundKBMin`,
  `SakuraiGroundHighAngle` at/above `SakuraiGroundKBMax`, interpolated in between (equal Min/Max
  gives a step). `365` autolink — along the attacker's velocity, else `AutolinkFallbackAngle`.
- **DI**: rotation = `DIMaxAngleDeg (18) * (stick component perpendicular to the launch)`;
  stick along the launch line = 0, fully perpendicular = ±18. Deadzone `DIDeadzone`. The stick is
  read when hitlag **ends** (the `FinalAngleDeg` in the hit result is the preview at impact).
- **SDI**: during hitlag, a fresh smash input (stick crosses `SDIThreshold`, or rotates at least
  `SDIRetriggerAngleDeg` while held) moves the victim `SDIDistance * hitbox SDIMultiplier` units.
- **Staling**: attacker-owned queue of the last N moves (N = `StaleReductions.Num()`, 9 by
  default, reductions 0.09…0.01 most-recent first). Multiplier = `1 - sum(reductions of slots
  holding this move)`; a move absent from the queue gets `FreshBonus`. `MoveId = None` never stales.
- **Shield**: `ShieldMaxHealth`, regen per frame when not held, depletion per frame when held;
  shield damage = `d * ShieldDamageMultiplier + hitbox ShieldDamage`; shieldstun =
  `floor(d * ShieldstunMultiplier + ShieldstunBase)`; at 0 health → `ShieldBreak` for
  `ShieldBreakFrames`, then back with `ShieldBreakRecoverHealth`. `bUnblockable` hitboxes skip shields.
- **Clank**: higher `Priority` wins; same tier: damage within `ClankDamageThreshold` (9) → both
  rebound, else the stronger wins; `bTranscendent` never clanks. (`FUWFighterMath::ResolveClank` —
  the hitbox collision itself is the game's.)

Presets (`EUWFighterRulesetPreset`, `FUWFighterRules::MakePreset`, `UUWFighterRuleset::ApplyPreset`):
`MeleeLike`, `UltimateLike` (the built-in fallback), `Casual` (x0.85 knockback, no staling, no SDI,
no rage, 3 s respawn invincibility). Preset values are approximations of documented behaviour, meant
as starting points.

## UUWFighterComponent

Add to any `ACharacter` or pawn. Server-authoritative; replicates `State`, `Percent`, `Stocks`,
`ShieldHealth`, `KOCount`, `FallCount`; position replicates through the owner's own movement
replication. Clients mirror the hitlag freeze from `OnRep_State`.

- `ApplyHit(Attacker, Hitbox, StickInput) -> FUWHitResult` — shield path or body path; body path adds
  percent, computes KB/angle/hitstun/hitlag, freezes victim **and** attacker for hitlag
  (`CustomTimeDilation`; an attacker without a fighter component is frozen and released by the
  victim), then launches.
- Launch is integrated by the component in fixed 60 Hz frames (`StepSimulation` from tick,
  `AdvanceFrames(N)` for lockstep/tests) and the owner is swept with `SetActorLocation`. For an
  `ACharacter` the movement component is switched to `MOVE_None` during the launch and handed back in
  `MOVE_Falling` with the residual fall speed when the launch has decayed and hitstun is over.
  Blocking hits slide the launch along the surface.
- States: `Idle, Hitlag, Hitstun, Tumble, Shield, ShieldBreak, Invincible, KO`. `CanAct()` is true in
  Idle/Invincible/Shield outside shieldstun.
- `SetShieldHeld`, `SetStickInput` (forwards to the server via an unreliable RPC, clamped),
  `GrantInvincibility`, `KnockOut`, `RespawnAt`, `ResetForMatch`, `SetPercent`, `GetStaleMultiplier`.
- Delegates: `OnHit`, `OnLaunched`, `OnKO`, `OnStateChanged`, `OnRespawned`.
- Crouch cancel reads `bCrouching` or the owning character's `bIsCrouched`.
- Stick convention: `X` along `PlaneRightAxis` (default world +Y, a side-view camera), `Y` up.

## AUWBlastZone

Box (`Bounds`, default extent 4000×4000×2500). Each tick it position-tests every registered fighter
(`bPollFighters`) — robust against fast launches and teleports — and also reacts to end-overlap.
`EvaluateFighters()` / `EvaluateActor()` are callable directly. Respawn points: `RespawnPoints`
actors, else `DefaultRespawnOffset` from the box centre; the subsystem picks the point farthest from
the other fighters still in play.

KO flow: stock taken (unless infinite), `FallCount++`, the last attacker within `KOCreditSeconds`
gets `KOCount++`, respawn after `RespawnDelaySeconds` with `RespawnInvincibilitySeconds`
invincibility. Zero stocks = eliminated, no respawn.

## UUWFighterMatchSubsystem

- `StartMatch(Stocks, TimeLimitSeconds)`: `Stocks > 0` → stock match (time limit optional: on
  timeout most stocks, then lowest percent); `Stocks <= 0` → time match with infinite stocks, score =
  KOs − falls. Ties are draws (null winner); sudden death is left to the game mode.
- `OnMatchEnded`, `OnFighterKO` delegates; `GetWinner`, `GetScore`, `IsOneVsOne`, `DefaultRuleset`.
- GameplayMessageSubsystem channels (when the game instance has one):
  `UW.Fighter.Message.Hit` (`FUWFighterHitMessage`), `UW.Fighter.Message.KO` (`FUWFighterKOMessage`),
  `UW.Fighter.Message.MatchStart` / `UW.Fighter.Message.MatchEnd` (`FUWFighterMatchMessage`).

## Lua: `uw.fighter`

Registered once per process by the first live match subsystem (ref-counted), routed to the most
recently created game/PIE world. Actors are addressed by name (as `uw.spawn` returns).

```lua
uw.fighter.start_match(3, 0)                           -- 3 stocks, no time limit -> participant count
local r = uw.fighter.hit("Brawler_1", "Brawler_2", 12, 361, 40, 90)  -- JSON result
uw.fighter.set_percent("Brawler_2", 120)
local p = uw.fighter.get_percent("Brawler_2")
local s = uw.fighter.get_stocks("Brawler_2")           -- -1 = infinite
local st = uw.fighter.get_state("Brawler_2")           -- idle|hitlag|hitstun|tumble|shield|shield_break|invincible|ko
```

## Tags

`UW.Fighter.Message.{Hit,KO,MatchStart,MatchEnd}`,
`UW.Fighter.Element.{Normal,Electric,Fire,Ice,Darkness,Slash}` — `UWPlatformFighterTags.h`.

## Tests (`UWMechanics.Fighter.*`)

Math: knockback formula vs an independent double-precision implementation (7 combos), modifiers
(crouch, 1v1, rage, cap, scale), set knockback, hitstun/hitlag/tumble, launch speed/decay/gravity,
Sakurai/autolink branches, DI bounds (perpendicular = max, parallel = 0, 500-sample sweep), SDI,
staling queue, shield break/regen, clank, presets. World: `ApplyHit` freezes both fighters, launches
a spawned `ACharacter` along the predicted trajectory and blocks actions for exactly the hitstun
frames; launch direction and DI angle; shield/shieldstun/break/unblockable; staling across hits;
blast-zone KO → stock loss → respawn → invincibility → elimination → winner; time match and draw;
the Lua surface including error paths.

## Not covered (by design)

Hitbox/hurtbox collision volumes and move animation are the game's — this module starts at "this
hitbox touched this fighter". Ledges, techs, grabs-as-a-state, teams and sudden death are not
implemented here.
