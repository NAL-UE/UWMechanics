# UWProcessor: in-world programmable block

`AUWProcessor` (`/Script/UWProcessor.UWProcessor`) is a primitive that runs a short program. Level
authors use it for logic that would otherwise take a chain of gates, counters and timers, or a Lua
mod. Examples: "open the door for 3 s after the third press", "cycle these lights", "a combination
lock". The language and limits are built so that player-made (UGC) programs are safe to run on a
server.

**Provenance.** The behaviour is modelled on the publicly documented logic processor in *Mindustry*
(a link-based instruction set and a per-tick instruction budget) and on the wiring components in
*Barotrauma* (signals that carry a value, memory and delay). This is a clean-room design: no code
from either game was read or copied. Mindustry is GPLv3, and Barotrauma's source is shared under an
EULA and is not open source.

## Runtime model

| | |
|---|---|
| Where it runs | Server or standalone only. Clients receive `DisplayText`, `CompileError` and `LastWarning` by replication. |
| Budget | At most `InstructionsPerTick` instructions per tick (default 50, hard cap 1000). An infinite loop just keeps running at that rate. |
| Limits | 1000 instructions, 256 variables, 256-character strings, 1024-character print buffer, 32 links, 64 KB of source. |
| Faults | A missing link, an unknown tag or a failed control is counted as a warning (`LastWarning` = `line N: ...`). The program never aborts. |
| Determinism | `op rand` uses `Seed`. The same seed with the same inputs always gives the same run. |
| Values | Each value is a number (double) or a string. A variable that was never set reads as `0`. NaN and infinity are stored as `0`. |
| Lifecycle | `Activate` runs the program (and restarts it after `stop`). `Deactivate` pauses it. `Reset` restarts it from scratch. `Disable` stops it. `bAutoStart` starts it at BeginPlay. |

**Links.** `Links[i]` in the editor (or `uw.proc.link`) is `link<i>` in the program. You can also
name a link by its primitive id as a string: `sensor a "Door_1" @active`. With `bListenToLinks`
(the default), every link is wired to send its signals to the processor, so `recv` and
`sensor @value` can see them. **Outputs** are the processor's ordinary connections
(`uw.connect(proc, x)`), and they receive what `send` sends.

## Language

- One instruction per line. Several instructions can share a line if separated by `;`.
- `#` starts a comment.
- `name:` defines a label.
- Mnemonics are case-insensitive, and so are variable and signal names.
- Strings are written in `"..."` and support the escapes `\n`, `\t` and `\"`.
- A **bare word** in a signal-name or channel position is a literal name. To read the name from a
  variable instead, write `$var`.

| Instruction | Effect |
|---|---|
| `set v x` | `v = x`. `set @counter x` jumps to instruction index `x`. |
| `op <op> v a b` | Binary operations: `add sub mul div idiv mod pow min max and or xor shl shr land lor eq ne lt le gt ge stricteq`. Symbol forms are also accepted: `+ - * / // % ^ && \|\| == != < <= > >= ===`. |
| `op <op> v a` | Unary operations: `not neg abs floor ceil round sqrt sin cos tan log rand len`. Trigonometry works in degrees. `rand a` returns a value in [0, a). |
| `jump L always` / `jump L <cond> a b` | `cond` is one of `eq ne lt le gt ge stricteq` (or the symbol forms). `L` is a label or an instruction index. |
| `wait s` | Pause for `s` seconds of game time. Ends this tick. |
| `yield` | End this tick. |
| `end` | Restart from instruction 0 and end this tick. Running off the end of the program also restarts it, but without ending the tick. |
| `stop` | Halt until the processor is reset or reactivated. |
| `sensor v link @prop` | `@exists @active @state(0/1/2) @value @bool @count` (the last signal from that link) `@x @y @z @connections @id` |
| `control link <action>` | Actions: `activate deactivate toggle reset disable`. |
| `send Name [value [bool]]` | Sends to every output. `value` defaults to 1, and `bool` defaults to `value != 0`. |
| `sendto link Name [value [bool]]` | Sends to one link (with the same signal-depth guard as `SendSignal`). |
| `emit UW.Tag.Channel [value]` | Broadcasts on the signal bus. Warns if the tag is not registered. |
| `recv v Name [@value\|@bool\|@count\|@fresh]` | Reads the inbox. `@fresh` is 1 once per new signal, and reading it clears it. |
| `print x` / `printflush` | Builds up display text, then publishes it to `DisplayText` and `OnDisplayChanged`. |
| `noop` | Does nothing. |

**Built-in values:**

| Name | Meaning |
|---|---|
| `@time` | Seconds since the program started. |
| `@tick` | Number of ticks run. |
| `@counter` | Index of the next instruction. You can also write to it. |
| `@ipt` | The instruction budget per tick. |
| `@links` | Number of links. |
| `@sender` | Id of the last signal's sender. |
| `@signal` | Name of the last signal. |
| `@this` | This processor's id. |
| `@pi`, `@e` | The constants π and e. |
| `true`, `false`, `null` | 1, 0 and 0. |

## Examples

**The plate opens the door for 3 seconds.** `link0` is a pressure plate and `link1` is a door.

```
loop:
  recv p Pressed @fresh
  jump loop eq p 0
  sendto link1 Open 1 true
  wait 3
  sendto link1 Close 0 false
```

**Combination lock (switch order 2 → 0 → 1).** Wrong input resets the sequence.

```
loop:
  recv s @signal          # name of the last signal
  recv f Activated @fresh
  jump loop eq f 0
  set who @sender
  sensor a link0 @id; sensor b link1 @id; sensor c link2 @id
  set want c              # step 0 expects link2
  jump s1 ne step 1
  set want a
s1:
  jump s2 ne step 2
  set want b
s2:
  jump bad ne who want
  op add step step 1
  jump loop lt step 3
  sendto link3 Open 1 true
  print "OPEN"; printflush
  stop
bad:
  set step 0
  print "WRONG"; printflush
```

**Pulse generator.** It sends `Tick` to its outputs twice per second.

```
send Tick 1 true
wait 0.5
```

## Lua and the AI Editor (`uw.proc`)

```lua
local info = assert(uw.proc.check(src))                 -- {instructions, variables} or nil, "line N: ...\n..."
local r    = uw.proc.run(src, 120, 50, 1/60)            -- dry run with no world: {executed,halted,pc,time,prints,sent,vars,...}
local p    = uw.spawn("/Script/UWProcessor.UWProcessor", 0, 0, 100)
uw.proc.link(p, "Plate_1"); uw.proc.link(p, "Door_1")   -- become link0 and link1
assert(uw.proc.set_program(p, src))
print(uw.proc.status(p))                                 -- {running,pc,warnings,lastWarning,display,vars,...}
```

`run` lets the model test a program before placing it: `send` and `emit` are recorded in `sent`, and
`printflush` output is recorded in `prints`. Blueprint: `UUWProcessorSubsystem::CheckProgram`.

## Debugging

With UWDevTools enabled, the Cog window **NALWorlds.Primitives** lists processors alongside every
other primitive and shows their wiring.

## Tests

`UWMechanics.Processor.*` contains 13 tests:

- **Assembler:** valid and error programs, round trip through `Disassemble`.
- **VM:** loop/stop, budget, wait timing, arithmetic edge cases, computed jumps, determinism, inbox, host calls.
- **Lua dry run.**
- **Actor in a world:** link wiring in both directions, control, output signals, swapping the program at runtime, faults as warnings.
