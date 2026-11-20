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
Building copies Lua source into `dist/modules/` and builds the dispatcher; it
does not emit Lua bytecode. Before accepting the bundle, an isolated Lua 5.4
WASM validator parses every module and evaluates module initialization under
memory, instruction and worker-time limits. It resolves bundled `require`
calls and checks the required behavior exports. It does not execute callbacks,
type-check Lua, or establish native asset/actor compatibility. LuaLS, package
validation and execution in the game provide different checks.

Reload stages a replacement backend and guards native mutations during module
evaluation. Keep spawning, native writes, presentation and persistence writes
inside callbacks rather than top-level module code. Public startup loading uses
the same guard. A failed staged reload retains the running Lua state, objects,
scheduled work and presentation. Failed candidates report diagnostic errors
without counting toward the consecutive gameplay-hook failure limit.

Level configuration and its referenced Lua are committed together. Missing,
invalid or budget-exhausting candidate scripts preserve the previous settings,
remaps, definitions, registered handles, object state and scheduler. Read-only
module evaluation sees the candidate level settings and definitions; old-object
destroy callbacks still see the committed old configuration. Status reports the
actual committed configuration and running bundle path, and successful bundle
replacement resets the hook-call counter before further dispatch.

The runtime error counter excludes missing files, preserving optional startup
script behavior. A missing configured candidate still returns failure and sets
the current error message; the counter is not a complete reload history.

Reloading level configuration preserves ordinary native bodies and their handle
generations. It clears Lua object state, timers, subscriptions, attachments and
script controller ownership, and removes objects created through script spawn
operations. Native world state such as health, position and active state remains
in place. This differs from unloading a level, which invalidates all registered
handles. Destroy callbacks may remove other objects; cleanup skips handles that
those callbacks have already invalidated.

Successful direct Lua reloads apply the same retirement cleanup, including
inactive script-created bodies. During committed runtime retirement, native
and scripted spawn requests return `incompatible-item`; other cleanup commands
remain available. This prevents destroy callbacks or global listeners from
leaving new bodies behind. Rejected candidates never enter retirement.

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
| `checkpointReset` | `onCheckpointReset` | Restore checkpoint state and clean prior owner resources before callback; callback may restart work |
| `destroy` | `onDestroy` | Clean owner resources; clear state; invalidate handle |

Deleted triggers receive no later contact events. When only the counterpart is
deleted, a surviving trigger receives one `triggerExit` with `ctx.other == nil`.
Reusing the counterpart's native slot does not expose the replacement through
the old contact.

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

World ray/sweep queries test registered object boxes and supported native
terrain/fence triangles. `terrain` and `fence` select static surfaces;
`world`/`solid` combine them with solid objects. Other categories select object
boxes. The object broadphase covers the 2048-entry registry; `overlapBox`'s Lua
result list remains limited to 64 handles. Static traversal has a 131072-triangle
budget and adapter cell limits. Queries return a second structured status:
`local hit, status = pangea.world.raycast(...)`. A completed query with no hit
returns `nil` and `status.ok == true`; failures return `nil` with `ok == false`.
Reasons distinguish `bad-argument`, `incompatible-item` (unavailable geometry),
`budget-exceeded` (triangle/result limits) and `runtime-error` (incomplete native
traversal, including adapter cell limits). Failed queries discard partial hits.
`overlapBox` similarly returns a status and rejects more than 64 matches instead
of silently truncating. Query failures are recoverable results, not hook errors.
`moveKinematic` needs controller ownership and uses at most three sliding
passes; it does not apply native damage, pickups or triggers. Use terrain/tile
sampling and game-specific collision logic where needed. These queries expose
geometry rather than a complete native physics solver. Attachments provide
placement/lifetime relationships, not native carrying or inventory rules.

## Live inspection

The monitor separates Lua instruction usage from elapsed time inside native
spawning, overlap, geometry, terrain and tile operations. Current and previous
native frame reports include call counts, elapsed milliseconds, maximum call
time, calls at or above 2 ms, and the slowest call's Lua source and object when
available. Timings use a monotonic clock. Adapter times include nested work,
so overlapping calls must not be interpreted as exclusive CPU or frame time.
The slow-call threshold is diagnostic; it does not interrupt mutations or
change gameplay according to machine speed. Existing geometry traversal
budgets still apply.

The monitor also retains 60 observed frames, including the current partial
frame, and aggregates native calls by Lua source and full object handle.
History resets on level changes, backwards frame counters and runtime reset.
The displayed average divides elapsed time by observed frames. Attribution
stores 32 caller identities per frame and 64 across the window; overflow stays
in the totals and is reported as unattributed work. Source paths too long to
identify safely are also reported as unattributed rather than merged by a
shortened name. These diagnostic bounds do not limit script execution.

`PangeaNativeCostTests` checks accounting with an injected clock and exercises
100 queries over 4,096 real shared triangles. Its timing output is a local
measurement, not a cross-device performance guarantee or a fixed test limit.

The preview monitor and Electron test console show bounded, read-only runtime
snapshots: instance state, controller ownership, child ownership, position,
active state, memory usage, scheduler counts/limits, instruction budgets and
runtime failures. The summary snapshot prioritizes scripted objects; the object
browser uses separate pages so every registered object is reachable. Use Next
and Previous, filter to scripted objects, or find an exact `id:generation`
handle. Page size is bounded by both object count and serialized bytes; it is
not a limit on the number of objects that can be inspected. A stale generation
reports an error instead of selecting a replacement object. Each state preview includes up to 32 string
keys and 256 characters per scalar value. That summary remains available to
older clients; the state browser expands nested tables through separate
read-only queries with typed string/numeric paths. Tables are paginated,
ancestor cycles are marked, and paths stop at depth 16. Unsupported keys,
shortened values and unavailable paths have explicit feedback. Refresh reads
current state without evaluating Lua expressions or invoking metamethods.
Snapshots do not invoke Lua formatting metamethods or evaluate expressions.

