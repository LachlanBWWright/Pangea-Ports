# Static model collision

Imported BG3D and 3DMF model groups can supply their actual triangles to the
engine's continuous box sweep and raycast APIs. Materials, textures and winding
do not affect collision; triangles are double-sided.

```lua
local p = require('pangea')
local engine = require('engine')

local model = engine.model('Data/Models/bridge.bg3d')
assert(model.ok, model.message)
local placed = p.spawn.scriptedResult(model.id,
  {x = 400, y = 50, z = 400}, {placement = 'world'})
assert(placed.ok, placed.message)
assert(engine.meshCollider(placed.primary, {enabled = true}).ok)
```

Enabling a mesh collider makes the actor static, enables collision and clears
its velocity and gravity. Body configuration rejects dynamic and kinematic modes
while mesh collision is enabled. Position, rotation and uniform scale still
transform the collider, including mirrored scale. The transform follows the
renderer: scale, X rotation, Y rotation, Z rotation, then translation.

The existing collision category controls apply. `solid` and `world` include
solid mesh actors; named sensor categories retain their masks. Ignore handles,
disabled actors and disabled collision retain their normal meanings. A hit
reports the owning actor and `surface = 'object'`. Grounding uses the actual
triangle normal, allowing slopes rather than treating every model as a box.

`engine.meshCollider(actor, {enabled = false})` returns the actor to box collision
without changing its current body settings. Delete model actors before releasing
their model asset. Stale actor and asset generations cannot query reused meshes.

The scene permits at most 131072 attached collision triangles, counted across
instances. Attachment fails without changing the actor when that budget would
be exceeded. Queries use the actor's transformed model bounds for broadphase,
then triangle bounds and continuous separating-axis intersection. No mesh or
transformed vertex allocations occur during queries. Highly detailed rendering
models should use a separate, simpler model group for collision.

Visual offsets returned by object frame callbacks do not move physics. Meshes
are static collision geometry; they are not a deforming or animated body solver.
The ordinary dynamic body remains an axis-aligned box swept against those
triangles. Changing a static collider's position is immediate and does not sweep
the collider into other bodies.

`Tests/mesh_collision.c` covers continuous high-speed contact, slope normals,
rotated walls, instance transforms, layers, ignored and disabled actors, asset
generation checks and release ownership. With the optional real asset corpus it
also queries every group in a real Nanosaur 2 BG3D and Bugdom 1 3DMF.
`Tests/mesh_collision.lua` covers the scripting boundary and body-mode rules.
