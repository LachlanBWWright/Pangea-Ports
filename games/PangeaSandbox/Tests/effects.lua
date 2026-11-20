local engine = require("engine")
local p = require("pangea")
assert(engine.emitter({}) == nil, "staging created a live emitter")
local emitter
local owned
return {
    onLevelLoad = function()
        local invalid = engine.emitter({rate = -1})
        assert(invalid == nil)
        emitter = assert(engine.emitter({velocity={x=1,y=2,z=3}, spread={x=1,y=1,z=1}, seed=42, lifetime=0.01}))
        assert(engine.burst(emitter, 4).ok)
        assert(engine.emitterInfo(emitter).alive == 4)
        assert(not engine.burst(emitter, 2049).ok)
        assert(not engine.burst({id=1,generation=0}, 1).ok)
        local actor = p.spawn.scriptedResult("box", {x=0,y=0,z=0}, {placement="world"}).primary
        assert(engine.material(actor, {tint={r=.5,g=.4,b=.3,a=.2},unlit=true}).ok)
        assert(not engine.material(actor, {unlit="yes"}).ok)
        owned = assert(engine.emitter({owner=actor}))
        assert(engine.burst(owned, 2).ok)
        assert(p.object.deleteResult(actor).ok)
    end,
    onFrame = function(ctx)
        if ctx.frameNum == 1 then return end
        assert(engine.emitterInfo(owned) == nil, "deleted owner retained emitter")
        assert(engine.emitterInfo(emitter).alive == 0)
        assert(engine.stopEmitter(emitter).ok)
        assert(engine.emitterInfo(emitter) == nil)
        emitter = assert(engine.emitter({lifetime=0.001}))
    end,
}
