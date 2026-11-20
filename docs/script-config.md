# Configuration and packages

See [Lua scripting](lua-scripting.md) for the documentation map.

## Runtime level configuration

The shared native host reads `Data/Scripts/config/levels.json`. The root has
`version: 1` and a `levels` object keyed by the adapter's numeric level ID as a
string. The editor's temporary `current` key is not a native level number.

```json
{
  "version": 1,
  "levels": {
    "0": {
      "script": "Data/Scripts/dist/main.lua",
      "itemOverrides": [],
      "customObjects": [
        {
          "id": "custom.beacon",
          "exportName": "beacon",
          "tags": ["custom.beacon"],
          "visual": { "kind": "none" },
          "collision": { "kind": "none" }
        }
      ],
      "terrainReplacements": [],
      "mapReplacements": [],
      "splineReplacements": [],
      "levelSettings": { "exampleEnabled": true }
    }
  }
}
```

This is a minimal **native runtime** example. It describes an invisible object
type but does not place one. Editor packages also require source, labels,
descriptions, compatibility metadata and project sidecars; use the editor's
package builder rather than importing this JSON as a complete editor project.

| Field | Native meaning | Editor behavior |
| --- | --- | --- |
| `script` | Lua entrypoint under `Data/Scripts/` | Writes `Data/Scripts/dist/main.lua` |
| `itemOverrides` | Terrain type remaps `{from,to}` | Builder currently writes an empty array |
| `customObjects` | Definition registry used by scripted spawning/replacement | Copies game definitions into each numeric level entry |
| `terrainReplacements` | Native terrain source → custom definition | Stores per-level selected-item replacements |
| `mapReplacements` | Mighty Mike map source → custom definition | Stores per-level map replacements |
| `splineReplacements` | Native spline source → custom definition | Stores per-level spline replacements |
| `levelSettings` | Scalar settings, plus declared asset dependencies | Builder currently writes `{}` |
| `extraNativeItems` | Not consumed by the current C level parser | Builder writes `[]`; not a native asset-loading mechanism |

The parser is [pangea_script_config.c](../shared/script/pangea_script_config.c).
The frontend's current runtime schema and package model are in
`frontend/src/editor/subviews/scripts/scriptWorkspaceStateTypes.ts`.
`shared/script-types/src/config.ts` is a retained TypeScript-era subset: its
Zod parser does not preserve current custom-object/replacement fields. Do not
use that subset to round-trip a modern editor package. Its `skipIntro` and
`rules` fields are not consumed by the shared C level parser either.

Missing optional config falls back to native behavior. Malformed config,
unsafe paths, invalid references, excessive counts and out-of-domain values
produce config failures. Do not interpret "non-fatal" as "silently accepted".
Current native limits include 64 KiB for the config file, 64 custom definitions,
64 remaps/settings/asset dependencies, and 128 replacements per surface.

## Definition fields

`id` identifies the spawn type. `exportName` identifies its behavior export in
the Lua entry table. Editor-only metadata includes `label`, `description`,
`sourceFilePath` and `compatibility`. Tags support script queries and filtering;
they are not automatically native collision categories.

| Visual `kind` | Required data |
| --- | --- |
| `none` | No rendered model |
| `nativeDisplayGroup` | `group` (`global` or `levelSpecific`), `modelObject`, `scale`, `slot` |
| `customDisplayGroup` | `modelPath`, `modelObject`, `scale`, `slot` |
| `nativeSkeleton` | `skeletonType`, numeric `initialAnimation`, `animationSpeed`, `scale`, `slot` |
| `nativeActor` | Otto native enemy `spawnId`, relative `scale`; retains the native constructor, movement, collision and combat callbacks |
| `customSkeleton` | `modelPath`, `skeletonPath`, named `animations` mapping, named `initialAnimation`, `animationSpeed`, `scale`, `slot` |

