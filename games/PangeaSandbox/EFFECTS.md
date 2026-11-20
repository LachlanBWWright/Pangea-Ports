# Particle emitters and instance materials

These APIs are generic engine facilities. Emitters advance on the package's fixed
simulation tick and freeze with `engine.pause(true)`. Scripts choose all positions,
velocities, colours and gameplay triggers.

```lua
local engine = require("engine")
local dust
return {
  onLevelLoad = function()
    dust = assert(engine.emitter({
      position = {x=100,y=20,z=100},
      velocity = {x=0,y=30,z=0},
      spread = {x=20,y=10,z=20},
      acceleration = {x=0,y=-40,z=0},
      color = {r=1,g=.7,b=.2,a=.8},
      lifetime = 1.5, size = 12, rate = 8, seed = 42,
    }))
    assert(engine.burst(dust, 24).ok)
  end,
  onLevelUnload = function()
    engine.stopEmitter(dust)
  end,
}
```

`engine.emitter(config)` returns `{id, generation}`, or `nil, message` on invalid
input or exhausted capacity. Omitted vectors default to zero, colour to white,
size to 8, lifetime to 1 second, rate to zero and seed to 1. `spread` gives the
nonnegative independent uniform velocity deviation on each axis. An optional
`owner` actor handle makes `position` an offset from that actor at emission time.
Already emitted particles remain in world space. Deleting the owner removes its
emitter and particles at the next simulation tick. Disabled owners retain effects.

`engine.burst(handle, count)` emits an integer number immediately and returns an
operation result `{ok, message}`. It rejects a burst atomically if capacity cannot
hold the complete burst. `engine.stopEmitter(handle)` immediately removes both
emitter and particles and invalidates the handle. A zero-rate emitter remains
available for repeated bursts until explicitly stopped or its scene ends.
`engine.emitterInfo(handle)` returns `{alive, spawned, emitting}` or `nil` for a
stale handle. `emitting` means its continuous rate is positive. `spawned` counts
successful emissions over the emitter's lifetime, including expired particles.

Each scene has at most 32 emitters and 2048 particles. Each emitter allows a rate
of 0–1000 particles/second, lifetime greater than zero through 60 seconds, size
greater than zero through 10000 world units, velocity/spread/acceleration channels
bounded to 100000 and positions bounded to 10000000. Colour channels are 0–1.
The 32-bit seed controls a local deterministic PRNG, with zero mapped to 1;
identical seeds, configurations and tick histories produce identical particles.
Continuous emission drops emissions when full instead of accumulating an
unbounded backlog. Scene teardown clears effects; generation IDs survive reset
so old handles cannot control a reused slot.

Rendering uses camera-facing square billboards, linear lifetime alpha fading,
depth testing without depth writes, and a stable far-to-near alpha pass. The pool
and draw scratch storage are fixed in size; no per-particle native objects,
textures, callbacks or heap allocations are created. Billboards are untextured
and use the shared native/WebGL compatibility renderer.

`engine.material(actor, {tint={r,g,b,a}, unlit=true})` changes a primitive or model
instance without mutating its shared asset. Both fields are optional and validated
before publication. `tint` multiplies imported vertex colours; `unlit` renders
without scene lighting. Existing `engine.color` and object opacity operations
update the same instance tint. There are no implied emissive, additional texture
layer, or imported material mutation semantics.

All mutating operations require a runtime callback. Emitter handle reads are
allowed during module evaluation, but creating effects while staging a module is
rejected so validation cannot leak effects into the active scene.
