# UWLogicSolver — randomizer logic engine

A C++ adaptation of the logic engines of **Archipelago** (`BaseClasses.py`, `Fill.py`) and
**OoT-Randomizer** (`Fill.py`, `Search.py`, `State.py`, `RuleParser.py`, `Entrance.py`, `Region.py`,
`Location.py`). Both are MIT-licensed; see `ThirdPartyLicenses/Archipelago-MIT.txt` and
`ThirdPartyLicenses/OoT-Randomizer-MIT.txt`. The module depends only on engine modules (Core, CoreUObject,
Engine, GameplayTags, Json) and UEWorldsCore.

It answers these questions about a world made of regions, doors and item locations:

- **Can it be finished?** (`validate`) If not, which locations are out of reach and which items are missing.
- **Where can the items go so that it stays finishable?** (`generate`) This is the randomizer fill, optionally with shuffled entrances.
- **What is the shortest route to the goal?** (`playthrough`) The route as spheres.

## Data model (`UWLogicTypes.h`)

| Struct | What it holds |
|---|---|
| `FUWLogicWorldDef` | `Players`, `bShuffleEntrances`, `bCrossWorldItems`, `bPadWithFiller`, `FillerItemName` ("Nothing"), `MaxAttempts` |
| `FUWLogicPlayerDef` | `Name`, `StartRegion`, `Goal` (a rule), `Accessibility` Full/Minimal, `Regions`, `Entrances`, `Locations`, `Items` (pool), `StartInventory` |
| `FUWLogicEntranceDef` | Directed `From`→`To` door with a `Rule`. For entrance shuffle it also takes `Reverse` (the name of its way back) and `ShuffleGroup`. |
| `FUWLogicLocationDef` | `Region`, `Rule`, fixed `Item`/`ItemPlayer`, `bEvent`, `Type` Default/Priority/Excluded, `AllowedItems`, `AllowedGroups`, `ForbiddenGroups`, `bOwnItemsOnly` |
| `FUWLogicItemDef` | `Name`, `Classification` Progression/Useful/Filler/Trap, `Groups`, `Count` |

Conventions:

- **Names** are case-insensitive. Regions referenced by entrances or locations are declared implicitly.
- **Unnamed entrances** are named `"From -> To"`.
- **Auto-promotion:** an item that any rule references is promoted to Progression. This matches AP's rule that logic items are advancement items.
- **Event locations** hold a fixed item and are collected automatically by sweeps. Boss kills, switches and goal tokens are events.
- **Fixed items:** a location with `Item` set (and `bEvent` false) is a locked placement. `ItemPlayer` names the owner in a multiworld; empty means the location's owner.
- **Padding:** if the pool is smaller than the fillable locations, the shortfall is filled with `FillerItemName` items (`bPadWithFiller`). If the pool is larger, surplus filler and traps are dropped with a warning.

## Rule language (`UWLogicRule.h`)

```
expr     := and_expr (('or' | '||') and_expr)*
and_expr := unary (('and' | '&&') unary)*
unary    := ('not' | '!') unary | primary
primary  := '(' expr ')' | true | false | call | name
call     := has(name [, n]) | count(name, n) | group(name [, n])
          | can_reach(region) | can_reach_location(location)
name     := identifier | "quoted" | 'quoted'   [ '@' player-name-or-1-based-number ]
```

- **Bare names:** a bare `Bow` means `has(Bow)`.
- **Precedence:** `not` > `and` > `or`.
- **Identifiers** may contain `.` and `-` (`Key.Forest`, `Small-Key`). Names with spaces must be quoted.
- **`@player`** points a reference at another player's world. For example, `count('Small Key'@Bob, 2)` and `can_reach(Vault@2)` are cross-player rules.
- **No runtime string eval.** Rules are parsed once and compiled to a flat node array. Compiling folds constants, flattens nested and/or, collapses double `not`, and puts cheap item tests first.
- **Error positions:** syntax errors report a 1-based column, for example `column 8: expected ')', found end of rule`. Semantic errors (unknown region, location or player) report the column and the rule's owner.
- **Depth limit:** nesting deeper than 200 is an error rather than a stack overflow.

## Algorithms

