# Lua engine implementation and verification

## Reconstruction target and acceptance boundaries

The target is a reusable Pangea Engine, not a new branded game. All seven 3D
games must be expressible using one compiled host plus assets, data and Lua.
Mighty Mike is excluded. Native C owns generic decoding, rendering, transforms,
animation, spatial queries, input, audio and bounded resource services. Lua owns
game rules, player controllers, enemy behavior, vehicles, objectives and camera
behavior. Offline converters are acceptable when they preserve semantics.

The reconstruction additions expose procedural/multilayer geometry, retained
world resources and per-cell terrain diagonals, animation events and joint
queries, transform attachments, four independent rolled/projected views,
player/device/pointer input, configurable collision contacts, positional audio,
bitmap-font/sprite presentation and configurable resource/activation budgets.
Binding tests and synthetic scenes demonstrate these mechanisms individually;
they do not constitute completed original-game ports.

| Game | Required script/asset acceptance slice | Evidence boundary |
| --- | --- | --- |
| Nanosaur | Jetpack movement, terrain traversal and egg pickup/drop | Mechanism and asset decoding coverage; complete original controller/level not established. |
| Bugdom | Bug/ball forms, floor/ceiling terrain and rideable objects | World import records and generic movement/attachment services; original behavior parity needs a playable package. |
| Bugdom 2 | Joint attachments, spline traversal and tunnels | Joint/transform and resource services; spline/tunnel interpretation must be verified against original data. |
| Otto Matic | Platforming, weapons, liquids and alternate movement modes | Generic queries, geometry, presentation and input; full liquid/item/enemy reconstruction is not proven by the sample. |
| Cro-Mag Rally | Scripted vehicle handling, surfaces, checkpoints and split-screen | Independent input/views and physics mechanisms; original race/vehicle parity requires a reconstruction package. |
| Nanosaur 2 | Banked flight, animated attachments and split-screen | Camera roll/multiview, animation and input mechanisms; original gameplay/camera/render fidelity remains acceptance work. |
| Billy Frontier | Pointer aiming, timed sequences and shooting interactions | Pointer/project/unproject and presentation mechanisms; original timing/game modes need reconstruction tests. |

All slices must run on the same host binary, through public Lua APIs, with
real game assets. Unknown-resource preservation does not prove interpretation;
static asset decoding does not prove visual fidelity; a synthetic controller
does not prove an original game's movement or combat. Subsequent verification
must name exactly which boundary each test establishes. Existing verification
counts below refer to the earlier integrated baseline unless explicitly updated
after the reconstruction additions are rebuilt together.

## Reconstruction integration verification, 2026-11-07

The reconstruction validation matrix includes seven original-game Lua profile
packages, each with a behavioral test and a binary-boundary test. Asset coverage includes
all 61 bundled original worlds and all 119 bundled skeletons. Profiles exercise
the public mechanisms with real data; they are not complete original games.
The final integrated native build passes all 89 CTest cases, including built-in
module imports and fourteen reconstruction tests. The static-SDL Release passes
60 tests. Its checksummed Linux archive launches from an unrelated working
directory and loads all seven reconstruction packages through the same release
executable. Windows/macOS execution and clean-machine graphics acceptance are
not established by this local run.

The editor passes 38 engine unit tests, six production-component Storybook
cases and three additional WASM reconstruction/pixel cases. The shared runtime
passes 28 tests and the desktop suite passes 402 tests. Existing level-editor
browser acceptance passes both cases; standalone asset/render/input acceptance
passes after explicitly selecting its ground-controller fixture. The final three
WASM pixel cases also require embedded world/font helpers from a fresh package.
All three Electron cases pass: native launch/stop, private-protocol WASM and
unsaved-edit protection, and an existing game's terrain preview.

The final sanitizer run passes all 88 cases outside the graphical driver test,
with address/undefined checks and leak detection enabled. The graphical case
also passes address/undefined checks with leak detection disabled. Enabling leak
detection there reports 2866 bytes in seven allocations owned by external
Mesa/EGL/DBus libraries; that exclusion is not evidence of an engine leak fix.

## Earlier integrated baseline

