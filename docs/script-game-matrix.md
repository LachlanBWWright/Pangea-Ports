# Script game support

All eight adapters implement the shared Lua host behind
`PANGEA_ENABLE_SCRIPTING`. These are current integration categories, not claims
that every original game mechanic has a script equivalent. The declared
per-game hook lists live in `scriptApiSchema.ts` and are mirrored into
[pangea_script_contract.h](../shared/script/pangea_script_contract.h).

| Game / exact adapter ID | Lifecycle | Declared item hooks | Custom model format | Native scripting directory |
| --- | --- | --- | --- | --- |
| Otto Matic / `OttoMatic-Android` | Level | Terrain, spline | BG3D | `src/Scripting/` |
| Bugdom / `Bugdom-android` | Level | Terrain, spline | 3DMF | `src/Scripting/` |
| Bugdom 2 / `Bugdom2-Android` | Level | Terrain, spline | BG3D | `Source/Scripting/` |
| Nanosaur / `Nanosaur-android` | Level | Terrain | 3DMF | `src/Scripting/` |
| Nanosaur 2 / `Nanosaur2-Android` | Level | Terrain, spline | BG3D | `Source/Scripting/` |
| Cro-Mag Rally / `CroMagRally-Android` | Race | Terrain | BG3D | `Source/Scripting/` |
| Billy Frontier / `BillyFrontier-Android` | Area | Terrain, spline | BG3D | `Source/Scripting/` |
| Mighty Mike / `MightyMike-Android` | Area, 2D | Map | Shapes | `src/Scripting/` |

Level lifecycle is `onLevelLoad/Start/Complete/Unload` plus `onFrame`.
Area and race families use `onAreaFrame` and `onRaceFrame` respectively.
Cro-Mag has spline replacement/capability plumbing, but its advertised hook
list does not include `onSplineItem`; do not conflate the two surfaces.

## Hooks beyond the lifecycle

Every adapter declares `onDialogueResult`, game start/shutdown, object frame,
pickup, trigger, damage/damage-applied, player spawn and death hooks. Further
event support varies:

| Feature | Declared support |
| --- | --- |
| `onWeaponHit` | All; Cro-Mag reports supported projectile impacts against scripted enemy targets |
| `onPlayerRespawn` | Otto, Bugdom, Bugdom 2, Nanosaur, Nanosaur 2, Mighty Mike |
| `onCheckpointReached` | Otto, Bugdom, Bugdom 2, Nanosaur 2, Cro-Mag |
| `onObjectiveComplete` | Bugdom, Bugdom 2, Nanosaur 2 |
| `onLapComplete`, `onRaceFinish` | Nanosaur 2, Cro-Mag |
| `onSave`, `onLoad` | Otto, Bugdom, Bugdom 2, Nanosaur 2, Billy Frontier, Mighty Mike |
| Animation markers | 3D adapters; Mighty Mike does not advertise marker support |

Editor hook choices and generated entry wrappers now derive from this same
per-game native contract. This includes dialogue, damage, save and player
lifecycle hooks where advertised; unsupported Cro-Mag hooks are excluded.
An advertised hook still depends on its real native dispatch site and mode.
See [the editor guide](scripting-editor.md) for assignment and test workflows.

## Native services and mode restrictions

All games expose shared scheduling, deterministic random, scalar persistence,
object queries/lifetime, presentation, and adapter-backed gameplay services.
Use `pangea.api.capabilities()`, `pangea.player.actions()`,
`pangea.player.stateFields()` and `pangea.world.categories()` for discovery.
Named support does not guarantee an operation succeeds in every level/mode.

- Otto's robot, bumper car, ice saucer and flying saucer have different native
  action paths; native constructors still require their original assets.
- Bugdom's ball/bug form swaps and rides preserve native restrictions and can
  replace the player body handle.
- Bugdom 2's plane/ride/item operations require compatible terrain gameplay;
  those operations are unavailable in tunnel mode.
- Nanosaur distinguishes egg-recovery portals from exit portals.
- Nanosaur 2 has local multiplayer targeting and native egg/combat rules;
  Sonic Scream uses press/hold/release semantics.
- Cro-Mag's capture/delivery actions are capture-the-flag mode operations;
  score/lives mutation and weapon-hit callbacks are not universally available.
- Billy Frontier's duel, shootout and target practice differ; target practice
  has no player body, and aiming/reload semantics are mode-specific.
- Mighty Mike is planar: tile sampling, eight-direction firing and scene-bound
  frog/ship assets differ from the 3D games' terrain/skeleton assumptions.

