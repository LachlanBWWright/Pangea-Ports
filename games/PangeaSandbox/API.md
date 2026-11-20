# Lua engine module, version 1

`local engine = require('engine')` supplements the shared `pangea` API.
This module has its own engine contract alongside the eight stock-game adapters.
The Lua Engine workspace installs API completion and LuaLS declarations. Exported
packages include `types/engine.lua`, shared Pangea types and `.luarc.json`.

Mutations return `{ok: boolean, message: string}` and are permitted in runtime
callbacks, including level hooks. Module evaluation is staged and cannot mutate
the native world. Read-only queries do not require a mutation callback.

| Function | Input and result |
| --- | --- |
| `terrain(config)` | Replace the heightfield and render mesh transactionally. Required fields: `samplesX`, `samplesZ`, `heights`, `sizeX`, `sizeZ`, `chunkSize`, `cellsPerChunk`. Heights are a row-major Lua array, X varying fastest. |
| `density(cells)` | Rebuild render subdivisions; preserve height samples, world dimensions and authoritative height queries. Integer 1..256. |
| `height(x,z)` | World-space height, or `nil` outside the heightfield/for invalid coordinates. |
| `terrainInfo()` | `samplesX`, `samplesZ`, `sizeX`, `sizeZ`, `chunkSize`, `cellsPerChunk`, `chunks`. A fresh snapshot, not mutable native state. |
| `camera(from,to,fov?)` | Backward-compatible primary view. Vectors have finite `x`, `y`, `z`; vertical views choose a stable fallback up vector. Use `view` for roll, clipping and multiple viewports. |
| `key(name)` | Boolean physical-key state using SDL scancode names, e.g. `W`, `Space`, `Left`. Input bindings belong in Lua. Focus loss clears held keys. |
| `bindInput(name,config,player?)` / `input(name,player?)` | Bind/read an independent player action. Player defaults to 1; valid players are 1..4. |
| `title(text)` | Set the native window title; fewer than 256 bytes. |
| `model(path)` | Load static BG3D/3DMF. Successful result adds `id`, `meshes`, and a `groups` array. Each group has a spawn `id`, zero-based `index`, and `min`/`max` bounds. |
| `releaseModel(id)` | Release an unused model's CPU data and GPU cache. Fails while an actor references it. Slot reuse generates a new ID. |
| `asset(id)` | Resolve a scene's authored asset alias to its first nonempty model group ID, or nil. |
| `packageInfo()` | Package ID, version and scene catalog, including controller module names. |
| `sceneInfo()` | Current scene ID, generation, error and pending-transition state. |
| `transition(sceneId)` | Queue a scene change for the simulation boundary. Old scene hooks run before new scene hooks. |
| `pause(boolean)` | Freeze scene time and physics; UI callbacks continue with zero delta. |
| `body(actor,config)` | Configure `mode` (dynamic/static/kinematic), optional positive `halfExtents`, finite `gravity`, named `layer` (solid/sensor), and `collision`. Changes validate before applying. |
| `bodyInfo(actor)` | Grounded, collision, gravity and motion mode, or nil for a stale actor. |
| `color(actor,rgba)` | Set a primitive's 0..1 RGBA channels; alpha also controls model instance opacity. |
| `ui(declaration)` | Replace the UI with `title`, `modal` and up to 64 widgets. Widgets have unique `id`, `type` (text/button/meter), `text`, optional `disabled`/`shortcut`; meters have finite `value` and positive `max`. |
| `uiEvents()` | Drain validated button actions from the current scene generation. |
| `resources(path)` | Inspect an AppleDouble `.rsrc` sidecar. Returns operation result with `types` and `resources` counts. A logical path without `.rsrc` is accepted. |
| `resource(path,type,id)` | Two results: binary Lua string or `nil`, then an operation result. Type is exactly four bytes; ID is a signed 16-bit integer. An empty resource is a successful empty string. |
| `entity(id)` | Look up an authored scene entity by its stable source ID; returns its live generation-checked actor handle or nil. |
| `meshCollider(actor,{enabled})` | Attach or detach a static collision mesh from the actor's imported model group. Uses shared sweep/raycast queries and named collision layers. |
| `material(actor,{tint?,unlit?})` | Change instance material settings without mutating the shared asset. |
| `terrainRendering(config)` / `terrainRenderInfo()` | Configure view/LOD distances and bounded retained mesh cache; query actual rendering/cache statistics. |
| `snapshot(state?)` / `restore(json)` | Capture/restore a versioned checkpoint, with explicit plain controller data and old-to-new actor handle mappings. |
| `saveSnapshot(key,state?)` / `loadSnapshot(key)` | Persist a checkpoint through the package's bounded native/IndexedDB save storage. |

