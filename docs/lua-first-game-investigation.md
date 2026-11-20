# Lua-first ninth game: preliminary investigation

Status: investigation only. No ninth executable or game target has been added.
Selected engine base: Nanosaur 2, following the user's direction.

## Recommended direction

Create a standalone target, provisionally `games/PangeaSandbox/`, with its own
main loop. Reuse selected Pangea engine services and `shared/script/`; let Lua
define gameplay rather than retaining an existing game's player/enemy logic.

The repository does not yet have a general engine library. Most engine code is
inside individual games, and Nanosaur 2's CMake builds its source tree into one
executable. Extracting a reusable host is therefore substantive work.

Use Nanosaur 2 as the starting point for the 3D host:

- `games/Nanosaur2-Android/Source/3D/`: OpenGL, BG3D and MetaObjects.
- `Source/System/Objects.c`, `Objects2.c`, `Collision.c`, `Input.c`, `File.c`: object lifecycle,
  collision, device input and resource loading.
- `Source/Terrain/` and `Source/Skeleton/`: streaming terrain and animation.
- Audio/effects services and the existing platform/build setup.

C should own rendering, decoding, collision, animation, input devices, platform
lifecycle and bounded script execution. Lua should own controllers, enemies,
weapons, spawning, camera behavior, level rules, progression and UI state.
Startup must not depend on Nanosaur 2's flight controller, enemy constructors or
stock Data directory.

The extraction boundary is especially important in `Source/System/Main.c`:
level startup currently loads game art, initializes enemies, creates the native
player and initializes terrain cameras. Replace that orchestration with a game
package and Lua lifecycle. Retain camera projection/view and split-screen
services, but separate them from the flight-following and wormhole behavior in
`Source/3D/Camera.c`. Egg objectives, weapon rules and native menus belong to a
Lua-authored example package rather than mandatory engine startup.

`PangeaScriptGameInfo` already separates runtime services from adapters, but some
interfaces assume existing games: native player slots, weapon IDs and predefined
player operations. A Lua-first host needs generic actor/controller, camera and
input-action interfaces rather than fake Nanosaur players.

## Shared services and flexibility

Nanosaur 2 provides the initial implementation, while common concepts across
the games define the public interfaces. Identify equivalent rendering, resource,
object, terrain, collision, animation, input and audio services in the other
ports before extracting each boundary. Preserve useful differences through
capabilities and data rather than assuming every game uses flight, BG3D assets,
a fixed player count or the same terrain layout.

Use focused engine modules with explicit ownership and dependencies. Keep file
decoders, world data, rendering, spatial queries and Lua bindings separate so
changing an importer or terrain renderer does not change gameplay scripts.
Extract proven services incrementally; do not require migrating the eight
existing games to a new engine as a prerequisite for the ninth target.

Versioned game/level manifests should configure assets, terrain, input actions,
collision categories, camera/viewports and script entrypoints. Validate these at
load time and report unsupported capabilities. Lua chooses behavior through
generic handles and named actions, with world-space units independent of file
indices or render resolution. Host memory, execution and GPU budgets remain
explicit bounded limits. Configuration changes that require rebuilding terrain
should be explicit reload/rebuild operations, not arbitrary per-frame globals.

## Configurable terrain geometry

Terrain density is an architectural requirement for the new host. In the current
Nanosaur 2 implementation, `Source/Headers/terrain.h` fixes supertiles at 8 by 8
cells: 81 vertices and 128 triangles. `Source/Terrain/Terrain.c` uses fixed work
grids, byte-sized triangle lookup indices and counts derived from that constant.
`Source/System/File.c` also assumes terrain dimensions are multiples of the
supertile size. Changing one constant would affect geometry, texture layout,
streaming and item zones together, and sufficiently large grids would overflow
the byte lookup indices.

Separate these settings in the new terrain model:

- World extent and units: physical size, independent of mesh density.
- Heightfield samples: authored elevation detail and sample spacing.
- Render subdivisions: geometry generated from those samples within each chunk.
- Chunk world size and streaming radius: loading/culling granularity.
- Texture resolution and mapping: surface detail, independent of subdivisions.
- Collision sampling: authoritative surface queried by movement and scripts.

For example, the same world-space chunk can render with 8, 16 or 32 cells per
side while retaining its world extent, UV coverage and item placements. Higher
render density alone interpolates existing data; extra sculpted detail requires
additional authored height samples. Expose meaningful settings such as sample
spacing and cells per chunk in the editor, with estimated vertex/triangle counts
and memory costs. Keep derived counts out of ordinary authoring controls.