The [gameplay reference](lua-scripting.md#gameplay-services-and-controller-ownership)
documents the detailed operation semantics and ownership restrictions. The
[presentation reference](lua-scripting.md#game-presentation) describes sound,
glyph, local-player and camera differences.

Network simulation scripting is disabled. The package has compatibility hashes
and diagnostics, but those do not implement authority or synchronized script
execution. Local split-screen support is a separate capability.

## Evidence and validation

All eight adapters provide bounded world geometry queries and read-only runtime
inspection. The six games with native fences expose fence triangles; Nanosaur
provides loaded terrain cells and Mighty Mike provides one-way solid tile edges.
Bugdom includes its floor and ceiling terrain layers. Native collision response
and trigger/damage rules remain separate from geometric contacts.

The real WASM lifecycle/level/mode suite runs on its own Vite port:

```sh
pnpm --dir frontend exec playwright test --config playwright.runtime.config.ts
```

The stock launch inventory includes Otto's ten levels, Bugdom's ten levels,
Bugdom 2's ten levels, Billy Frontier's twelve areas, Mighty Mike's fifteen
areas, both Nanosaur terrain variants, and Nanosaur 2's nine maps. Cro-Mag
includes all seventeen tracks and fifty practice, race and battle track/mode
pairs exposed by direct launch.
Six additional Nanosaur 2 cases exercise offline two-player versus maps.
These checks do not simulate complete playthroughs or tournament/menu progression.

The focused `frontend/tests/e2e/gameCoverage/` suite exercises native gameplay
transitions rather than dispatching synthetic Lua events:

| Game | Focused scenarios |
| --- | --- |
| Otto | Repeated native death/checkpoint reset, restored object/player state, terrain streaming and stale-handle/resource cleanup |
| Bugdom | Repeated native death/checkpoint reset, terrain stream-out/reentry and owner cleanup |
| Bugdom 2 | Native death and automatic recovery in terrain and tunnel modes |
| Billy Frontier | Duel completion/unload/destruction ordering and stampede death/respawn |
| Cro-Mag | Race completion, native lap rule ownership and capture completion |
| Mighty Mike | Native damage/death/revival, unsupported forms and Shapes animation rejection/recovery |
| Nanosaur | Native egg portal veto/acceptance and repeated checkpoint reset in standard and Extreme terrain |
| Nanosaur 2 | Native death/reset and pickups across reload in adventure and offline two-player race, battle and capture modes; player isolation |

Additional interaction scenarios cover Bugdom body/form replacement and
controller retention, Bugdom 2 native combat damage veto/override, Nanosaur 2
spline replacement rejection and recreation, and Otto dialogue choices through
real keyboard input. Inspector scenarios create 150 scripted objects and verify
paging, filtering, exact handle reads and stale-generation rejection.

The shared native soak runs 216,000 frames (60 simulated minutes), 120
unload/load/reload cycles and 240 checkpoint transitions with 32 owners and 32
children per cycle. It checks stale handles, invalid reload rollback, resource
cancellation, a fixed Lua heap bound and callback/budget failures. A separate
Otto browser soak performs three runtime restarts and twelve Lua reload/native
checkpoint-death cycles. Simulated duration is distinct from elapsed wall time;
these tests do not establish performance on every device.

Run just these scenarios with:

```sh
pnpm --dir frontend exec playwright test --config playwright.runtime.config.ts tests/e2e/gameCoverage --workers=1
```

Native probes invoke engine operations at controlled points; they do not prove
that ordinary player input reaches every trigger. These scenarios supplement
the launch inventory and package lifecycle tests, and do not cover every
vehicle, enemy, asset, save slot or progression path. Run against freshly built
and staged WASM when changing an adapter or its probes. The runtime Playwright
configuration discovers this directory for the existing CI runtime job.

The harness routes callbacks to the correct level, area or race family and
requires a loaded bundle plus an explicit successful frame-probe marker.
Configuration indices must match the native level, track or scene/area index.
Map-item observations are captured before test-driven reloads recreate Lua
module state. These checks prevent a healthy but idle host from passing.

Direct Nanosaur launches use `extreme=0` or `extreme=1` to select the actual
standard or Pro terrain. Nanosaur 2 versus launches accept `players=2` for
offline local players; adventure launches remain single-player. Cro-Mag direct
launches honor `mode=practice|race|tag1|tag2|survival|capture`.

It includes the Otto custom-object acceptance flow through model conversion,
authored placement, full package export/import, and native engine behavior, plus
persistence across a runtime restart. Inspector snapshots are schema-checked at
runtime health checkpoints. Shared native and Emscripten conformance tests cover
dense object broadphases, world contacts, state generations and resource cleanup;
game-specific fixtures cover native mesh traversal and one-way tile faces.

Each game's native test targets also exercise its adapter boundaries: loaded
skeleton animation limits, supported custom visuals, object deletion and native
mode restrictions where applicable. Initial skeleton animations are checked
against the loaded definition before constructing the native object. The WASM
custom-skeleton cases reject an invalid named animation index and then verify
that restoring the definition permits spawning again. Mighty Mike instead tests
Shapes banks, animation sequences and planar collision bounds.

Asset-loader boundary fixtures inject native import failures to check cleanup
and retry behavior. These fixtures do not establish safety for every malformed
BG3D, 3DMF, Shapes or skeleton resource file.

The [native asset corpus tests](native-asset-robustness.md) additionally run
real loaders under ASan/UBSan with damaged bundled files and valid retries.
Their documented parser and resource boundaries remain distinct from a full
gameplay or rendering test.

Read each game's adapter together with its terrain/map/spline, collision,
player, file/save and lifecycle call sites. Shared tests use adapter fixtures;
they do not prove every native mode. The repository's contract check verifies
metadata/binding/call-site consistency; use real game preview for visual,
asset and mode-dependent behavior.