The last failure distinguishes a rejected command, callback exception and
instruction-budget exhaustion, with the callback's source/definition location
and object identity when available. Exception tracebacks provide the Lua call
stack. Command rejection and callback failure counts are
separate. Current and previous frame summaries show the instruction allowance,
consumption attributed to callbacks and objects, and any unattributed work.
These are instruction-budget accounting figures, not wall-clock profiling.
Attribution is bounded; the inspector reports truncated entries. Older game
binaries can still supply the original snapshot fields, but need rebuilding
for this diagnostic detail.

Use **Open Lua source** beside a diagnostic to follow an exact runtime-module to
editable-source mapping. The browser opens its Lua editor; desktop projects open
the saved file in the configured external editor. Line navigation is omitted
when the current draft differs from the generated module. Generated dispatcher
locations without an editable mapping remain unavailable.

**Select placement on map** requires an exact live handle/generation and the
authored placement's level and definition. Generated placement spawns reserve
`__pangeaPlacementId` and `__pangeaPlacementLevel` in object state for this
provenance; leave those keys unchanged. Dynamically spawned/native objects,
missing placements and another level do
not acquire a guessed map selection. Selecting a placement exits the browser
preview and opens its Items inspector.

`PangeaScript_GetStatusInspectorJSON` supplies versioned JSON to WASM clients.
`PangeaScript_GetObjectInspectorPageJSON(offset, limit, scriptedOnly)` supplies
bounded object pages with `nextOffset`, total count and errors. Limits from 1
to 64 are accepted; use the returned offset because dense state can shorten a
page. `PangeaScript_GetObjectInspectorJSON(id, generation)` reads one live
object, including its owned timers, tasks and event subscriptions. Resource
details show due times, repeat intervals, task status, event names and available
Lua source/callback locations. The selected object is queried separately, so
ordinary object pages do not scan every object's resources. Lists include every
owned resource within the existing runtime capacities, with explicit totals and
truncation metadata; inspection does not impose a new resource limit. Owner
matching uses both ID and generation. Disabling or deleting an object releases
its work, and a replacement generation cannot inherit the previous list.
Object membership can change while browsing; exact handles distinguish
replacement generations.
Electron test launches enable native snapshots with `PANGEA_SCRIPT_INSPECTOR=1`;
the native host emits `[PangeaInspector]` records every 30 frames, and the
desktop host validates and separates those records from console output. Stock
play launches do not enable this stream. Rebuild older game binaries to inspect
them. Desktop test launches also supply an isolated
`PANGEA_SCRIPT_INSPECTOR_REQUEST` file path for page and handle requests; tagged
responses travel through the existing inspector stream. Queries time out with
an actionable error on older native binaries. This transport is enabled for
test launches, not stock play. The overview's timer/task/subscription figures
remain runtime totals; the selected object's resource panel is owner-specific.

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
| Instruction budget | 1,000,000 load; 100,000 event callback; 50,000 frame/object callback; 1,000,000 aggregate per engine frame |
| Scheduler | 128 timers; 64 tasks; 128 subscriptions |
| Persistence | 64 entries; 64-byte key storage; 4,096 value bytes; 16,384 total encoded bytes |
| Objects | 2,048 registered; 256 scripted instance states; eight tags per registered object |
| Config | 65,536 bytes; 64 custom definitions; 128 replacements per item surface |
| Custom asset | Editor maximum 16 MiB per file |

These are implementation limits, not recommended workloads. Avoid per-frame
logging and unbounded loops. Instruction limits apply at callback boundaries;
nested protected callbacks share the remaining callback budget. Once the native
frame hook begins, all callbacks, timers, coroutine resumes and object hooks
also share one aggregate instruction allowance. Only a new native level/frame
identity replenishes it; repeated frame dispatch and script reload do not.
Successful reloads retain the final allowance and frame diagnostics after the
old objects' destroy callbacks run, so retirement work counts against the same
frame as the replacement callbacks.
Each callback boundary reserves a 100-instruction quantum so short callbacks
cannot bypass the aggregate bound. Exhaustion rejects further callbacks until
the next frame, reports `budget-exceeded`, and does not increment the consecutive
failure streak. `pangea.api.capabilities().aggregateFrameInstructionBudget`
reports the allowance. This instruction bound does not limit time spent inside
individual native commands.
Instruction quota errors escape Lua `pcall`, `xpcall`, and coroutine resume
boundaries; ordinary errors and protected-call yields retain their Lua behavior.
Yielded task threads retain their instruction hook, including when resumed
directly through `coroutine.resume`. Cancelling a running task makes it inactive
immediately but reserves its scheduler slot until that execution unwinds.
Timer cleanup also follows timer identity: an error in a callback that cancels
itself cannot cancel a replacement scheduled into the same slot. An uncancelled
repeating timer stops after its callback fails; a one-shot timer is detached
before its callback runs.

Five consecutive failed Lua callbacks disable scripting. A callback that runs
successfully resets this streak; an absent optional hook does not. Recoverable
command rejections report their status and diagnostics without incrementing or
resetting the callback failure streak. Handling a rejected operation in Lua
therefore does not disable scripting, and a command issued between failed
callbacks does not conceal those failures. Staged load/configuration failures
remain diagnostic-only and preserve the running backend.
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