Terrain accepts 2..1025 samples per axis and finite world dimensions in
1..10,000,000 units. Heights are finite and bounded to ±10,000,000. The world
contains at most 512 logical chunks. Streamed rendering uses a bounded mesh
cache rather than constructing the full requested geometry eagerly. Partial edge chunks
retain their real dimensions and share boundary positions, UVs and normals.
Optional `splits` contains one integer per cell: zero selects the top-left to
bottom-right diagonal, one selects the opposite. Sampling and rendering use the
same diagonal. Without `splits`, zero is used. Render tessellation approximates that authoritative surface; coarse
geometry can differ from the queried height between vertices.

Packaged asset paths resolve inside the canonical package root. Standalone
scripts resolve inside the entrypoint directory. An explicitly supplied
`--model` path is an additional permission. Resource sidecars are checked after
resolving the physical sidecar path, including symlinks. Arbitrary filesystem
access is not a scripting capability.

```lua
local p = require('pangea')
local engine = require('engine')

return {onLevelStart = function()
  local model = engine.model('models/props.bg3d')
  assert(model.ok, model.message)
  local group = assert(model.groups[1])
  local spawned = p.spawn.scriptedResult(group.id,
    {x=100,y=40,z=100}, {placement='world'})
  assert(spawned.ok, spawned.message)
end}
```

Group IDs are runtime references (`model:<slot>:<group>@<generation>`), not persistent package
identifiers. Save asset paths and authored group mappings in source data rather
than persisting those IDs between runs. Use returned IDs, including when a file
has sparse/empty groups. Released IDs remain invalid after slot reuse.

Supported lifecycle callbacks are `onGameStart`, `onLevelLoad`, `onLevelStart`,
`onFrame`, `onObjectFrame`, `onLevelUnload` and `onGameShutdown`. Object events
use the shared runtime contract. Visual position offsets affect rendering while
leaving authoritative positions and bounds unchanged. Packaged levels use scene
IDs; standalone examples use `sandbox`. Completion is a Lua gameplay decision
that can persist state and transition to another scene. Checkpoints restore
native world data and explicit controller data, not opaque Lua VM internals.

## Reconstruction mechanisms

These bindings provide reusable mechanisms. Player forms, vehicles, enemies,
weapons, objectives and game-specific world interpretation remain Lua code.
The stock adapters' gameplay constructors are not installed in this host merely
because they appear in the shared scripting documentation.