Native models and skeleton indices depend on the selected game's loaded asset
banks. A valid integer is not proof that a model exists in the current level.
The editor schema constrains scale to `(0,100]` and slot to `[0,32767]`;
indices are nonnegative integers. It requires animation speed in `(0,100]`,
while the native parser accepts finite nonnegative speed. Treat this mismatch
as a schema boundary, not permission to assume identical validation.

Collision is `{kind:"none"}` or `{kind:"preset",preset:...,bounds:...}`.
Presets are `solidBox`, `triggerBox`, `pickup`, `enemy` and `platform`.
Optional `bounds` contains positive `width`, `height`, `depth`, each at most
1,000. Presets configure native categories/boxes; script callbacks still
implement the behavior and must respect adapter support.

Terrain replacements carry `itemIndex`, `nativeType`, `x`, `z`,
`customObjectId`, and `strict`. Map replacements use `x`, `y`; spline
replacements use `splineNum`, `itemIndex`, `nativeType`, `placement`,
`customObjectId`, and `strict`. Source identity and native asset dependencies
must still match. Invalid replacement references are rejected. Inspect
`scriptNativeAudit.ts` and the selected adapter for allowed replacements,
fallback/strict behavior, streaming and native mode restrictions. Selecting a
new collision preset does not make every native object safely replaceable.

## Level settings and native dependencies

`pangea.level.setting(key)` reads a scalar string, number or boolean. Native
facades use typed accessors and their original fallback when a setting is
missing or has the wrong type. Merely adding a key does not change game rules;
some Lua/native code must read and apply it.

`levelSettings.assetDependencies` contains `{kind,id}` declarations. These
request adapter-defined native dependencies, not arbitrary files or assets from
another level. Bugdom 2 resolves supported skeleton IDs and `global`/`foliage`
model groups; its level-specific model group IDs overlap, so other banks cannot
be assumed compatible. Check each adapter's dependency resolver. Custom
uploaded models use `Data/Scripts/assets/`, independently of this mechanism.

Bugdom 2's supported skeleton IDs are `skipExplore`, `skipTunnel`, `skipTitle`,
`snail`, `gnome`, `houseFly`, `evilPlant`, `chipmunk`, `snakeHead`, `buddyBug`,
`checkpoint`, `flea`, `tick`, `mouseTrap`, `mouse`, `toySoldier`, `otto`,
`bumbleBee`, `hoboBag`, `dragonfly`, `frog`, `moth`, `computerBug`, `roach`,
`ant` and `fish`.

## Runtime files versus editor sidecars

| Path under `Data/Scripts/` | Owner/purpose |
| --- | --- |
| `src/user.lua`, other `src/**/*.lua` | Editable source modules |
| `src/main.lua` | Generated editor dispatcher; regenerated rather than edited |
| `dist/main.lua` | Runtime entry table/dispatcher |
| `dist/modules/**/*.lua` | Runtime copies of source modules |
| `config/levels.json` | Native-consumed runtime configuration |
| `config/project.json` | Editor game/version, module order, behavior catalog, levels and UI state |
| `config/objects.json` | Editor game-wide custom definitions |
| `config/params.json` | Editor parameter metadata; not automatically injected into Lua |
| `config/bindings/level-N.json` | Editor native-item assignments/signatures |
| `config/placements/level-N.json` | Editor custom-instance positions and named behavior overrides |
| `config/manifest.json` | Package count/hash and version metadata |
| `assets/**` | Validated uploaded native assets and retained conversion sources |
| Declaration/IDE support files | Generated LuaLS annotations and external editing configuration |

The native host does not independently read editor bindings/placements/params
sidecars. The editor generates Lua routing/spawns and runtime config from them.
Placements include identity, label, object ID, level key, position and optional
`parameterOverrides`. Definitions may declare `parameterDefinitions` with
`number`, `boolean` or `enum` kinds, typed `defaultValue` values and named
controls. The generated dispatcher resolves valid placement values over the
definition defaults and supplies a fresh `self.parameters` snapshot on each
callback. Dynamically spawned objects receive defaults. The values are captured
by object generation, so another placement or a nested spawn cannot overwrite
them. The native host does not need to parse the editor parameter schema.
Rotation and scale overrides are not placement fields.

