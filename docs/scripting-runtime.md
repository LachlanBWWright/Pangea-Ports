# Runtime and authoring

Start at [Lua scripting](lua-scripting.md) for the API index and topic guides.
This document describes the checked-in implementation, including boundaries
where editor metadata and native behavior differ.

## Architecture and sources of truth

| Layer | Responsibility | Source |
| --- | --- | --- |
| Contract | Hook/event names, command phases, result shapes, adapter declarations | `frontend/src/editor/subviews/scripts/scriptContract.ts`, `scriptApiSchema.ts` |
| Generated C metadata | Contract mirror used by native code | [pangea_script_contract.h](../shared/script/pangea_script_contract.h) |
| Shared host | Config, handles, object lifecycle, replacement, command validation, network gate | [pangea_script.c](../shared/script/pangea_script.c), [pangea_script.h](../shared/script/pangea_script.h) |
| Lua backend | Sandbox, callback execution, modules, scheduler, persistence, bindings | [pangea_script_backend_lua.c](../shared/script/pangea_script_backend_lua.c) |
| Presentation | HUD, conversations, sounds, particles and resource lifetime | [pangea_presentation.c](../shared/script/pangea_presentation.c), [pangea_dialogue.c](../shared/script/pangea_dialogue.c) |
| Game adapter | Native constructors, movement, collisions, inventory and mode integration | Each game's `src/Scripting/` or `Source/Scripting/` |
| Editor | Sources, generated dispatcher, sidecars, asset validation and preview | `frontend/src/editor/subviews/scripts/` |

Frontend paths in this table are relative to the monorepo root. A declared
function does not guarantee that every game, actor, level, or mode accepts it.
Read the contract, shared implementation, and relevant native call site together.
Plans and historical TypeScript fixtures are not implementation evidence.

## Loading and modules

Build a game with `PANGEA_ENABLE_SCRIPTING` enabled. The shared library pins Lua
5.4.6 in [CMakeLists.txt](../shared/script/CMakeLists.txt); disabled adapters use
`ScriptBindingsDisabled.c`. Browser builds produced by the editor build scripts
include scripting support.

The adapter initializes the host, registers its supported native objects, loads
the active level's entry from `Data/Scripts/config/levels.json`, and dispatches
game events. A `script` entry selects the Lua entrypoint. Missing optional
configuration preserves the native path; malformed config or scripts produce
status/diagnostic failures. A script load is not a guarantee that later native
operations will succeed.

```lua
local pangea = require("pangea")
pangea.api.requireVersion(1, 1)

return {
  onLevelStart = function(ctx)
    pangea.log.info("Level " .. tostring(ctx.levelNum) .. " started")
  end,
}
```

The entrypoint must return a table. Helpers also return tables or values and
are loaded with `require("helpers.name")`. The runtime search path is
`Data/Scripts/dist/modules/?.lua;Data/Scripts/dist/?.lua`; dot-separated module
names follow Lua's module path rules. `pangea` is preloaded and also available
as a global. Use explicit `require("pangea")` in examples for clarity.

In the editor, edit `Data/Scripts/src/user.lua` or another source module.
`src/main.lua` is the generated dispatcher; `dist/main.lua` is its runtime copy.
"Compile" copies Lua source into `dist/modules/` and builds the dispatcher;
it does not compile Lua bytecode or run a complete Lua syntax/type check.
LuaLS, package validation, and execution in the game provide different checks.

Reload stages a replacement backend and guards native mutations during module
evaluation. Keep spawning, native writes, presentation and persistence writes
inside callbacks rather than top-level module code. A failed staged reload
must not be treated as a successfully replaced running script.

## Hooks, contexts and results

Adventure games use `onLevelLoad/Start/Complete/Unload` and `onFrame`.
Billy Frontier and Mighty Mike use `onAreaLoad/Start/Frame/Complete/Unload`;
Cro-Mag uses the corresponding `onRace*` family. Inspect
`pangea.game.supportedHooks` and [the game matrix](script-game-matrix.md).
Game start/shutdown, save/load, damage, player lifecycle and progression hooks
also exist where declared by the native contract. The editor derives its hook
picker and generated wrappers from that same per-game contract.

