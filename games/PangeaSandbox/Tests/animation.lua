local p = require('pangea')
local engine = require('engine')
local actor
local frame = 0
local function result(value) assert(value.ok, value.message); return value end
return {
  onLevelStart = function()
    local model = result(engine.model(engine.assetPath))
    actor = result(p.spawn.scriptedResult(model.id, {x=0,y=0,z=0}, {placement='world'})).primary
    assert(not engine.playAnimation(actor,1).ok)
    result(engine.defineAnimation(actor, {
      bones={{parent=0}},
      clips={{name='sway',duration=1,tracks={
        {{time=0},{time=1,translation={x=100,y=0,z=0},rotation={x=0,y=1,z=0}}}
      }}}
    }))
    local info = assert(engine.animationInfo(actor))
    assert(info.bones==1 and #info.clips==1 and info.clips[1].name=='sway')
    assert(not engine.playAnimation(actor,0).ok)
    assert(not engine.playAnimation(actor,1,{speed=-1}).ok)
    assert(not engine.playAnimation(actor,1,{morph='yes'}).ok)
    assert(not engine.defineAnimation(actor,{bones={{parent=1}},clips={}}).ok)
    assert(engine.animationInfo(actor).clips[1].name=='sway')
    result(engine.playAnimation(actor,1,{loop=false,speed=2,blend=.1}))
  end,
  onFrame = function()
    frame=frame+1
    if frame==2 then
      local info=assert(engine.animationInfo(actor))
      assert(info.playing and info.clip==1 and info.time>0)
      result(engine.stopAnimation(actor))
      assert(not engine.animationInfo(actor).playing)
      result(p.object.deleteResult(actor))
      assert(engine.animationInfo(actor)==nil)
      assert(not engine.playAnimation(actor,1).ok)
    end
  end
}
