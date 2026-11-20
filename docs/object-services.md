# Shared object services

These APIs use generation-checked handles in all eight games. Query the actual
object with `pangea.object.capabilities(handle)`; a supported operation still
requires valid arguments, authority and the correct lifecycle phase.

## Spawning and geometry

`spawn.nativeResult` and `spawn.scriptedResult` return `ok`, `code`, `reason`,
`message` and a successful `primary` handle. Invalid arguments return structured
failure. `options.placement` selects:

- `native` (default): retain the engine constructor's placement rules.
- `world`: apply the supplied world coordinates after construction.
- `ground`: sample terrain and align the bottom of the object's collision box.

Explicit placement failures remove the newly created object. Ground placement
is unsupported where terrain sampling or collision geometry is unavailable,
including Mighty Mike's tile-based world. Legacy handle-returning spawn APIs
also honor an explicitly supplied placement option.

`object.geometry` returns collision `min` and `max` relative to the object origin
and a `groundOffset`. Geometry is queried from a live object: native constructor
collision dimensions cannot generally be known before spawning. `object.animations`
enumerates actual skeleton indices and authored names when present. Native
animations without authored names remain numeric; Mighty Mike does not expose
skeleton animation enumeration.

`moveKinematic` distinguishes successful collision queries from completed
movement: inspect `completed`, `blocked`, `appliedDelta`, `position` and `contacts`.
Blocking is not a query failure. Collision sweeps are not pathfinding.
Successful moves publish actual frame displacement as native velocity, including
multiple moves in one frame. Velocity stops on the next frame without movement
or when a control lease is released. Native collision history remains intact so
supported moving-platform physics can carry riders.

## Borrowing control

`object.acquireControl(handle)` returns a `ControlLeaseResult` with a numeric
token. One lease can exist per live object; attachments and conflicting claims
are rejected. It captures previous controller ownership and supported opacity.
`object.hasControl(handle, token)` checks whether a token is still current.
`object.releaseControl(handle, token)` restores captured state, rejecting stale
tokens. A lease is bound to its object's generation. Leases owned by an object
are released on checkpoint reset/destruction; runtime retirement restores native
objects before clearing script control.

Opacity read/write is implemented by Otto Matic, Bugdom, Bugdom 2, Nanosaur,
Nanosaur 2, Cro-Mag Rally and Billy Frontier. Mighty Mike explicitly reports no
opacity capability; control leases still work there without an opacity snapshot.

## Resource groups and sequences

`local group, status = pangea.resources.create({owner=handle})` creates a bounded
resource group. The owner defaults to the current object callback, otherwise
level scope. The same library is available through `require("pangea.resources")`.

- `group:track(handle)` owns an object's cleanup.
- `group:control(handle)` owns a control lease.
- `group:every(seconds, callback)` and `group:task(callback)` own scheduled work.
- `group:sequence(steps, onComplete)` runs coroutine steps in an owned task.
- `group:watch(handle, {onDeath=..., onRemoved=...})` observes lifecycle changes
  from queued native notices at the next frame boundary. Death and immediate
  deletion produce separate ordered callbacks. The second argument includes
  `reason`: `killed`, `streamed-out`, `reset`, `script-deleted` or `unknown`.
  Removal alone does not imply death. Queue overflow stops scripting explicitly.
- `group:hud(handle)` owns a HUD message or objective.
- `group:on(name, callback)` owns an event subscription.
- `group:off(subscription)` unsubscribes and prunes inactive subscriptions;
  direct `events.off` calls are also pruned before the next group subscription.
  `events.on` and `events.once` return `id, result`, or `nil, result` for invalid
  input or exhausted capacity. `events.isActive(id)` checks either kind.
  Timer creation (`time.after`, `time.every`) and `task.start` use the same
  `id, result` convention. Groups forward those failures. Errors inside a task
  callback still propagate normally; capacity rejection does not run it.
- `group:livingCount()` counts known living combatants and reports unavailable
  lifecycle state explicitly.
- `group:clear()` cancels work, restores leases and deletes tracked objects.
  Failed native releases remain tracked for a subsequent cleanup attempt.

Groups clear on owner destruction, checkpoint reset, level unload and runtime
retirement. `keepOnOwnerDestroy=true` explicitly releases automatic creator-child
ownership for tracked script-created objects so they survive that owner; native
level cleanup still removes them. This policy does not retain work across a
checkpoint reset. Completed/deleted resources are pruned before capacity checks.
Use `scope="level"` to create level-owned work even inside an object callback.
`checkpoint="clear"` is the default; `checkpoint="retain"` retains the group
across checkpoint cleanup. Native object resets can still invalidate individual
handles and control leases. Level unload and runtime retirement always clear it.