The workspace is a game-keyed Jotai store: definitions, source and parameter
metadata are shared by that game's levels. Assignments, replacements and
placements live in `levels[levelKey]`. Previously unseen levels start with empty
assignments, replacements and placements. The shared generated entry routes
assigned hooks and placement spawns by `ctx.levelNum`. Unassigned user modules
remain game-wide; template/object/binding modules are excluded from that base
dispatch. All source modules are still evaluated when the entry loads, so keep
gameplay mutations inside callbacks rather than module evaluation.

## Asset packaging

Assets must use safe relative paths under `Data/Scripts/assets/` and fit the
16 MiB per-file editor limit. Validation includes format-specific parsing and,
for relevant conversion flows, native runtime loading checks.

- Five 3D adapters use BG3D: Otto Matic, Bugdom 2, Nanosaur 2, Cro-Mag Rally
  and Billy Frontier. Bugdom and Nanosaur use 3DMF. Mighty Mike uses Shapes.
- A custom skeleton needs a compatible model and skeleton resource fork.
  Lua/config refer to `<name>.skeleton`, while the actual packaged resource
  bytes are `<name>.skeleton.rsrc`.
- glTF/GLB conversion produces BG3D for compatible adapters. Do not treat it as
  a universal 3DMF or Shapes import path. A retained source file is not the
  native model loaded by the game.

See [custom runtime assets](lua-scripting.md#custom-runtime-assets) and
`scriptAssetPaths.ts`, `scriptAssetValidation.ts`, `scriptAssetConversion.ts`.

## Export and import choices

| Action | Contains | Intended use |
| --- | --- | --- |
| Definition bundle | Game ID, definitions, recursive literal-require sources, workspace assets | Reuse object types within the same game; no level placements |
| Shared library | Editable library.json/schema, reusable definitions/behaviors, sources, assets, IDE support | Merge a common pack base with conflict review; no level records |
| Script package | Sources, runtime Lua, config, editor sidecars, assets, IDE declarations | Full scripting round-trip; no native terrain/texture payload |
| Extended level package | Native level files plus script package | Play the edited level in a scripting-enabled port |
| Original-compatible level | Native level files without scripting payload | Open/play without the scripting extension; scripted content is omitted |

Definition bundles traverse literal `require("module.path")` helpers, deduplicate
cycles and reject missing modules. Computed requires cannot be statically
discovered; use the full script package for those sources. All workspace assets
are retained conservatively because Lua can select assets at runtime. Skeleton
resources are collected at their physical `.skeleton.rsrc` paths. Manifest paths
and definition references are validated on import. Path enumeration tests alone
do not establish that arbitrary model/skeleton bytes load in a native adapter.

Preview and extended export use the same script package file builder. Preview
writes records into the Emscripten VFS before boot. "No Scripts" preview
injects an empty entry module. Script packages validate safe paths, schemas,
references, assets, versions, and manifest counts/hashes when present. Package
hashing is a compatibility diagnostic, not cryptographic trust or network
authority. Full ZIP import restores the complete workspace and requires matching
generated manifest/hashes. For IDE edits, use **Update Lua folder** to review and
merge source; for common objects/scripts/assets, use a shared library. These
preserve level records and do not rely on stale generated runtime output. See
[the library workflow](script-library-workflow.md).

## Maintenance

Changing a field requires checking the C parser, frontend Zod model,
generator, package validator, import/export paths and adapter consumers.
The similarly named legacy `scriptSidecarState.ts` model is not the schema
used by the current `ScriptsMenu`/`CustomObjectsPage` workflow.
