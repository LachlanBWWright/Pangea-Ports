# Checkpoints and lifecycle recovery

`engine.snapshot(controllerState)` captures a version-1 JSON checkpoint string.
`engine.restore(json)` validates and restores it. `engine.saveSnapshot(key, state)`
and `engine.loadSnapshot(key)` use the package's native/IDBFS save directory.
All four operations require a running Lua callback. Keys contain 1–40 ASCII
letters, numbers, dots, underscores or hyphens. Use a separate key namespace
from `pangea.persistence`, whose scalar values use a different storage encoding.

Each checkpoint has a 1 MiB JSON budget. The package save directory has a
combined 1 MiB budget. Storage splits large checkpoints into 60,000-byte
chunks and commits a generation manifest only after every chunk is written.
Loads verify chunk lengths and an integrity checksum. The previous generation
remains available until commit, so a replacement needs enough free space for
both versions. A budget or write failure preserves the previous checkpoint;
interrupted staging and retired generations are cleaned on subsequent saves.
The `ck.` storage namespace belongs to this checkpoint system.

This is a bounded gameplay checkpoint format, not an unlimited asset archive.
Large terrain heightfields or procedural rigs can exceed the budget; scripts
should save compact gameplay records when a world does.

The checkpoint records the package and scene IDs, terrain samples and density,
camera, simulation clock, pause state, actor transforms, body properties,
health, color, lighting mode, authored entity IDs and attached animation rigs,
bindings and playback/blend state. Model references use package-relative
source paths and group numbers rather than transient model slot IDs.
Resource-backed skeletons similarly reference their package-relative source
and retain exact playback and blend state; procedural rigs carry their full
definition. Restoring first stages the terrain and all required model and
skeleton data.
Malformed JSON, mismatched package/scene IDs, unavailable assets, invalid
body data and memory budgets fail before replacing the live world.

Controller state accepts plain JSON-like data: finite numbers, strings,
booleans, dense arrays and tables with string keys. The maximum depth is 16,
with 4,096 visited nodes, string values up to 8,192 bytes and keys up to 128
bytes. Functions, userdata, metatables and cyclic structures are rejected.
An empty table is represented as a JSON object. Shared table identity is not
preserved. A checkpoint does not serialize the Lua VM, closures, coroutine
stacks, scheduler jobs or object-state tables. Put authoritative gameplay
records in the supplied controller state and reconstruct those services in
the controller after loading. Audio voices, particle emitters and modal UI
are transient; the controller declares or restarts them after loading.

Restored actors receive fresh generation-checked handles. Successful restore
and load results contain `controllerState`, an ordered `handles` array and
`handleMap`, indexed by the previous `id:generation` pair. References inside
controller state deliberately remain ordinary data until the script remaps
them. Old handles remain invalid.

```lua
local engine = require('engine')
local player, score

local function save()
  local result = engine.saveSnapshot('checkpoint.slot1', {
    player = player,
    score = score,
  })
  return result.ok, result.message
end

local function load()
  local result = engine.loadSnapshot('checkpoint.slot1')
  if not result.ok then return false, result.message end
  local previous = result.controllerState.player
  player = result.handleMap[previous.id .. ':' .. previous.generation]
  score = result.controllerState.score
  return true
end
```

Scene/package validation errors retain the existing world. Lua errors during
game start, level load/start, update or teardown pause the session and retain
a diagnostic for the host. Teardown hooks run at most once for each lifecycle:
the shared scripting runtime destroys registrations even when unload throws,
so retrying that callback against apparently live actors is unsafe. The host
clears native actors, consumes the failed lifecycle and permits an explicit
fresh transition or package reload. Callback side effects and arbitrary VM
state cannot be rolled back. A new controller that fails after publication
stays paused until it is corrected and reloaded.