Before the reconstruction additions, module integration passed 50 native CTest cases and the same 50
under AddressSanitizer/UndefinedBehaviorSanitizer with leak detection. These
include all 119 bundled skeletons, the static asset corpus, actual Lua campaign
progression, a real Brain Alien checkpoint across runtime replacement, and
256-actor checkpoint storage. Audio tests use SDL's dummy backend so headless
checks do not depend on the workstation's audio devices.

A separately configured static-SDL Release passes 37 tests without the optional
stock-data corpus. Its checksummed Linux ZIP launches from an unrelated working
directory using its packaged data. Windows/macOS release jobs are configured;
their execution is not established by this local run.

Editor verification passes 35 unit tests, six production Storybook cases, browser
acceptance for source/level editing and real assets, and three Electron cases.
The browser actor-authoring case includes an actual Lua save/mutate/restore
checkpoint round-trip. Electron acceptance includes native process start/stop,
embedded WASM, original-level terrain preview and unsaved-close protection.
The shared scripting runtime's 28 tests and scripting contract checks pass.

The implementation has native SDL/OpenGL and WASM hosts, an editor-integrated
package workspace and a complete Lua-owned sample game. No Nanosaur player,
enemy, weapon or objective code is linked into the executable. Pangea Engine is
the reusable runtime; Workshop is an optional gameplay fixture. This document separates
implemented behavior from verification coverage and deliberate scope limits.

## Dependency and ownership boundaries

- `shared/engine` owns decoded CPU meshes, materials, group bounds and terrain.
  It does not issue OpenGL calls. Model decoding and terrain replacement build
  temporary owned data and publish it only after success.
- `games/PangeaSandbox/Source` owns actors, the SDL window, input, simulation,
  cameras, Lua bindings and GPU resources. It references Nanosaur 2 camera math,
  profiling and the existing fixed-function WebGL compatibility implementation.
- `shared/script` owns Lua execution, instruction/memory limits, staging guards,
  object handles, ownership and lifecycle. The added native-module installer
  and hook metadata are optional; existing eight-game adapters retain their
  default behavior.
- Pomme remains untouched. Its 3DMF parser and resource APIs are isolated behind
  adapters. The 3DMF failure-cleanup adapter deliberately uses Pomme's internal
  parser/allocation interfaces so it owns the partially decoded result and the
  input stream. That dependency must be revisited when upgrading Pomme.

## Confirmed defects corrected during the audit

| Defect | Correction and regression coverage |
| --- | --- |
| Incorrect camera transform left the canvas blank | Use Nanosaur 2's world-to-view camera function. Browser tests require visible terrain pixels in both Lua examples. |
| Advertised object callback never ran | Dispatch object updates from a handle snapshot; skip stale/disabled actors and apply visual offsets separately. Lifecycle test deletes and replaces an actor during dispatch. |
| Resource handles leaked after payload copies and missing-ID searches | Release each Pomme handle and check repeated success/failure reads with leak detection. |
| Failed 3DMF parsing could abandon decoder state and an open Pomme stream | Own the input stream and partial decoded model. Truncation and repeated partial-failure tests run under sanitizers. |
| Unbounded legacy counts/offsets reached third-party parsers | Preflight 3DMF chunk structure, reference direction/depth/work, mesh/texture allocation sizes; preflight AppleDouble and resource maps, names, offsets, counts and payload ranges. |
| Only model group zero was accessible | Expose group IDs/bounds to Lua and group selection in the production browser host. Bounds are cached at import rather than scanning vertices per query. |
| Mesh allocation failure consumed metadata/budget | Roll back partial allocations and retain the previous byte count. Validate normalized indices, groups, materials and vertex attributes. |
| Logical resource paths could hide sidecar symlink escapes | Authorize the physical `.rsrc` path after canonicalization. Package tests cover traversal and symlinks. |
| Frame timing depended on renderer speed | Fixed simulation ticks with bounded catch-up and configurable tick rate; timing regressions exercise 30/60/120/240 Hz. |
| Lost focus could leave movement keys held | Clear key state on focus loss. Browser movement is exercised through actual keyboard events. |
| Modal UI swallowed key releases and left movement held | Clear released keys before UI event interception; the session regression releases a held movement key while modal. |
| Reusing a freed model slot counted the new asset twice | Exclude that slot from existing allocation totals; exercise reuse exactly at the scene budget boundary. |
| Asset preview used the highest occupied slot rather than the latest import | Track the preview model explicitly and invalidate it on release. |
| Failed lifecycle callbacks left registrations/native actors in inconsistent teardown phases | Consume the failed hook once, clear native actors, pause with diagnostics and permit a fresh transition/reload; recovery tests cover callback failures without rerunning a partially unloaded controller. |
| Folder import completion could replace edits made while reading | Check current workspace state at completion and ignore superseded import requests. |
| Exported support files could exceed the package import limits | Validate the completed archive, including generated schemas and Lua types, before creating a download. |
| Undo could select a scene file that no longer exists | Restore an existing source selection when traversing package history. |

