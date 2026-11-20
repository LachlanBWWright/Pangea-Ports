local engine = require("engine")
local p = require("pangea")
local function spawn(x)
    local result = p.spawn.scriptedResult("box", {x=x,y=0,z=0}, {placement="world"})
    assert(result.ok)
    return result.primary
end
return {
    onLevelLoad = function()
        assert(engine.collisionLayer("players", 3).ok)
        assert(not engine.collisionLayer("enemies", 3).ok)
        local sensor = spawn(0)
        assert(engine.body(sensor, {mode="static",halfExtents={x=1,y=1,z=1},layer="sensor",mask=8,sensor=true}).ok)
        local moving = spawn(-10)
        assert(engine.body(moving, {mode="dynamic",gravityVector={x=0,y=0,z=0},layer="players",mask=0}).ok)
        assert(p.object.setVelocityResult(moving, {x=1000,y=0,z=0}).ok)
        assert(not engine.body(moving, {mode="dynamic",mask=65536}).ok)
        assert(engine.bodyInfo(moving).mask == 0, "Rejected configuration mutated actor")
    end,
    onFrame = function(context)
        local contacts, dropped = engine.contacts()
        assert(dropped == 0)
        if context.frameNum == 2 then
            assert(#contacts == 1 and contacts[1].phase == "enter" and contacts[1].sensor)
        end
        if context.frameNum == 3 then
            assert(#contacts == 1 and contacts[1].phase == "exit")
        end
    end,
}