Contexts include game and level identity, with event-specific timing, player,
item, object, mode or save-slot fields. Treat contexts and nested snapshots as
read-only. Use `pangea.object.*`, `pangea.player.*`, and explicit result tables
to change gameplay. Player indices are zero-based; Lua arrays such as
`ctx.params` are one-based.

| Callback | Return semantics |
| --- | --- |
| Lifecycle/frame | No result required; issue validated commands |
| `onTerrainItem`, `onSplineItem`, `onMapItem` | `handled` decides whether the script intercepts native spawning; optional `markInUse` controls native item bookkeeping |
| `onPickupCollected` | `handled`, optional `consumePickup`, health/score deltas where supported |
| `onWeaponHit` | `handled`, optional damage/application/destruction and score effects where supported |
| `onTriggerEnter` | `handled`, optional solidity, deletion, player damage/health/score effects |
| `onDamage` | Damage policy result; consult the generated result shape and adapter before overriding combat |
| Notification hooks | Read payload and perform supported commands; do not assume a return value changes native behavior |

Returning `nil` or `{handled=false}` leaves the native fallback available at
interception boundaries. A pickup collision preset is not a complete inventory
transaction, and changing health is not a complete death/combat transaction.

The editor dispatcher invokes game-wide modules, then the active level's
assigned modules in `moduleOrder`. Object sources use separate lifecycle routes.
Item handlers stop at
the first handled result. Pickup and trigger numeric deltas are accumulated;
weapon damage is replaced when supplied, score is accumulated, and optional
policy fields use the latest supplied value before a handled result ends routing.
Damage routing returns the first non-nil policy. Lifecycle notification return
values are discarded. Inspect generated Lua when combining handlers; read
[the editor guide](scripting-editor.md) for assignment scope and source handling.

## Custom objects and lifetime

A game-scoped definition combines an ID, source/export name, tags, a visual,
and collision setup. A placement references that ID with a level and position.
`pangea.spawn.scripted(id, position)` instantiates a configured definition;
it is distinct from `pangea.spawn.nativeResult(id, position, params)`, which
requests a registered native constructor with native dependency requirements.

Editor custom-object modules export a behavior table under the definition's
`exportName`. The generated entry routes object events through `onObjectFrame`
to handlers taking `(self, ctx)`, where `self.handle` is the current handle.
`self` is a wrapper, not persistent instance storage. Use
`pangea.object.state(self.handle)` for mutable per-object Lua state.

| Event | Behavior method | Cleanup/state |
| --- | --- | --- |
| `spawn`, `update` | `onSpawn`, `onUpdate` | Preserve state |
| `triggerEnter/Stay/Exit` | `onTriggerEnter/Stay/Exit` | Preserve state |
| `animationEvent`, `animationComplete` | `onAnimationEvent`, `onAnimationComplete` | Preserve state; native marker support varies |
| `activate`, `streamIn` | `onActivate`, `onStreamIn` | Preserve state |
| `deactivate` | `onDeactivate` | Clean owner resources; clear state; handle remains valid |
| `streamOut` | `onStreamOut` | Clean owner resources; clear state; invalidate handle |
| `checkpointReset` | `onCheckpointReset` | Clean owner resources; preserve state |
| `destroy` | `onDestroy` | Clean owner resources; clear state; invalidate handle |

Handles contain identity and generation. A recycled native slot does not make
an old handle valid. Check `pangea.object.exists` before delayed use. Native
body swaps may return a replacement handle; retain that result instead of the
old body. General deletion rejects native player bodies.

Timers, tasks and event subscriptions created in an object callback carry its
owner. Lifecycle cleanup releases owner-bound work. Unowned work needs explicit
cancellation when its gameplay scope ends. No Lua `__gc` finalizers are exposed.

## Engine services and ownership

`pangea.api.capabilities()` reports game features. Use `player.actions()`,
`player.stateFields()`, `world.categories()`, and presentation sound/effect
catalogs to discover valid domains. An advertised operation may still reject
the actor or current mode. Prefer structured `*Result` mutations and inspect
`ok`, `code`, `reason` and `message` where present.