## Verification scope

With `PANGEA_SANDBOX_TEST_DATA_ROOT` pointing to `frontend/public`, CTest runs
the production executable against all bundled supported asset files: 205 BG3D
and 3DMF models across seven games, plus 180 AppleDouble resource forks.
This establishes static decoding and cleanup for that corpus, not full gameplay
or rendered animation parity for every asset. Native regression tests also
cover malformed/truncated files, empty resource payloads, staged mutations,
generation-safe actor reuse, shutdown order, invalid CLI arguments, 32-bit
terrain indices, chunk seams and memory-budget rollback.

The browser regression mounts the generated production WASM shell. It verifies
visible rendering, keyboard movement, density changes with unchanged height
queries, real BG3D/3DMF imports, group selection, EarthFarm resource enumeration,
failed-import recovery and switching Lua controllers.

Linux native and WASM builds are exercised locally. The dedicated release CI
defines Linux, Windows and macOS build/test/package jobs, plus a pinned
Emscripten web job. Adding that workflow does not establish a green run on an
unexecuted platform. Physical gamepad behavior, extended GPU-driver coverage and
long-duration interactive soaks are not established by headless tests.

To run with sanitizer instrumentation, configure a separate native build using
the normal prerequisites plus:

```sh
cmake -S games/PangeaSandbox -B build-sandbox-asan \
  -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_C_FLAGS='-fsanitize=address,undefined -fno-omit-frame-pointer' \
  -DCMAKE_CXX_FLAGS='-fsanitize=address,undefined -fno-omit-frame-pointer' \
  -DCMAKE_EXE_LINKER_FLAGS='-fsanitize=address,undefined' \
  -DPANGEA_SANDBOX_TEST_DATA_ROOT=/path/to/PangeaRSEdit/frontend/public
cmake --build build-sandbox-asan -j 4
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 \
  ctest --test-dir build-sandbox-asan --output-on-failure
```

## Package and editor implementation

- `PEPackage` owns a canonical package root and version-1 manifest. `PESceneData`
  owns validated terrain, collider declarations, authored entities and asset aliases.
  The SDL/Lua bridge has one active `SandboxSession`; worlds/assets are staged
  separately before publication. The shared Lua runtime remains single-context.
- Transitions unload/load at a simulation boundary. Scene generations invalidate
  stale UI actions and actor handles. Prepared source replacement rejects parse
  and staging errors before replacing live source or world data. Startup callback
  failure after publication pauses the new scene; it does not restore a full VM.
  An unload/shutdown callback failure also pauses the session. Shared cleanup
  already invalidates registrations, so a failed phase is consumed once; a fresh
  transition or package reload can recover without reentering a partially
  unloaded controller. Checkpoint restoration is explicit, not implicit rollback
  of arbitrary Lua side effects.
- Generic box bodies use swept terrain/object queries, sliding, gravity, named
  layers and grounded state. Kinematic movement is not integrated twice.
- One bounded UI declaration/action protocol drives native SDL/OpenGL widgets and
  accessible DOM controls. Browser messages require the same origin and expected
  parent/source window. The editor runs the actual WASM host in an iframe.
- Per-package persistent scalars use the shared Pangea API. Native files have
  atomic replacement; browser files use IDBFS. Development tests isolate save roots.
- Model release rejects live references, invalidates GPU caches and makes old
  model IDs stale even when a slot is reused. Scene teardown releases remaining
  assets. Model memory budgets do not include temporary decoders or GPU copies.
- The React editor starts with the neutral Foundation package, adds scenes, exposes
  terrain/collider/model controls, previews changes, reports runtime diagnostics
  and exports source with schemas/types. Unsaved edits participate in browser and
  desktop document guards. It uses a dedicated engine route rather than adding a
  fictitious stock game ID to the legacy terrain/project-format contracts.

