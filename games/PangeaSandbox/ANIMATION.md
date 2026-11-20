# Skeletal animation

Animation belongs to each actor. Reference models and materials remain immutable,
so two actors using the same BG3D or 3DMF can play different clips without changing
one another. CPU skinning produces private vertex/normal arrays; the renderer
draws those arrays directly on native OpenGL and WebGL. Actor removal, handle or
model generation changes, and scene teardown release animation allocations.

## Existing Pangea characters

Load the reference BG3D or 3DMF, spawn it, and attach its matching resource fork:

```lua
local engine = require('engine')
local p = require('pangea')
local character
return {
  onLevelStart = function()
    local model = engine.model('Assets/BrainAlien.bg3d')
    assert(model.ok, model.message)
    local spawned = p.spawn.scriptedResult(model.id, {x=0,y=0,z=0}, {placement='world'})
    assert(spawned.ok, spawned.message)
    character = spawned.primary
    local attached = engine.skeleton(character, 'Assets/BrainAlien.skeleton.rsrc')
    assert(attached.ok, attached.message)
    assert(engine.playAnimation(character, 1, {loop=true, speed=1, blend=.2}).ok)
  end
}
```

The loader reads version 1.0/1.1 `Hedr`, `Bone`, `BonP`, `BonN`, `RelP`, `NumK`,
and `KeyF` resources. It validates resource sizes, parent cycles, model/reference
point correspondence, finite transforms, joint indices and bounded counts before
publishing. It recognizes the old 3DMF point welding tolerance as well as the
later BG3D tolerance. Legacy duplicate keys are stably sorted and duplicate times
use the last authored pose. Negative and zero animated scales are supported;
bind scales must remain invertible. When legacy normal deduplication differs
from the normalized decoder, normals follow the vertex's owning bone.

Legacy keyframe ticks are converted at 30 ticks/second. Numeric clip indices are
one-based in Lua. Lua chooses looping and state changes; legacy game-specific
`Evnt` commands are not executed as native gameplay instructions.

## Authored clips

`engine.defineAnimation(actor, definition)` installs a Lua-defined rig and clips
on an existing model actor. `bones` contains bind transforms and `parent` (`0`
for a root; otherwise a one-based bone index). Transform fields `translation`,
`rotation` (XYZ radians), and `scale` default to zero, zero and one respectively.
`clips` contains `{name, duration, tracks}`. Each bone's track is an ordered array
of `{time, translation?, rotation?, scale?, easing?}`; times are seconds, easing
is `0` linear, `1` ease both ends, `2` ease in, or `3` ease out. Empty tracks hold
the bind pose. Optional `joints` assigns one bone index per vertex in mesh order;
omitting it binds every vertex to bone one. Bind transforms are removed before
posed hierarchy transforms, so authored clips deform the original geometry.

`engine.playAnimation(actor, clip, {loop=true, speed=1, blend=0})` starts a clip.
Blending snapshots the current pose and crossfades over the requested seconds.
`engine.stopAnimation(actor)` freezes the current pose. `engine.animationInfo`
returns playback time, clip, playing/loop/speed, bone count, and clip names and
durations; stale handles return nil. A failed definition leaves the old rig and
playback intact. Simulation pause freezes animation with other world updates.

Limits: 64 bones, 64 clips, 256 keys per bone track, 65,536 keys per authored rig,
65,536 bound vertices (16,384 when decoding legacy skeleton reference geometry),
and 64 MiB total attached animation CPU storage. This implements the original
Pangea rigid bone assignment; weighted multi-bone influences are not represented
by the legacy format.

`Tests/animation.c` checks interpolation, hierarchy skinning, independent players,
blending, looping, completion, invalid definitions, and reference immutability.
`Tests/animation_corpus.cmake` samples every clip of every bundled game skeleton
against real BG3D/3DMF reference vertices. Static-only authored clips are valid;
the synthetic test separately proves that animation changes rendered positions.
