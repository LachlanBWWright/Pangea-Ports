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
| `onWeaponHit` | All except Cro-Mag |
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

Read each game's adapter together with its terrain/map/spline, collision,
player, file/save and lifecycle call sites. Shared tests use adapter fixtures;
they do not prove every native mode. The repository's contract check verifies
metadata/binding/call-site consistency; use real game preview for visual,
asset and mode-dependent behavior.
