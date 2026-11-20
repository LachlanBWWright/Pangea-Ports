local p=require('pangea')
local e=require('engine')
local actor,checkpoint,phase
local owned,retiring,retiredDestroyCount
local function exists(handle) return p.object.exists(handle) end
local function replace(result,old)
  assert(result.ok,result.message)
  local handle=result.handleMap[old.id..':'..old.generation]
  assert(handle and exists(handle) and not exists(old),'checkpoint revived an old actor handle')
  return handle
end
return {
  onGameStart=function() phase=0; retiredDestroyCount=0 end,
  onLevelLoad=function()
    actor=p.spawn.scriptedResult('box',{x=90,y=75,z=20},{placement='world'}).primary
    assert(actor)
    assert(e.body(actor,{mode='kinematic',halfExtents={x=2,y=3,z=4},collision=false}).ok)
    assert(e.color(actor,{r=.1,g=.2,b=.3,a=.4}).ok)
  end,
  onFrame=function()
    phase=phase+1
    if phase==1 then
      local cyclic={}; cyclic.self=cyclic
      assert(e.snapshot(cyclic)==nil,'cyclic controller state accepted')
      assert(e.snapshot({callback=function() end})==nil,'closure controller state accepted')
      assert(e.snapshot({bad=0/0})==nil,'NaN controller state accepted')
      checkpoint=assert(e.snapshot({score=7,player=actor,items={'first','second'}}))
      assert(p.object.setPositionResult(actor,{x=10,y=10,z=10}).ok)
      local invalid=e.restore('{"version":1}')
      assert(not invalid.ok and exists(actor),'invalid snapshot mutated live world')
    elseif phase==2 then
      assert(owned and exists(owned),'owned replacement fixture was not created')
      retiring=true
      local result=e.restore(checkpoint)
      retiring=false
      assert(retiredDestroyCount==0,'checkpoint retirement invoked child destroy scripts')
      assert(not exists(owned),'checkpoint retirement leaked an owned child')
      actor=replace(result,actor)
      assert(result.controllerState.score==7 and result.controllerState.items[2]=='second')
      assert(math.abs(p.object.position(actor).x-90)<.001)
      assert(math.abs(p.object.opacity(actor)-.4)<.001)
      assert(e.bodyInfo(actor).mode=='kinematic')
      assert(e.saveSnapshot('snapshot.test',{score=9,player=actor}).ok)
      assert(p.object.deleteResult(actor).ok)
    elseif phase==3 then
      local result=e.loadSnapshot('snapshot.test')
      actor=replace(result,actor)
      assert(result.controllerState.score==9)
      assert(not e.loadSnapshot('../escape').ok)
      assert(not e.loadSnapshot('missing').ok)
    end
  end,
  onObjectFrame=function(ctx)
    if ctx.event=='destroy' and retiring then retiredDestroyCount=retiredDestroyCount+1 end
    if ctx.event=='update' and phase==1 and not owned and ctx.object.id==actor.id then
      owned=p.spawn.scriptedResult('box',{x=5,y=5,z=5},{placement='world'}).primary
      assert(owned)
    end
  end,
  onGameShutdown=function() assert(phase>=3,'snapshot fixture did not complete') end,
}
