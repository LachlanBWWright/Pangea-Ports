local p=require('pangea')
local first,second,replacement
local updates,destroyed={},0
local phase='new'
local function spawn(x)
  local result=p.spawn.scriptedResult('box',{x=x,y=0,z=0},{placement='world'})
  assert(result.ok,result.message)
  return result.primary
end
return {
  onGameStart=function() assert(phase=='new'); phase='game' end,
  onLevelLoad=function() assert(phase=='game'); phase='loaded' end,
  onLevelStart=function() assert(phase=='loaded'); phase='running' end,
  onLevelUnload=function() assert(phase=='running'); phase='unloaded' end,
  onGameShutdown=function() assert(phase=='unloaded' and destroyed==4); phase='stopped' end,
  onFrame=function(ctx)
    assert(phase=='running')
    if ctx.frameNum==1 then first=spawn(10); second=spawn(20) end
    if ctx.frameNum==2 then
      assert(updates[first.id]==1,'first actor update was not dispatched')
      assert(not p.object.exists(second),'deleted actor retained a live handle')
      assert(replacement and not updates[replacement.id],'replacement was updated through a stale snapshot')
      assert(p.object.setActiveResult(first,false).ok)
      assert(not p.object.active(first))
    end
    if ctx.frameNum==3 then
      assert(updates[first.id]==1,'disabled actor continued updating')
      assert(updates[replacement.id]==1,'replacement never received its update')
      assert(p.object.setActiveResult(first,true).ok)
      assert(p.object.deleteResult(first).ok)
      assert(not p.object.exists(first) and not p.object.exists(replacement),'owned actor survived parent deletion')
      assert(destroyed==3,'destroy callbacks were skipped')
    end
    if ctx.frameNum==4 then
      local fresh=spawn(40)
      assert(not p.object.exists(first) and p.object.exists(fresh),'slot reuse revived a stale handle')
      assert(p.object.setVelocityResult(fresh,{x=60,y=0,z=0}).ok)
      replacement=fresh
    end
    if ctx.frameNum==5 then
      assert(math.abs(p.object.position(replacement).x-41)<.001,'host velocity integration failed')
    end
  end,
  onObjectFrame=function(ctx)
    if ctx.event=='destroy' then destroyed=destroyed+1; return end
    if ctx.event~='update' then return end
    updates[ctx.object.id]=(updates[ctx.object.id] or 0)+1
    if ctx.frameNum==1 and ctx.object.id==first.id then
      assert(p.object.setPositionOffsetResult(first,{x=0,y=25,z=0}).ok)
      assert(p.object.position(first).y==0,'visual offset changed authoritative position')
      assert(p.object.deleteResult(second).ok)
      replacement=spawn(30)
    end
  end,
}