Object controller ownership and automatic mode rule ownership are independent:
`object.setScriptControlledResult(handle, true)` suppresses eligible native
movement while retaining rendering/animation; `level.setRulesControlled(true)`
suppresses the adapter's covered automatic rules. Neither pauses the engine.
Scripts must implement the suppressed behavior. Rule ownership resets on load.

World ray/sweep queries test registered object boxes, not terrain/fences or
every piece of native geometry. Broadphase capacity is 64 candidates.
`moveKinematic` needs controller ownership and uses at most three sliding
passes; it does not apply native damage, pickups or triggers. Use terrain/tile
sampling and game-specific collision logic where needed. Attachments provide
placement/lifetime relationships, not native carrying or inventory rules.

For native carry/drop/mount/fire/transform/respawn semantics and per-game
restrictions, see [gameplay services](lua-scripting.md#gameplay-services-and-controller-ownership).
For HUD/dialogue/audio/effects, see [presentation](lua-scripting.md#game-presentation).

## Scheduler, persistence and sandbox

Timers use level time: `time.after`, `time.every`, `time.cancel` and
`time.isActive`. Tasks use `task.start`, `task.wait`, `task.cancel` and
`task.isActive`; a task starts immediately and can suspend for a level-time
delay. Script-local events use `events.on/once/off/emit`; emit is synchronous
and supplies a read-only payload. These are distinct from native game hooks.

Use `pangea.random` for the deterministic random stream. `math.random` and
`math.randomseed` are removed. Persistence stores versioned scalar values
(string, number, boolean), not arbitrary Lua tables or a complete world save.
`get(key, version)` returns `nil` for a missing/version-mismatched entry.
Save/load hooks do not imply automatic reconstruction of spawned objects.

The sandbox opens base, package, coroutine, table, string, math and UTF-8
libraries. It blocks `debug`, `dofile`, `io`, `loadfile`, `os`, native library
loading and `__gc`. Package C paths are empty. This is the implemented runtime
boundary, not a claim that arbitrary hostile Lua has been security-audited.

| Resource | Current bound |
| --- | --- |
| Lua allocation | 16 MiB per backend |
| Instruction budget | 1,000,000 load; 100,000 event; 50,000 frame |
| Scheduler | 128 timers; 64 tasks; 128 subscriptions |
| Persistence | 64 entries; 64-byte key storage; 4,096 value bytes; 16,384 total encoded bytes |
| Objects | 2,048 registered; 256 scripted instance states; eight tags per registered object |
| Config | 65,536 bytes; 64 custom definitions; 128 replacements per item surface |
| Custom asset | Editor maximum 16 MiB per file |

These are implementation limits, not recommended workloads. Avoid per-frame
logging and unbounded loops. Instruction limits apply at callback boundaries;
nested protected callbacks share the remaining budget. The frame budget is
not a total performance allowance for every object in an entire game frame.
Five consecutive host-recorded hook failures
disable scripting; successful hooks reset the consecutive failure count.
Failures have typed status codes, tracebacks, adapter diagnostics and bounded
command/lifecycle traces. `pangea.api.diagnostics()` reports runtime counters
and deterministic command-stream information.

Networked simulation scripting is gated off until authority/synchronization
are implemented. Matching package hashes do not enable it. Local split-screen
and network sessions are different modes.

## Verification

From the monorepo root:

```sh
pnpm --dir frontend run check:scripting-contract
cmake -S games/pangea-ports/shared/script -B .tmp/pangea-script-docs -DBUILD_TESTING=ON
cmake --build .tmp/pangea-script-docs -j 4
ctest --test-dir .tmp/pangea-script-docs --output-on-failure
```

The native suite covers shared Lua, presentation, reliability, gameplay,
operations, geometry and sample fixtures for all eight games. It does not
prove every native level/mode or browser flow works. Use the relevant frontend
tests and an actual generated game runtime for changes to packaging, assets,
preview, or adapter behavior. Keep generated contract blocks synchronized
through the existing generators; do not manually rewrite generated metadata.