Use validated dynamic buffers and suitable index types instead of fixed work
arrays. Check allocation arithmetic and per-chunk/total budgets before creating
meshes. Generate matching boundaries and normals between chunks; if distance
LOD is introduced later, include crack-free transitions. Rendering quality may
change tessellation, but must not change collision heights, object placement or
gameplay outcomes. Derive collision queries from the authoritative heightfield
with a documented interpolation/triangle convention.

Legacy terrain importers should retain original world scale, triangle splits,
textures, water, fences and item coordinates in a compatibility representation.
Normalize that into the new terrain services without treating legacy supertiles
as the only valid chunk structure. A heightfield does not describe caves or
overhangs: retain a separate mesh-surface/collision path for those shapes.

Acceptance tests should render at multiple densities and verify unchanged world
bounds, texture mapping, height queries and placements; test chunk seams,
non-multiple terrain dimensions, boundary collisions, budget failures and
equivalent native/WASM behavior. Configurable density belongs in the first
terrain prototype, before gameplay starts depending on fixed mesh indices.

## Asset compatibility

The existing model format is **BG3D**; the requested “bd3d” is interpreted as that.

Resource forks are containers, not one asset schema. Reuse Pomme resource APIs
without changing Pomme; explicitly support selected terrain/skeleton resource
schemas and distinguish these from generic resource access.

Nanosaur 2's `Source/3D/bg3d.c` imports into OpenGL-backed MetaObjects. Bugdom's
`src/QD3D/3DMF.c` uses Pomme's 3DMF parser and QD3D/TriMesh representation.
Nanosaur 2 disables QD3D in its Pomme build; Bugdom enables it. Supporting both requires
a real conversion boundary, not just registering another extension.

Decode both formats into one owned mesh/material representation, retaining
groups, UVs, vertex colors, transparency and bounds. Convert 3DMF into the chosen
renderer instead of maintaining two renderers. Establish static-mesh imports
first, followed by a normalized skeleton/animation representation.

Reuse the recoverable import boundaries in Nanosaur 2's
`Source/Scripting/ScriptBG3DBridge.c` and Bugdom's
`src/Scripting/Script3DMFBridge.cpp`. Older engine loaders can terminate on bad
assets; the new host needs typed decode failures and cleanup.

## Lua UI and React

Existing `shared/script/pangea_presentation.h` provides bounded messages,
objectives and dialogue, not arbitrary interactive widgets.

Introduce a bounded declarative UI tree owned by Lua: panels, text, images,
buttons, lists and progress controls. Renderers return named actions and
validated payloads. Include ownership/generation checks, node/depth/text limits,
focus, gamepad navigation, pointer capture, modals and viewport targeting.

Two renderers can share the protocol:

- React DOM overlay over a WASM canvas, in browser or Electron.
- Native SDL/OpenGL renderer for standalone builds, initially with fewer widgets.

React cannot directly overlay the existing separate native SDL game window.
That requires an embedded webview/compositor or running this target as WASM
inside Electron. Recommend WASM plus React for the first editor-integrated UI,
with an explicit native renderer path. Keep gameplay in Lua; batch UI snapshots
or diffs and validated actions across the JS/WASM boundary.

## Prototype sequence

1. Boot an empty world with an explicit Lua entrypoint and a small original test
   asset pack; load resource forks and static BG3D/3DMF models. Establish the
   separated terrain data/render/query interfaces and demonstrate multiple mesh
   densities over the same world-space terrain.
2. Let Lua create/control an actor, configure camera/input, use generic collision,
   transition levels and restore checkpoints.
3. Run two different Lua-defined controllers/game loops on the same executable
   to demonstrate that gameplay has been separated.
4. Add the UI tree, React renderer and basic native renderer, including menus and
   controller navigation.
5. Extend skeleton parity, streaming, effects/audio, package validation, editor
   discovery and distribution.

Tests should use actual native/WASM imports, malformed-file recovery, reload
ownership, deterministic UI actions and complete Lua-authored gameplay loops.

## Integration and decisions

Build/staging registration lives in `scripts/ports.py`. Desktop game IDs and
installation assumptions live in `packages/desktop-contracts` in the editor
repository. The editor's scripting capability catalog, asset validation and
per-game level schemas also require explicit support.

Before implementation, settle the name, primary desktop runtime, initial level
format (Nanosaur 2 terrain or a versioned neutral format), static versus animated
3DMF scope, and generic actor/component model. UI widgets should have a defined
scope; arbitrary HTML is a separate capability. Record copied source and asset
provenance and preserve the applicable license notices.
