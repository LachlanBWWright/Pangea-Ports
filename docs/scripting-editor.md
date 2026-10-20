# Scripting in PangeaRSEdit

The scripting workbench connects reusable objects, level events, Lua source,
and the real game preview. Definitions and source belong to a game; event
assignments, native replacements, and placed instances belong to a level.
See [configuration and packages](script-config.md) for the runtime payload.

## Create, configure, place, test

1. Open **Custom Objects**, select the game, and choose **New object**.
   Enter a name. Start with an empty behavior, or explicitly select an optional
   starter such as Hover Beacon. Creation makes both the definition and its
   own Lua source with matching export names.
2. In **Appearance**, choose logic only, a native model/skeleton, or an uploaded
   asset supported by that game. Native global models have named choices and
   an automatic model preview; its snapshot is reused in the object list.
   Advanced bank/index fields remain available.
   The preview does not prove that a bank is loaded in a particular level.
3. In **Collision**, choose a named preset and edit its dimensions. A collision
   preset does not implement an enemy controller, pickup reward, or moving
   platform behavior; write the corresponding Lua behavior.
4. In **Behavior**, edit Lua inline. Expand **Object events and cleanup** to
   add lifecycle methods. Changes remain in the workspace as drafts;
   **Save source** accepts them and **Revert** restores the last saved text.
5. Open a level. Its **Scripts → Objects** section is the same object library.
   Choose **Place in level**, then click the map in Items. Alternatively choose
   the definition from the Items menu. **Instances** lists usage across levels;
   current-level instances have coordinate editing, removal, and **Select on map**.
6. Choose **Build bundle**, then **Test level**, or open **Test & export**.
   Launch the real game with scripts, inspect its load/runtime diagnostics,
   and compare **Test without scripts** when isolating a problem.
7. Export an extended level for a playable level plus scripts, a script package
   for a complete scripting round-trip, or an object bundle for reusable types.

Hover Beacon is an editor sample. The native games do not need a hardcoded
beacon type: generated configuration registers its definition, and the
generated Lua dispatcher routes its generic scripted-object lifecycle.

An object starts with no visual. This is useful for logic/trigger objects;
choose an appearance before expecting visible geometry. Renaming an object
keeps its stable ID/source. Deleting a definition is disabled while placements
or replacements reference it, and retains the Lua source for recovery.

## Four records with different jobs

| Record | Meaning | Authoring surface |
| --- | --- | --- |
| Behavior template | Reusable source template with target/hook metadata | Create script and optional object starters |
| Custom definition | Named spawn type, materialized source/export, visual, collision | Object library inspector |
| Placement | One definition at a position in one level | Items/map and Instances |
| Native binding/replacement | Handler for a native source signature, or substitution with a custom definition | Level events selected-item inspector |

Creating a definition does not place it. A materialized source is independent
of its original starter; later starter edits do not update existing objects.
Placements store identity and position, without rotation, per-instance scale,
or parameter overrides. Those fields need schema/runtime support before UI.

## Level events

The workbench shows assigned events first, with direct edit/remove actions.
Available events are searchable and grouped by lifecycle, interaction, combat,
progression and persistence. Hook availability comes from the same per-game
contract used by the native adapters, including dialogue/damage/player hooks.
Area and race games use their own lifecycle family.

Adding an event materializes a level/hook-specific source from its template.
Removing an assignment preserves source. Multiple assignments for one event
can coexist; generated routing retains module order. New levels start with
empty assignments/replacements. Generated routing selects the handlers and
placements for `ctx.levelNum`; unassigned user modules remain game-wide.

Select a terrain, spline, or map item to see its binding/replacement controls.
Native item signatures include source identity, coordinates, flags and
parameters. Moving/changing an item can invalidate a binding. Replacement
support depends on the adapter and native dependencies; **Restore native item**
removes the substitution while retaining the original level record.

**Explore a sample workspace** explicitly replaces the entire game's stored
scripting workspace, including its levels. The warning is visible before the
action, and **Undo sample replacement** restores the snapshot during that
panel's session. Export work before using samples for longer-term recovery.

## Lua source and checking

**Lua source** lists editable files and creates helper modules. The selected
file opens inline with local preflight findings, Lua intelligence status, and
file diagnostics. Generated/runtime output is available separately for inspection.
`src/main.lua` is generated and read-only; edit user/object/helper source.
The **API reference** section is also visible beside editable source, including
object behavior. Search functions by name/description/argument, filter by
namespace, and expand signatures for parameter descriptions, command phase,
authority and return structures. **Hooks** shows the selected game's callbacks,
inherited context fields and module examples; **Object events** covers behavior
methods separately. **Types** browses the same declarations exported for LuaLS.
Enable **Include other games** to inspect the full function/hook catalog;
entries unavailable in the selected game are marked and cannot create handlers.
Availability is an adapter advertisement, not a guarantee that every actor,
state or native mode accepts an operation.

Open **Learn** for task examples, runtime/lifecycle rules, game support,
configuration, editor instructions and the shared-library workflow. Choose a
guide and chapter; guide links navigate between those readings. Start with the
examples, then read the runtime guide before replacing native controllers or
rules. **Download API manual** saves the guides plus a generated `API.md` with
every contract function/hook, object method, command rule and inherited type.
The same files ship under `Data/Scripts/docs/` in IDE/library and script-package
exports. They work offline alongside the exported LuaLS type declarations.

