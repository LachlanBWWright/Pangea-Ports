# Pangea Engine

Reusable Lua-first engine target with a standalone SDL/OpenGL executable, WebAssembly
host and editor package workspace. It reuses Nanosaur 2's camera math,
profiling and WebGL compatibility layer, plus common Pomme and scripting
services, without linking its player, enemy, weapon or objective logic.
The reconstruction target is one compiled engine running the seven 3D Pangea
games through scripts and assets. Mighty Mike's 2D runtime is outside that target.
The directory and executable retain `PangeaSandbox` for build compatibility;
optional sample packages do not define the engine's identity.
It is registered in `scripts/ports.py`. The editor exposes **Lua Engine** when
the separate, default-off **Lua Engine level editor** feature flag is enabled;
it uses its own package format rather
than pretending to be a stock game's level format.

## Current implementation

- Shared `PangeaScript` sandbox, instruction budgets, handles and object APIs.
  Optional native module installation supports `require('engine')`; native
  mutations are rejected during staged script evaluation.
- Ordered game/level start and shutdown hooks, object callbacks, disabled
  actors, owned-child cleanup and generation-safe actor reuse. Simulation uses
  a fixed timestep, independently of rendering; `--tick-rate` selects 1..240 Hz.
- Shared `PangeaEngine` terrain and normalized mesh/material services. Height
  samples, world extent, chunk size and render subdivisions are separate data.
  Changing density does not change authoritative height queries or placements.
- Nanosaur 2 camera math, profiling and WebGL fixed-function compatibility layer.
  Pomme supplies existing 3DMF and resource-fork decoding; no Pomme edits.
- Textured BG3D and 3DMF imports, vertex colors and group metadata.
  All nonempty model groups can be selected, with cached group bounds and the
  up to four material layers. Texture wrap/clamp settings survive normalization.
- Resource-fork enumeration and binary payload access by four-byte type and ID.
- Version-1 JSON packages and scene catalogs, package-root module loading,
  staged script replacement, queued scene transitions and scene generations.
- Dynamic/kinematic/static boxes, named collision layers, terrain triangle
  sweeps, sliding, grounded state and gravity. Imported groups can act as
  transformed static triangle colliders. Gameplay decisions stay in Lua.
- Neutral Foundation package for module exploration, plus optional Workshop
  gameplay and ground/orbit fixtures. Gameplay examples remain ordinary editable
  Lua and are not linked into the engine.
- Bounded Lua UI declarations rendered as native widgets or accessible browser
  DOM, with action generation checks, keyboard focus, scrolling and gamepad
  navigation. The editor uses React for package/source/scene editing and embeds
  the same WASM game, including the actual Lua menus.
- Explicit model release, generation-checked model IDs and GPU cache cleanup;
  live instances prevent releasing an asset they still use.
- Native per-package saves and browser IndexedDB persistence, with size limits
  and atomic file replacement. `--user-data` isolates development saves.
- Per-actor skeletal animation from legacy resource forks or authored Lua rigs,
  independent clips, interpolation, crossfading and bounded CPU skinning.
- WAV assets and procedural tones, concurrent voices, loops, volume and pause,
  with generation-safe handles and scene cleanup.
- Named keyboard/gamepad action bindings, analog deadzones and simulation-tick
  press/release edges, with focus and modal input capture.
- Deterministic bounded particle emitters, lifetime fading, owner tracking and
  translucent rendering; per-instance tint and unlit materials.
- Visible terrain chunk streaming, distance LOD, seam skirts and an LRU cache
  bounded by CPU/GPU mesh memory, independent of collision sample density.
- Portable scene checkpoints with explicit plain Lua controller data and handle
  remapping. No opaque Lua VM serialization is required.

Terrain chunks use 32-bit indices and dynamic buffers. Limits are 1025 samples
per axis, 256 cells per chunk and 512 logical chunks. Streamed render meshes use
an adjustable cache up to 64 MiB; the canonical collision grid stays resident.
Each model has a 64 MiB budget; default capacities are 256 actors, 16 models and
128 MiB of model data. Manifest/runtime budgets can increase these to 2048
actors, 128 models and 1 GiB, excluding temporary decoder buffers and GPU copies. Texture
dimensions are bounded to 4096 per axis. Failed imports
and terrain rebuilds retain the previous valid data. Packaged Lua file access
stays inside the canonical package root, including resource sidecars. Standalone
scripts use their entrypoint directory plus an explicitly supplied `--model` asset.

Packages may set separate `scriptBudgets` for import memory/instructions and
steady-state callbacks. Large original-world importers opt into higher loading
budgets while preserving bounded frame execution. Lua modules shipped in
`Data/Modules`, including `world.pangea` and `font_atlas`, are available as
fallback imports without copying them into every authored package. Package
modules remain first in the search order.

## Native development

From the pangea-ports root, with SDL3 and an OpenGL development package installed:

