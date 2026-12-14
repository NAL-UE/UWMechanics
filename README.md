# UW Mechanics

Reusable gameplay mechanics for the NALWorlds constructor. Seven independent runtime modules; each
depends only on the engine and `UEWorldsCore` (never on another UEWorldsCore gameplay module or on a
sibling here), so any of them can be enabled, dropped or copied into another project on its own.
Integration with the rest of the stack goes through interfaces, gameplay tags and
GameplayMessageSubsystem channels.

| Module | What it gives you | Lua | Doc |
|---|---|---|---|
| **UWTargeting** | Zelda-style lock-on: weighted acquisition, left/right/flick switching, break rules, camera assist, strafe mode, soft-target aim assist, replicated | `uw.targeting` | [docs/UWTARGETING.md](docs/UWTARGETING.md) |
| **UWLogicSolver** | Randomizer logic engine: rule language, reachability, assumed fill, multiworld, entrance shuffle, playthrough spheres, "is this world completable?" reports | `uw.logic` | [docs/UWLOGICSOLVER.md](docs/UWLOGICSOLVER.md) |
| **UWSchedules** | Time loops and calendars, Cycle/Permanent world flags, conditional NPC timetables, timed events, catch-up on time skips, conversation overrides, save/load, replicated clock | `uw.schedule` | [docs/UWSCHEDULES.md](docs/UWSCHEDULES.md) |
| **UWPlatformFighter** | Platform-fighter rules: percent knockback, hitstun/hitlag, Sakurai angle, DI/SDI, stale moves, shields, blast zones, stock/time matches | `uw.fighter` | [docs/UWPLATFORMFIGHTER.md](docs/UWPLATFORMFIGHTER.md) |
| **UWPlatformer** | Platformer feel on any ACharacter (ALS included) without replacing its movement component: coyote time, jump buffer, jump chain, wall kick/slide, ledge grab, ground pound, corner correction | `uw.platformer` | [docs/UWPLATFORMER.md](docs/UWPLATFORMER.md) |
| **UWRacing** | Vehicle-agnostic racing layer: spline tracks, laps/checkpoints/wrong-way, live standings, position-based items, catch-up, AI racers, ghosts | `uw.racing` | [docs/UWRACING.md](docs/UWRACING.md) |
| **UWProcessor** | Programmable logic block (`AUWProcessor` primitive): small assembly language, links to other primitives, sensor/control/send/recv/emit, per-tick budget, deterministic, faults become warnings; dry-run for the AI editor | `uw.proc` | [docs/UWPROCESSOR.md](docs/UWPROCESSOR.md) |

## Provenance

- **UWTargeting** adapts MIT C++ from [mklabs/ue4-targetsystemplugin](https://github.com/mklabs/ue4-targetsystemplugin)
  and [J1blCblu/LockOnTarget](https://github.com/J1blCblu/LockOnTarget).
- **UWLogicSolver** ports algorithms from the MIT Python of [Archipelago](https://github.com/ArchipelagoMW/Archipelago)
  and [OoT-Randomizer](https://github.com/OoTRandomizer/OoT-Randomizer).
- Every adapted file names its source in a header comment; licenses are in `ThirdPartyLicenses/`.
- **UWProcessor** is a clean-room design whose behaviour follows the public documentation of the
  Mindustry logic processor (GPLv3) and Barotrauma signal components (EULA). No code from either was read or copied.
- The other four modules are original code written from publicly documented mechanics. No code from
  game decompilations (which remains the game publishers' copyright) was used or consulted.

## Tests

114 automation tests live inside the modules (`Private/Tests`, `UWMechanics.<Module>.*`):

```bash
"D:/UE/UE_5.8/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" "D:/Developer/UE/NALWorlds/NALWorlds/NALWorlds.uproject" \
  -unattended -nopause -NullRHI -nosplash -nosound -nocef -nocrashreports \
  -ExecCmds="Automation RunTests UWMechanics; Quit" -TestExit="Automation Test Queue Empty" \
  -DisablePlugins=UWJankYard,UnrealGenAISupport,VibeUE -ReportExportPath=<dir> -log
```

The headless editor does not exit on its own: kill it (and its children) once `<dir>/index.json` appears.

## Known limits

- Multiplayer paths (targeting RPCs, schedule clock replication, platformer on remote clients) compile
  and follow server-authoritative patterns but have not yet been exercised in a real networked session.
- UWPlatformer on remote clients is best effort: its velocity changes are not part of the movement
  component's saved moves, so high latency can produce small corrections.