Hide the reference to give code the full width. On narrower screens it sits
below the editor. Press Ctrl+Space for completion; fallback hook snippets target
the source's exported module/behavior table, and belong before its final return.

## Completion, navigation and diagnostics

The editor's **Lua intelligence** status distinguishes local API assistance
from a connected LuaLS language server. Expand **Code assistance and shortcuts**
for details and **Reconnect LuaLS** after fixing a backend connection.

| Action | Shortcut or gesture | Availability |
| --- | --- | --- |
| Completion | Ctrl+Space; typing `.` | Local game-specific API snippets; LuaLS adds inferred fields/locals/modules |
| Parameter help | Ctrl+Shift+Space; typing `(` or `,` | Contract API hints; LuaLS adds user/helper function signatures |
| Documentation | Hover a function or field | Contract function help locally; LuaLS adds inferred types and context fields |
| Go to definition | F12 | Connected LuaLS |
| Find references | Shift+F12 | Connected LuaLS |
| Document symbols | Ctrl+Shift+O | Connected LuaLS |
| Lua diagnostics | Underlines and file findings | Connected LuaLS; local preflight remains a separate limited check |

Full browser assistance requires a configured API backend and the
`lua-language-server` executable on that backend's PATH. It is not bundled
into the browser. Browser sessions synchronize the same Lua 5.4 module paths,
API declarations and `require("pangea")` module stub used in IDE exports.
Completion preserves LuaLS placeholders, replacement ranges and additional
edits. Parameter and hover help can use inferred information rather than
requiring every call to spell out the global `pangea` name.

For IDE authoring, open the exported project root containing `.luarc.json`
with a LuaLS-compatible extension. Completion and diagnostics then run in your
IDE independently of the editor backend. Use LuaDoc annotations such as
`---@param ctx LevelContext` on callbacks when LuaLS cannot infer their type.

Dialogue authoring is an expandable tool. Dialogue generation assigns both its
start hook and `onDialogueResult`, preserving unrelated start handlers.

These checks establish different things:

- Local preflight detects selected source patterns; it is not a Lua parser.
- LuaLS provides language diagnostics/completion when the backend can start
  `lua-language-server`/`luals`. The editor reports snippets-only/unavailable
  states when it cannot connect.
- **Bundle generated** means Lua output was built and package checks ran.
  It does not establish Lua syntax, a valid behavior export, or native assets.
- Real game execution establishes loading and reports runtime/native failures.
  A loaded bundle alone does not prove that a particular behavior was exercised.

Parameter sidecars still round-trip in script packages, but the former generic
Parameter Registry form has been removed: its defaults do not drive instance
values. Use explicit Lua/config semantics until a runtime resolver exists.

## Test and export

For a reusable pack base or IDE edits, open **Shared libraries and IDE workflow**.
**Export shared library** produces an editable, schema-backed project;
**Import shared library** reviews and merges shared definitions/code/assets.
**Update Lua folder** reads source changes and preserves all level records.
See [shared libraries and IDE authoring](script-library-workflow.md) for the full
process, conflict behavior and current limits. Full script-package import is a
workspace restore and replaces all stored levels for the selected game.

| Action | Contents or effect |
| --- | --- |
| Test with scripts | Stage the current level and generated scripting payload in the real browser runtime |
| Test without scripts | Compare the native level without the scripting payload |
| Rebuild bundle | Refresh generated output and packaging diagnostics |
| Export extended level | Native terrain/texture plus the full scripting payload |
| Export script package | Sources, runtime output, sidecars, assets and IDE support; no native level files |
| Export without scripts | Native level only; custom scripting is omitted |
| Export objects | Game definitions, recursively required literal Lua helpers, and workspace assets; no placements |

Object imports require the same game and validate manifest paths/references.
Helpers should use literal `require("module.path")`; computed module names
cannot be discovered by static dependency collection. Full script packages
retain all workspace sources. Skeleton resource bytes use `.skeleton.rsrc`
even though definitions reference the logical `.skeleton` path.

## Troubleshooting and limits

| Symptom | Check |
| --- | --- |
| Nothing appears | Was an instance placed? Is appearance logic only? Is its native bank loaded? |
| Object does not update | Match the definition's exact export to source; inspect generated lifecycle routing |
| Event never runs | Check selected level, contract/mode, assignment and generated dispatch |
| Native operation rejects | Inspect structured result, actor generation, ownership and native dependencies |
| Imported object lacks a helper | Use literal requires or export the full script package |
| Value has no effect | Parameter metadata is not a runtime binding; inspect the actual Lua/config reader |

The native model preview covers supported global model choices; it is not a
complete animated asset/level dependency inspector. Advanced indices still
need native knowledge. There is no live object-state/ownership/scheduler/budget
inspector, collision geometry overlay, or per-instance parameter resolver.
The [original assessment](../../../docs/scripting-editor-review.md) records
the redesign's motivation and remaining work separately from shipped changes.