## Module verification map

| Module | Implemented behavior | Focused verification |
| --- | --- | --- |
| Animation | Independent per-actor rigs, legacy skeleton resources, authored clips, interpolation, blending and CPU skinning | Synthetic hierarchy/pose/ownership tests and corpus clips against BG3D/3DMF reference geometry; see `Tests/animation*` |
| Collision | Transformed static model triangles queried by continuous box sweeps and raycasts, slopes, layers and triangle budgets | High-speed contact, rotated walls, slopes, ignore/stale handles and Lua binding checks; see `Tests/mesh_collision*` |
| Audio | Bounded WAV/tone assets, concurrent voices, loops, volume, pause and cleanup | Native core and actual Lua calls with SDL dummy backend, sanitizer checks; see `Tests/audio*` |
| Effects | Seeded emitters, owner tracking, fixed pools, lifetime fading and instance tint/unlit materials | Deterministic emissions, capacity/validation, stale handles and lifecycle tests; see `Tests/effects*` |
| Input | Named keyboard/gamepad actions, analog deadzones, simulation-tick edges and focus/modal release | Injected SDL event tests, short taps, opposing keys, disconnect and UI capture; physical controllers remain a platform acceptance check |
| Terrain rendering | Camera/distance culling, distance LOD, seam skirts and bounded LRU CPU/GPU mesh cache | Large terrain, eviction, density reduction, seam/collision invariants and sanitizers; see terrain cache/visibility tests |
| Checkpoints | Versioned native world state, validated plain controller data, explicit handle remapping and bounded disk/IndexedDB storage | Roundtrip, rejection, handle invalidation and lifecycle tests in the snapshot suite |
| Gameplay fixture | Optional Workshop traversal, combat, enemies, collection, three-stage progression, death/restart, options and saves, all in Lua | Production controller playthrough plus actual native-host gameplay test; see `Tests/game_playthrough.lua` and `Tests/game_native.cpp` |
| Release | Relocatable native/web archives, licenses, checksums, clean SDL bootstrap and three-platform CI definitions | Python release/bootstrap tests, browser host import lifecycle tests and Linux relocated headless launch |
| Electron native preview | Bounded package staging, known executable resolution, process restart/stop and private run cleanup | Actual native subprocess tests cover launch/restart PID, malformed paths, missing-engine instructions and staged-file cleanup |

These are test boundaries, not claims that one test substitutes for another.
Dummy audio proves lifecycle and streaming behavior without proving a physical
speaker. Synthetic controller tests prove gameplay decisions without replacing
the native physics test. Asset corpus decoding does not prove every skeleton's
original-game artistic appearance. Final central native/WASM/editor runs must
exercise the integrated source revision after module changes.

## Scope and platform limits

The engine supports one active game world and Lua VM per process. Checkpoints
carry bounded native scene data plus plain Lua controller state; they do not
serialize closures, coroutines, the Lua stack, timers or arbitrary external side
effects. Scripts remap restored actor references explicitly. Transient sound
voices and particles are recreated by the controller. Multiplayer, deterministic
network replay and multiworld scheduling are separate engine directions.

Imported BG3D models retain up to four material layers and UV sets. Asynchronous
disk/texture streaming and complete per-game world interpretation require
separate verification. Skeletal skinning uses
the original rigid single-bone assignment, while collision meshes stay static
and dynamic bodies remain swept axis-aligned boxes. The terrain cache budget
counts retained CPU/GPU mesh storage, excluding driver overhead and bounded
upload scratch buffers.

Native UI uses a basic ASCII font with safe replacement of unsupported Unicode.
The browser renderer uses system fonts. Gamepad navigation and action bindings
are implemented but have not been physically verified. The editor acceptance
tests exercise browser WASM and the Electron source app's private protocol/CSP.
Native ZIP releases provide a separate reproducible distribution path; these
tests do not establish platform signing/notarization or an OS installer.

Editor JSON validation enforces the runtime's 4 MiB document and 512 terrain
chunk limits. The streamed renderer remains authoritative for retained terrain
memory and reduces visual density when needed to fit its configured cache.
Authoritative height queries retain the original sample grid.