| Function | Contract |
| --- | --- |
| `worldResources(path)` | Read AppleDouble or bare resource forks into `{type,id,name,attributes,bytes}` records. Unknown resources survive for Lua importers. Raw preservation alone does not interpret terrain, fences, liquids, items or splines. |
| `worldBytes(path)` | Read an exact package-contained file up to 64 MiB into an operation result's binary `bytes` field. `world.pangea` uses this for the original Nanosaur flat format; the other six profiles use resources. |
| `mesh(spec)` / `updateMesh(id,spec)` | Create/atomically replace procedural indexed models. Vertices carry position, normal, color and up to four UV sets; indices are one-based triangles. Replacement is limited to procedural meshes. |
| `meshMaterial(id,index,settings)` / `texture(id,index,path)` | Configure a one-based shared model material or replace its package-contained PNG/JPEG/TGA texture. Blend, depth, culling, UV transform and clamp settings are explicit. Existing `material(actor,settings)` remains per-instance. |
| `meshMaterialInfo(id,index)` | Inspect original/authored material settings and texture dimensions. UV controls include rotation and sphere mapping; alpha cutoff supports texture cutouts before depth writes. |
| `texturePixels(id,index,{width,height,bytes})` / `textureBytes(id,index,bytes)` | Supply decoded RGBA8 or encoded PNG/JPEG/TGA binary data directly. Original texture conversion stays in Lua instead of adding game-specific native decoders. |
| `meshInfo(id)` | Inspect memory, materials and each mesh's vertex/index/group/layer/UV counts. Imported BG3D retains up to four material layers. |
| `meshVertices(id,mesh,start?,count?)` / `meshIndices(...)` | Read bounded one-based pages for Lua mesh interpretation. Defaults read up to 256 remaining entries; maximum explicit pages are 4096 vertices or 12288 indices. |
| `transform(actor,spec)` | Replace local position, Euler XYZ rotation in radians and nonzero scale. Omitted components default to identity, rather than patching the previous transform. |
| `attach(child,parent,spec?)` / `detach(actor)` | Attach to a parent or optional **zero-based** joint. Offsets use the same transform fields. Attached bodies skip independent physics. Detach and parent deletion preserve the affine world transform. |
| `worldMatrix(actor)` | Sixteen column-major world-matrix numbers, or nil for a stale handle. |
| `jointMatrix(actor,joint,time?)` | **One-based** joint index; returns a column-major model-space matrix. Optional clip time samples without advancing playback/events. Failure returns an operation-result table. |
| `animationEvents(actor)` | Drain bounded imported/authored animation events; array includes `dropped`. Events expose time, numeric type/value and semantic kind. Timeline controls execute natively; Lua handles sound/flag gameplay reactions. |
| `view(id,patch)` | Configure view 1..4: position/target/up, FOV, near/far, orthographic/orthoHeight, normalized top-left viewport and enabled. Up supports camera roll. |
| `environment(patch)` | Configure clear/ambient/diffuse/fog RGBA, light direction, lighting/fog switches and fog distances. |
| `worldToScreen(view,point)` / `screenRay(view,x,y)` | Project/unproject **framebuffer pixel** coordinates. Pointer input is in logical-window coordinates; high-DPI callers must account for that distinction. |
| `inputDevices()` / `inputPlayer(player,options)` | Enumerate SDL gamepad IDs; assign a keyboard and exclusive gamepad per player. Gamepad zero unassigns. |
| `pointer(player?)` / `pointerMode(relative)` | Logical-window position, deltas, wheel and button masks/edges; request relative SDL mouse mode. Buttons left/middle/right are 1/2/4. Relative mode requires a graphical window. |
| `collisionLayer(name,bit)` | Name a category bit 2..15. Existing solid/sensor occupy bits zero/one. |
| `contacts()` | Drain bounded enter/stay/exit contacts plus dropped count. Events identify actors, sensor status and a normal pointing from b toward a; b ID zero denotes terrain. Physics contacts become available in the next callback. |
| `sweepSphere(center,radius,delta,options?)` / `overlapSphere(center,radius,options?)` | Exact sphere queries against canonical terrain, actor boxes and transformed triangles. Options accept a named `mask` and live `ignore` handle. Hit position is the closest obstacle point; normal points toward the sphere. No hit returns nil; invalid/stale/budget failure returns nil and a message. |
| `sweepCapsule(a,b,radius,delta,options?)` / `overlapCapsule(a,b,radius,options?)` | Segment/triangle capsule narrowphase; endpoints keep their orientation during translation. Queries reject uncertainty at the 32768 candidate-triangle budget instead of reporting a false clear path. |
| `listener(slot,position,forward,up,enabled?)` | Configure one of four positional-audio listeners. Disabling allows nil vectors. |
| `spatialSound(voice,position,min,max)` / `soundRate(voice,rate)` | Set spatial attenuation and pitch/playback rate, 0.125..8. The strongest listener supplies the mix, avoiding duplicated gain. |
| `music(path,volume?,loop?)` | Stream MP3 using the same voice controls as decoded WAV/AIFF/AIFC/MP3 sounds. |
| `image(path,alphaPath?)` / `releaseImage(id)` | Load/release bounded presentation images, optionally combining a grayscale alpha image. |
| `font(spec)` / `releaseFont(id)` / `measureText(id,text,wrapWidth?)` | Define bitmap fonts with Unicode codepoints, glyph metrics and kerning; query matching layout measurements. |
| `presentation(spec)` | Replace a bounded layered declaration of sprites, UTF-8 bitmap text, rectangles and world billboards. Includes reference resolution, fit/stretch, per-view placement, blend/depth, anchors/pivots and UV rectangles. This is separate from interactive `ui`. |
| `limits(config)` / `limitsInfo()` | Configure actor/model/CPU-model budgets and query ceilings. Shrinking rejects live resources outside the new limits. |
| `activation(center,{radius,hysteresis?,tag?})` | Enable/disable actors by spherical distance and return activated/deactivated handles. Handles remain valid; Lua owns higher-level item streaming and effects. |

