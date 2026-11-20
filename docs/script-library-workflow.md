# Shared level-pack libraries and IDE authoring

Use a shared library as the common base for a pack, and keep map placements and
level assignments in the editor. Author Lua and reusable definitions in an IDE;
use the editor to inspect assets, place instances, build runtime output and test.

## Establish a library

1. Select the target game and prepare reusable objects and scripts.
2. Open **Shared libraries and IDE workflow** in Custom Objects, Lua source,
   or Test & export. Choose **Export shared library**.
3. Unzip into a project folder and commit that folder to your own Git repository.
   Keep `library.json` at its root. Open that root in your IDE.
4. Use the bundled `.luarc.json` and `Data/Scripts/types/` with LuaLS. The runtime
   search path points to `Data/Scripts/src/`; `require("helpers.glow")` resolves
   to `Data/Scripts/src/helpers/glow.lua`. A declaration-only `types/pangea.lua`
   resolves `require("pangea")` for LuaLS without adding a runtime source module.
5. Edit Lua under `src`. Edit `library.json` for object definitions, reusable
   behavior metadata and parameter metadata. Its `$schema` points to the bundled
   `library.schema.json`, allowing JSON-aware editors to suggest fields/enums.

Stable object IDs identify instances across library updates. Use a consistent
pack prefix such as `mypack.lantern`; keep each definition's `exportName` aligned
with its Lua export. Renaming a label is different from changing identity.
An ID change adds another definition rather than migrating existing placements.

## Computed module names

Literal `require("helpers.glow")` dependencies are collected automatically.
For computed names, open **Lua source → Dynamic module dependencies** and select
every module the file may load. The picker writes source declarations, so IDE
updates, workspace backups, shared libraries and object bundles preserve them:

```lua
---@dependency helpers.glow
---@dependency helpers.pulse
local name = usePulse and "helpers.pulse" or "helpers.glow"
local helper = require(name)
```

IDE authors can edit those declarations directly. Use one dotted module name per
annotation. Declarations are packaging metadata; they do not execute a module or
change Lua's `require` behavior. Export follows both literal and declared
dependencies recursively. Repeated references and cycles are collected once;
this does not make cyclic Lua initialization safe. Missing modules and malformed
names fail export/import instead of silently producing an incomplete package.
When importing selected library changes, also select each required helper unless
it already exists in the workspace. The source picker marks missing declarations.

Library export includes custom definitions, materialized behavior templates,
their Lua, helper modules, parameter metadata, assets and IDE support. It excludes
level assignments, native bindings/replacements, placements, generated dispatcher
and runtime output. Assets are retained conservatively because scripts can
select them dynamically. Unmaterialized built-in templates are already available
from the editor and do not need library records.

The exported `.luarc.json` and `types/` declarations provide LuaLS completion
and hover documentation. `docs/API.md` lists every contract function and hook,
marks support for the exported game's adapter and includes inherited types.
Start with `docs/script-examples.md` for working recipes and
`docs/scripting-runtime.md` for lifecycle, ownership and failure semantics.
The complete guides, including this workflow, travel with the library so the
authoring reference remains available offline in an IDE.

## Understand shared execution

- Global-hook catalog behaviors are available for assigning to each level.
  Merely importing one does not create an assignment. Object-type behaviors
  target native object categories game-wide once their source is present.
- Custom object sources run through the definition's lifecycle when spawned.
- Unassigned user modules, including the bootstrap `user.lua`, are game-wide.
  A common hook in those modules runs across levels where the bundle is loaded.
  Use `ctx.levelNum` when behavior needs an explicit level condition.
- Level/hook-specific materializations under `src/assignments/` and native
  binding materializations under `src/bindings/` are not exported as a shared
  base, except when a path is explicitly a reusable catalog source or a helper
  required by included source. Literal require dependencies are traversed;
  computed requires cannot be discovered statically.

Keep reusable helpers free of module-evaluation gameplay side effects. All
modules can be evaluated at entry loading, even when callback dispatch is scoped.
Parameter metadata is still descriptive; it does not provide instance overrides.