- **State:** `FUWLogicState` follows AP `CollectionState`.
  - Region reachability is a cached fixed point per player that only retries blocked entrances (AP `blocked_connections` / OoTR failed-exit queue).
  - **Indirect conditions are derived automatically.** An entrance whose rule reads `can_reach(R)` is re-queued when R becomes reachable, so there is no hand-written `register_indirect_condition`. Cross-player readers are invalidated through a watcher closure.
  - `Sweep()` is AP `sweep_for_advancements`.
- **Fill:** `FUWLogicFiller::DistributeItems` follows AP `distribute_items_restrictive`.
  - **Priority locations** come first.
  - **Progression** uses assumed fill (`fill_restrictive`):
    - It works from the maximum state: the base state plus every remaining item.
    - Restricted items go first, ordered by how few locations accept them (OoTR).
    - One item per player is placed per round.
    - Failures are handled by safe and unsafe swaps, with a per-item swap limit.
  - **Accessibility:** `accessibility_corrections` and `inaccessible_location_rules` run next.
  - **The rest:**
    - Filler goes to excluded locations.
    - Useful items, then filler and traps, go to the remaining locations, with swaps so that allow-list slots are not starved.
  - **Final check:** `fulfills_accessibility`.
  - **Determinism:** randomness comes from one `FRandomStream`, so the same seed always gives the same placement.
- **Accessibility:** under Full, every location of the player must be reachable. Under Minimal, only the goal must be.
- **Retries:** `Generate` retries a failed attempt up to `MaxAttempts` times (entrance shuffle, then fill), and the RNG continues across attempts. Structural compile errors fail at once.
- **Entrance shuffle:** this is OoTR-style two-way pairing.
  - **Rewiring:** within a shuffle group, door i leads to the B side of pair p(i), and that pair's reverse leads back to door i's room. Rules stay on their doors.
  - **Validation:** a layout is accepted only if, with every item owned, all Full players' locations and all goals are reachable. Otherwise it is re-rolled, up to 20 tries per attempt.
- **Playthrough** follows AP `create_playthrough`:
  1. Raw spheres.
  2. Cull from the last sphere down, so that only locations the goal needs remain.
  3. Prune start-inventory items.
  4. Re-sphere.
  
  Sphere 0 lists the start items that are actually needed.
- **Validation report:** for each unreachable location the report explains why:
  - *"its rule fails; missing: Shovel"*
  - *"region 'Castle' is unreachable; blocked at 'Start -> Castle' needs Sword"*
  - *"region 'X' is cut off"*
  
  For each missing item it says where that item is: *"Sword: have 0/1; at 'Castle Chest' (unreachable)"*, *"exists nowhere in the world"* or *"unplaced (in the item pool)"*.

  The report also contains:
  - unreachable regions
  - unmet goals
  - an optimistic pool check (`beatableWithPool`)
  - the spheres

## C++ / Blueprint API

`FUWLogicSolver` (stateless, `UWLogicSolver.h`):

```cpp
FUWLogicValidationReport Validate(const FUWLogicWorldDef&);
FUWLogicGenerateResult   Generate(const FUWLogicWorldDef&, int32 Seed);
bool Playthrough(const FUWLogicWorldDef&, TArray<FUWLogicSphere>&, FString& OutError);
bool CheckRule(const FString& Rule, FString& OutCanonical, FString& OutError);
bool WorldFromJson(const FString&, FUWLogicWorldDef&, FString& OutError);   FString WorldToJson(...);
bool ValidateJson(const FString&, FString& Out); bool GenerateJson(const FString&, int32, FString& Out);
bool PlaythroughJson(const FString& WorldOrResult, FString& Out);
```

`UUWLogicSolverSubsystem` (a GameInstance subsystem, category `UW Mechanics|LogicSolver`) exposes the same calls as BlueprintCallable functions:
- `ValidateWorld`, `GenerateWorld` and `PlaythroughWorld` take structs.
- `ValidateJson`, `GenerateJson` and `PlaythroughJson` take JSON strings.
- `WorldFromJson`, `WorldToJson` and `CheckRule` are also exposed.

The subsystem also registers the `uw.logic` Lua table.

The `World` in a generate result has every location's item fixed and pool counts set to 0. The item declarations are kept so that groups and classes survive. Feeding this world back into `Validate` or `Playthrough` reproduces the seed.

## JSON

Keys are camelCase, enums are lowercase strings, and defaults may be omitted. Items may be plain strings.