`body` additionally accepts category masks, sensor behavior, vector gravity,
ground-up, restitution, friction and ground threshold. `bodyInfo` reports the
mask/category, sensor state and supporting actor. Custom animation clips accept
ordered `events = {{time=seconds,type=0,value=0}, ...}` with legacy type 0..8.
The exported `types/engine.lua` documents complete declaration field names.

The shipped Lua `world.pangea` importer supports the seven original 3D world
profiles, retaining original resource records alongside decoded representations.
`require('font_atlas').parse(metrics,kerning?,options?)` decodes original glyph
and UTF-8 kerning metrics; `font_atlas.load({id,metrics,image,alpha?,kerning?,
monospacedNumbers?})` loads those files through the generic image/font bindings.
These importers are Lua modules, not per-game native constructors.

## Reconstruction acceptance

One compiled host must run each 3D game's package without original player/enemy
objects linked into C or new game-specific native branches. Faithful offline
conversion is allowed; conversion must preserve gameplay-relevant semantics.
See [AUDIT.md](AUDIT.md) for the distinction between mechanism tests and actual
original-game reconstruction coverage.

## Runtime modules

The following linked contracts specify parameter bounds, ownership, failure
behavior and examples:

- [Animation](ANIMATION.md): `skeleton`, `defineAnimation`, `playAnimation`,
  `stopAnimation`, `animationInfo`; legacy rigid skinning and authored rigs.
- [Audio](Audio.md): `sound`, `tone`, `playSound`, `soundVolume`, `soundPlaying`,
  `stopSound`, `releaseSound`; generation-safe assets and playback voices.
- [Effects](EFFECTS.md): `emitter`, `burst`, `stopEmitter`, `emitterInfo` and
  `material`; deterministic fixed pools and instance appearance.
- [Input](Input.md): `bindInput` and `input`; keyboard/gamepad mappings, deadzones,
  simulation-tick edges and clearing captured input.
- [Mesh collision](MESH_COLLISION.md): static transformed triangle geometry,
  sweep/raycast integration, ownership and triangle budgets.
- [Terrain rendering](TERRAIN_RENDERING.md): visibility, LOD, cache eviction,
  seam treatment and collision independence.
- [Snapshots](SNAPSHOTS.md): validated checkpoints, plain controller data,
  persistent storage and explicit handle remapping.

## Package format

`package.json` contains `version: 1`, `id`, `name`, `entry`, `tickRate` (1..240),
`initialScene`, and 1..32 scene entries (`id`, `name`, `file`, `controller`). The
controller is a dotted Lua module name. The sample entry dispatches lifecycle
callbacks to those controller modules; it is ordinary editable Lua.

Optional `limits` sets initial actor/model/model-byte budgets. Optional
`scriptBudgets` configures the package VM: `memoryBytes` 1..512 MiB,
`loadInstructions`/`eventInstructions` 1000..500 million, `frameInstructions`
1000..5 million and `aggregateFrameInstructions` 1000..50 million (at least the
per-callback frame budget). Defaults remain 16 MiB, 1 million load, 100000 event,
50000 frame and 1 million aggregate-frame instructions. Large original-world
importers can explicitly request loading memory/instructions without relaxing
steady-state frame limits. The runtime capability query reports active limits.

Scene JSON contains `version: 1`, `terrain` with the fields above, optional
`colliders` (`min`, `max`, numeric layer bitmask), and optional `assets` (`id`,
`file`). IDs are unique; paths remain inside the package. The editor exposes
named collision-layer controls and generates JSON schemas on export.
Optional `entities` declare up to 128 source-named actors with model alias or box
primitive, transform, color and semantic body configuration. They exist before
the scene's Lua level callbacks; `entity(id)` resolves their live handle.

Scene geometry/assets and staged source are validated before replacing the live
world. Validation failures retain the previous scene. A failure in a new scene's
startup callback occurs after publication: it pauses that scene and reports the
error. Reload a corrected package or explicitly restore a matching checkpoint
to recover. Failed lifecycle callbacks are consumed once because the shared
runtime has already invalidated their registrations; the failed scene stays
paused and a fresh transition/reload can recover. Arbitrary Lua side effects
cannot be rolled back as a complete VM snapshot.