## Update Lua while working in an IDE

Choose **Update Lua folder**, then select the exported project root or its
`src` folder. The browser reads an explicit snapshot of those files.

The review shows new and changed sources. New sources are selected by default;
conflicts keep current editor content until you select the incoming version.
Expand **Compare content** for current/incoming text, or choose **Use all incoming
changes** when the IDE copy is authoritative. Apply the selected changes, build
the bundle, then test it in the native browser runtime.

This updates source only. It preserves all level assignments, bindings,
replacements, placements, object metadata and assets. New Lua files are
discovered. Generated `src/main.lua`, runtime `dist`, types and config are
excluded. Missing files do not delete editor sources. Accepted source updates
become the saved text, so Revert does not undo a confirmed import.

Project-root selection checks game identity when `library.json` or the full
package's `config/project.json` is present. A bare `src` folder has no game
identity; select the intended game yourself. Select only one project root.

## Distribute or update the common base

When definitions, behavior metadata or assets change, ZIP the library folder
with `library.json` at the ZIP root and choose **Import shared library**.

The library must target the selected game. Import validates manifest schemas,
safe paths, referenced files and native asset bytes before presenting changes.
New Lua files under `Data/Scripts/src/` are discovered even if not yet listed
in the manifest. Changes are matched by definition/behavior/parameter ID and
source/asset path. Identical content is ignored.

Review conflicts and select incoming versions intentionally. A definition
update affects all existing instances referencing its ID. Keep source and
definition changes together when export names change. Required missing sources
or assets prevent a partial definition import from applying. Deletions are
not inferred from absent library files or records.

Editable project asset attachments follow accepted object and runtime-asset
changes. Rejecting an unrelated object's changes does not restore its attached
asset record. When a matching asset revision already exists and authoring
sources were omitted, its existing source link is retained. Included sources
must contain their declared dependencies. Different revisions still require
explicit resolution or a fresh project; the import does not overwrite them.

While editable assets are being restored, the review cannot be applied twice
or dismissed. Unrelated workspace edits are retained when the merge completes.
If selected content or the active project/level changes during restoration,
review the import again. Desktop asset restoration is a separate project save;
if workspace application is interrupted afterward, those restored records may
remain available for a retry.

Existing module order is retained. Newly imported modules follow the library's
`moduleOrder`, followed by any remaining new sources. A merge does not reorder
existing modules; make shared initialization explicit rather than relying on
an import silently changing dispatch precedence.

Level-specific work stays intact. After importing, place new object types or
assign new behaviors as needed; existing instances use accepted definition/code
updates. Export another shared library to bring editor-side changes back into
your Git project, then review those changes in your IDE.

Libraries allow files up to 16 MiB and a 64 MiB source/asset total; the merged
workspace's asset budget is also checked. Lua-folder updates allow 1 MiB per
source and 16 MiB total. Native runtime budgets can be smaller; a successful
import is not a passed build or gameplay test.

## Choose the appropriate package

- **Shared library:** reusable base, merge/import review, no level records.
- **Lua folder update:** edited source only, with conflict review.
- **Object bundle:** existing lightweight object-definition sharing format.
- **Script package:** complete game scripting workspace backup, including all
  stored level records; importing replaces the workspace. Its generated hashes
  and manifests must match. Use folder updates for edited Lua rather than
  manually repacking a stale backup.
- **Extended level:** native terrain/texture plus generated scripting payload
  for playing the level in a scripting-enabled port.

## Current limits

The editor still owns one workspace per game, rather than multiple named pack
projects. Libraries are imported snapshots with stable IDs, not version-pinned
dependencies or automatically linked external files. Use Git tags/commits to
identify released library versions and backups to isolate unrelated projects.

Browser folder imports have no watcher or automatic disk write-back. Desktop
projects separately support opening an external editor and reloading saved Lua
changes while the workspace is clean. Neither workflow supplies three-way
merging, automatic deletion/rename migration or a headless pack build command.
The editor's build/test loop remains necessary; ZIP sharing alone is not live
IDE synchronization.