```sh
cmake -S games/PangeaSandbox -B build-sandbox -DCMAKE_BUILD_TYPE=Debug
cmake --build build-sandbox -j 4
./build-sandbox/PangeaSandbox # neutral Foundation package
./build-sandbox/PangeaSandbox --headless --frames 120
./build-sandbox/PangeaSandbox --headless --frames 1000 --tick-rate 120
./build-sandbox/PangeaSandbox --script games/PangeaSandbox/Data/Scripts/orbit.lua
./build-sandbox/PangeaSandbox --model /absolute/path/to/global.bg3d
./build-sandbox/PangeaSandbox --inspect /absolute/path/to/EarthFarm.ter.rsrc
./build-sandbox/PangeaSandbox --package games/PangeaSandbox/Data/Packages/Workshop/package.json
ctest --test-dir build-sandbox -R 'PangeaEngine|PangeaSandbox' --output-on-failure
```

Set `SDL3_DIR` to the SDL3 CMake package directory if it is not installed in a
standard location. Optional `PANGEA_SANDBOX_TEST_DATA_ROOT` points to the editor's
`frontend/public` directory to enable real BG3D, 3DMF and resource payload tests.

## WASM development

Activate Emscripten and provide an SDL3 package built with that same toolchain:

```sh
emcmake cmake -S games/PangeaSandbox -B build-sandbox-wasm \
  -DSDL3_DIR=/path/to/wasm/SDL3/lib/cmake/SDL3 -DBUILD_TESTING=OFF
cmake --build build-sandbox-wasm -j 4
python3 -m http.server 8080 --directory build-sandbox-wasm
```

Open `http://localhost:8080/PangeaSandbox.html`. Both Lua examples are bundled;
stock game art is not. The file chooser imports `.bg3d`, `.3dmf` and `.rsrc`
files into the WASM filesystem. Use WASD in the ground example and 1/2/3 to
choose terrain density. The example menu reloads the same native runtime with a
different Lua entrypoint.

Use `?package=workshop` for the optional gameplay fixture. The Open package folder
control loads a folder containing `package.json`. The editor's `/engine` route
can edit that package, add scenes, configure terrain and collision boxes, select
BG3D/3DMF assets, run changes and download a ZIP with JSON schemas and LuaLS types.
Stage **all six** build outputs (`html`, `js`, `wasm`, `data`, `host.js`, `ui.css`)
under `frontend/public/generated/pangea-ports/wasm/sandbox/` for editor preview.

The level selection screen links to `/engine/levels`. Its top view rasterizes
the heightfield and overlays sparse, draggable collider boxes. Height brushes,
exact sample controls, terrain settings and collider dimensions update the same
package used by the script workspace. Undo/redo and internal navigation preserve
these edits; Preview level runs the selected scene in the actual engine.

Electron also offers native preview from the feature-flagged engine workspace.
It stages the edited package in a private temporary directory and launches only
the editor's known native Sandbox executable, with separate per-package saves.
Starting another preview stops the previous process; Stop preview and app exit
clean up the run. Missing native builds produce build instructions. Browser
preview continues to use the embedded WASM runtime.

Existing game levels expose **Preview terrain in Lua Engine** and **Export
terrain to Lua Engine** in Level Actions while the flag is enabled. The preview
keeps the original editor mounted. Conversion preserves the floor sample grid,
world dimensions and the editor's world-height scaling. It does not convert
textures, items, water, fences, ceilings or source-game scripts; the exported
package includes a generic Lua movement controller and schemas/types.

`build.py --dependencies --configure --build --test` builds native SDL3 and the
host. Add `--emscripten` for WASM (omit `--test`); supply `--sdl3-dir` to reuse
an existing installation. The shared ports CLI can also build and stage it.
Add `--configuration Release --package` for a relocatable native or web ZIP.
The clean-checkout dependency bootstrap pins and checks the SDL source archive.
See [release instructions](packaging/RELEASE.md) for the three-platform CI matrix,
runtime layout, checksums and license notices.

The shared scripting runtime has one active Lua context per process; session
ownership does not imply multiple simultaneous native game worlds. World resource
import retains unknown records for Lua-owned importers. Reconstruction requires
interpreting those records faithfully, rather than proving only that their raw
bytes survive. Static collision meshes do not deform with skeletal animation;
Lua can use joint matrices and attached bodies for animated hit volumes.

Simulation defaults to 60 Hz. A rendered frame catches up at most eight ticks;
excess wall time is discarded rather than allowing an unbounded catch-up loop.
Headless runs advance one tick per iteration. This is a simulation clock, not
a promise of deterministic networking or identical floating-point results on
every platform.

The editor's Playwright regression is opt-in. Stage the generated
`PangeaSandbox.{html,js,wasm,data,host.js,ui.css}` files under
`frontend/public/generated/pangea-ports/wasm/sandbox/`, then run from the editor:

```sh
PANGEA_SANDBOX_RUNTIME_TEST=1 pnpm --dir frontend exec playwright test \
  --config playwright.runtime.config.ts tests/e2e/gameCoverage/generalEngine.spec.ts
```

See [API.md](API.md) for the native module, [GAME.md](GAME.md) for the optional gameplay fixture, and
[AUDIT.md](AUDIT.md) for the verification scope and outstanding engine work.

Heightfields cover a single-valued surface;
caves and overhangs use separate mesh surfaces. Legacy skeleton decoding is
tested separately from static model loading; neither implies full original-game
rendering or gameplay parity for every imported asset.

The build directly references existing Nanosaur 2 and Pomme source/header files.
Their existing copyright and license notices continue to apply; the engine
does not relicense the extracted services or bundle stock game art.