`pangea.level.state()` returns mutable inspectable encounter state without a
decorative root object. `level.captureCheckpoint()` and `level.restoreCheckpoint()`
explicitly capture and restore serializable state in place. Restoring state does
not respawn actors or recreate native resources. The live inspector shows level
state and level-owned timers, tasks and subscriptions separately from objects.
Capture returns a `CommandResult`: check `.ok` before treating progress as saved.
Failures identify the field path, preserve the last successful snapshot, and
reject unsupported values, nonfinite numbers, cycles, more than eight table
levels or more than 4096 copied values (including keys). Object capture retains
its boolean return and now reports failed copies accurately.

`resources.fade` and `resources.move` are coroutine steps for owned tasks or
sequences. They use level time and normal native commands, returning failures
and blocked movement to their caller. Fade does not implicitly acquire control:
use `group:control` when cancelling should restore prior rendering state.

## Lifecycle and player identity

`player.get(playerNum).object` identifies that exact player's registered actor.
It is absent when the current mode has no physical player object.
`player.list({kind="localHuman"})` selects active local humans. Other filters
are `all`, `human` and `ai`. Snapshots expose `human`, `ai`, `localPlayer` and
`viewport`; Cro-Mag uses native computer/local-machine/split-pane identity.

Subscribe to `player.carried`, `player.dropped`, `player.delivered`,
`player.mounted` and `player.dismounted` through `group:on`. Notices include
`playerNum` and `object`, whose generation can already be stale when delivered.
Relationship snapshots provide changes across all adapters; native egg/flag
transitions retain immediate carry/drop/delivery changes. Delivery fires at
native completion, including Otto's asynchronous human rescue. Existing pickup
callbacks retain their meaning: Nanosaur's egg pickup hook is still delivery.
Native interaction and lifecycle notices are dispatched in queue order. An
ordinary subscriber or watcher error is diagnosed after the remaining callbacks
run. Instruction exhaustion still interrupts execution; remaining resource
notices are retained for a later frame if the runtime remains enabled. A failed
callback is not retried. Event subscribers stop when the budget is exhausted.

`object.lifeState` returns `alive`, `dead`, `unknown`, or `removed`. It uses native
player death state, combatant health and explicit native death markers, allowing
death animations to remain present without counting as living enemies. Unknown
health/lifecycle support is never treated as proof of death. Native adapters must
mark direct death transitions that leave a corpse without reducing health; setting
positive health explicitly clears the shared death marker.

## Placement, crossings and combat

`spatial.findGround(candidates, options)` checks at most 64 candidates. Options
include `halfExtents`, `dry`, `minNormalY`, `maxHeightDifference`, `elevation`, `category` and
`ignore`. It samples nine terrain points across the footprint and checks native
object/static geometry clearance. Unavailable queries fail; no candidate returns
`no-placement`. `elevation` checks clearance above the sampled ground, allowing
floating platforms to clear low fences. Terrain sampling is a bounded placement
test, not a route solver.

`spatial.crossing(previous, current, shape)` detects swept entry into a sphere,
box, or directed circular checkpoint. It returns `crossed`, the first `fraction`
and intersection position. Checkpoints take `center`, `normal`, `radius` and
optional `twoSided`. Scripts choose when to discard prior positions after teleports.

Scripted `enemy` collision presets use shared damage handling instead of native
skeleton-specific death functions. Native hits pass through `onWeaponHit`; return
`applyDamage=false` to reject a hit or `damage` to change it. `attackKind` is named
and `combat.attacks()` lists the selected game's supported native families.
`combat.apply(target, damage, attribution)` returns actual `appliedDamage` and `dead`, emits
damage-applied notification, marks death, and disables corpse collision. Lua
decides when to remove the corpse. It does not replace native enemy AI/damage.
Optional attribution supplies `source` (a live object), `playerNum` (an active
player or -1), and `attackKind` (`projectile`, `melee`, `rolling`, `area`,
`particle`, `native-hit` or `scripted`). Invalid attribution rejects damage
before mutation. Damage notifications preserve this information; omitted
attribution uses no source, player -1 and `scripted`. Native weapon interception
also carries its attack kind into `onDamageApplied`.
Zero applied damage does not emit a damage-applied notification. Native hits on
dead scripted enemies do not invoke combat hooks again. Cro-Mag projectile
notifications identify their throwing player when that native player is live.
Cro-Mag intercepts bomb, Roman candle, bottle rocket and torpedo impacts against
scripted enemy targets; its native car damage and non-damaging traps keep their
original rules. Bugdom's rolling-alarm rule remains Lua.

`spawn.catalog()` lists semantic native aliases and dependency descriptions.
`spawn.canSpawn(id)` checks the current native constructor and declared actor
and static model requirements without creating anything. `spawnable=false` reports a known missing
constructor, level, skeleton or model; `true` means declared requirements passed; `nil`
means additional assets remain unverified. A successful preflight does not promise
that position/parameters, native population limits or constructor side effects
will accept a later spawn. Numeric IDs remain compatible; samples use named IDs.

Rejected commands have a separate inspector counter/location/message and never
overwrite the latest callback exception or budget failure.
