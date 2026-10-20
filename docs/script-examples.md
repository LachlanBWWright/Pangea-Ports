# Lua examples

Production scripts use Lua 5.4. Check [game support](script-game-matrix.md)
and adapter-specific domains before using native actions.

## Level startup and a delayed message

Place this in the editor's `Data/Scripts/src/user.lua` for an adventure game.
Use `onAreaStart` for Billy Frontier/Mighty Mike or `onRaceStart` for Cro-Mag.

```lua
local pangea = require("pangea")
pangea.api.requireVersion(1, 1)

return {
  onLevelStart = function(ctx)
    pangea.log.info("Loaded level " .. tostring(ctx.levelNum))
    pangea.time.after(1, function()
      local result = pangea.ui.message("Explore the level")
      if not result.ok then pangea.log.warn(result.message) end
    end)
  end,
}
```

This timer is created in a level callback, not an object callback; explicitly
cancel it if its scope ends before it fires. Keep native mutations inside
callbacks because reload stages modules under mutation guards.

## Discover the current adapter

Static reference entries describe the contract. At runtime, discover the active
adapter's capabilities, player operations and writable state domains instead
of copying identifiers from another game. Use this startup handler for an
adventure game; substitute `onAreaStart` or `onRaceStart` for area/race games.

```lua
local pangea = require("pangea")
local module = {}

function module.onLevelStart(ctx)
  for name, value in pairs(pangea.api.capabilities()) do
    pangea.log.info(name .. " = " .. tostring(value))
  end
  for _, action in ipairs(pangea.player.actions()) do
    pangea.log.info("Player operation: " .. action)
  end
  for _, field in ipairs(pangea.player.stateFields()) do
    pangea.log.info(field.key .. ": " .. field.type
      .. ", writable=" .. tostring(field.writable)
      .. ", range=" .. tostring(field.min) .. ".." .. tostring(field.max))
  end
end

return module
```

An advertised operation may still reject a particular actor, state or mode;
inspect its structured result. Call `pangea.input.get(0)` during the game's
frame hook to discover the first player's semantic `actions` keys when input
is available. `pangea.world.categories()` lists collision query categories.
Run discovery once when needed, rather than logging large tables every frame.

## Custom object behavior

For a definition with `exportName="beacon"`, its source module can return:

```lua
local pangea = require("pangea")
local beacon = {}

function beacon.onSpawn(self, ctx)
  local state = pangea.object.state(self.handle)
  state.startedAt = ctx.levelTimeSeconds
end

function beacon.onUpdate(self, ctx)
  local state = pangea.object.state(self.handle)
  local elapsed = ctx.levelTimeSeconds - (state.startedAt or ctx.levelTimeSeconds)
  local result = pangea.object.setPositionOffsetResult(self.handle, {
    x = 0, y = math.sin(elapsed * 4) * 16, z = 0,
  })
  if not result.ok then pangea.log.warn(result.message) end
end

return { beacon = beacon }
```

The editor dispatcher must export the same `beacon` field, and runtime config
must register the definition's ID. Configure a supported visual or the object
remains invisible. Place it from Items, or call
`pangea.spawn.scripted("custom.beacon", {x=100,y=200,z=300})` in a start hook
after registering that ID. Mighty Mike uses planar coordinates; do not reuse
a 3D game's vertical bobbing assumptions there.

`self` is recreated for routing. Put persistent instance values in
`pangea.object.state(handle)`, not on `self` or in a module-global table shared
by every instance. See [lifecycle rules](scripting-runtime.md#custom-objects-and-lifetime)
before relying on state after deactivation, streaming or checkpoint reset.

## Observe native item spawning without suppressing it

```lua
local pangea = require("pangea")
return {
  onTerrainItem = function(ctx)
    pangea.log.info("Native item type " .. tostring(ctx.itemType))
    return { handled = false }
  end,
}
```

For a selected-item binding the editor adds a signature predicate; this example
deliberately observes every terrain item. Use `onSplineItem` or `onMapItem`
only on supported games. Return `handled=true` only when the replacement
actually succeeded, and understand `markInUse` before changing streaming
bookkeeping. Native item byte parameters are `ctx.params[1]` through `[4]`.

## Explicit native controller ownership

```lua
local pangea = require("pangea")
local function claimActor(handle)
  if not pangea.object.exists(handle) then return false end
  local result = pangea.object.setScriptControlledResult(handle, true)
  if not result.ok then pangea.log.warn(result.message) end
  return result.ok
end

return { claimActor = claimActor }
```

This helper does not find a target or supply replacement movement. Pass a live
eligible handle from a callback, then implement movement/collision behavior.
Rendering/animation remain active. Restore ownership explicitly when finished;
taking an object's controller does not claim the level's rules.

## Versioned scalar persistence

```lua
local pangea = require("pangea")
local function recordVisit()
  local visits = pangea.persistence.get("example.visits", 1) or 0
  local saved = pangea.persistence.set("example.visits", 1, visits + 1)
  if not saved then pangea.log.warn("Could not save visit count") end
end

return { onLevelStart = recordVisit }
```

Changing the version makes previous values unavailable through this lookup.
Persistence accepts scalars, not handles, arbitrary tables or complete scenes.

## More complete patterns

- [Presentation and dialogue](lua-scripting.md#game-presentation) includes
  `onDialogueResult` and local-player targeting.
- [Gameplay services](lua-scripting.md#gameplay-services-and-controller-ownership)
  covers carrying, delivery, input, queries and per-game operations.
- `scriptWorkspaceStateRuntime.ts` contains editor sample templates;
  `tests/test_game_script_samples.c` constructs inline Lua fixtures for all
  eight game identities against stubbed native services. Those tests do not
  load or verify every shipped game script or native level.
- `.ts` examples and `shared/script-types` are historical fixtures, not an
  alternative production script language.