```json
{ "players": [ {
    "name": "Hero", "startRegion": "Village", "goal": "has(Victory)", "accessibility": "full",
    "entrances": [ {"from": "Village", "to": "Cave", "rule": "has(Lamp)"},
                   {"name": "Door", "from": "Village", "to": "Inn", "reverse": "Door Back", "shuffleGroup": "doors"} ],
    "locations": [ {"name": "Chest", "region": "Village"},
                   {"name": "Pedestal", "region": "Cave", "allowedGroups": ["Gem"]},
                   {"name": "Boss", "region": "Cave", "rule": "group(Gem, 1)", "item": "Victory", "event": true} ],
    "items": [ {"name": "Lamp", "classification": "progression"}, {"name": "Ruby", "groups": ["Gem"]}, "Rupee" ],
    "startInventory": [ {"name": "Boots", "count": 1} ] } ],
  "shuffleEntrances": false, "crossWorldItems": true, "padWithFiller": true, "fillerItem": "Nothing", "maxAttempts": 10 }
```

**Reading errors** name the path of the bad field, for example `players[0].locations[3].event: expected true or false`.

**Result shapes:**
- **Validate:** `{valid, beatable, allLocationsReachable, hasUnplacedPool, beatableWithPool, numLocations, numReachable, unreachable:[{player, location, region, regionReachable, reason, missing:[...]}], unreachableRegions, unmetGoals, spheres, errors, warnings}`
- **Generate:** `{success, seed, attempts, elapsedMs, error?, placements:[{player, location, itemPlayer, item, classification}], entrances:[{player, entrance, from, to}], spheres, warnings, world}`
- **Playthrough:** `{spheres:[{index, entries:[...]}]}`

## Lua (`uw.logic`)

```lua
uw.logic.validate(world_json)          --> report JSON
uw.logic.generate(world_json, seed)    --> result JSON   (nil, result JSON with "error" on failure)
uw.logic.playthrough(world_or_result)  --> spheres JSON
uw.logic.check_rule("a or b and c")    --> "(has(a) or (has(b) and has(c)))"   (nil, "column N: ..." on error)
```

`GetApiReferenceLines()` gives the AI Editor the signatures, the JSON shape, the rule grammar and a worked example.

## Tests (`UWMechanics.Logic.*`, 13)

| Test | Proves |
|---|---|
| `Parser.Precedence` | 13 canonical forms (not > and > or, quoting, `@player`, aliases); the canonical form re-parses to itself |
| `Parser.Errors` | 11 syntax errors with exact columns; a nesting-depth guard; compile errors for unknown regions and players |
| `Lua.Surface` | The `uw.logic` functions, the reference lines, Lua number seeds, and the (nil, message) failures |
| `State.Reachability` | `count` keys, an event chain swept by `Sweep`, indirect `can_reach` (door examined before its region is reachable), and cache invalidation on `Remove` |
| `Fill.ZeldaAlwaysBeatable` | 200 seeds of a Zelda-shaped world. An **independent naive oracle** that shares no code with the solver confirms each seed is beatable with all locations reachable; dungeon keys stay in their dungeon; the Bow lands in 16 different spots |
| `Fill.Predicates` | 60 seeds honour allowed groups, an allow-list slot, excluded and priority locations, and a locked item; negative control: an unfillable slot is reported |
| `Fill.Multiworld` | Two players whose keys must sit in each other's world, a cross-player goal, and the expected spheres; negative controls: cross-world items off makes the fill impossible, and a fixed placement leaves both goals unmet |
| `Analysis.ImpossibleWorld` | Generation refuses the world; the report names the gate and says where the Sword is or that the Shovel exists nowhere; positive control |
| `Fill.Determinism` | The same seed gives identical result JSON; 10 other seeds give 10 different placements |
| `Analysis.Spheres` | Exact spheres with a redundant Lamp, an unneeded Hookshot and an unneeded start item culled; negative control |
| `Json.RoundTrip` | World → JSON → world → identical JSON; hand-written JSON through generate, playthrough and validate; malformed input and error paths |
| `EntranceShuffle` | 40 seeds give 31 distinct layouts, all two-way consistent and reachable according to the oracle; a missing reverse is refused |
| `Performance` | 2 players × 1000 locations: generate takes about 13–15 ms and validate (including the playthrough) about 5 ms, in an editor Development build |

Run: `run_mech_tests.ps1 -Filter UWMechanics.Logic -Tag logic`.
