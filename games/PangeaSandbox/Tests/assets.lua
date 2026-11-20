local p=require('pangea')
local engine=require('engine')
local function near(a,b) assert(math.abs(a-b)<.02,'transformed group bounds disagree') end
return {onLevelStart=function()
  local model=engine.model(engine.assetPath)
  assert(model.ok,model.message)
  assert(#model.groups>0 and model.id==model.groups[1].id)
  for _,group in ipairs(model.groups) do
    local spawned=p.spawn.scriptedResult(group.id,{x=100,y=200,z=300},{placement='world'})
    assert(spawned.ok,spawned.message)
    local actor=spawned.primary
    assert(p.object.setScaleResult(actor,2).ok)
    assert(p.object.setRotationResult(actor,{x=0,y=math.pi/2,z=0}).ok)
    local bounds=assert(p.object.bounds(actor))
    near(bounds.min.x,100+group.min.z*2); near(bounds.max.x,100+group.max.z*2)
    near(bounds.min.y,200+group.min.y*2); near(bounds.max.y,200+group.max.y*2)
    near(bounds.min.z,300-group.max.x*2); near(bounds.max.z,300-group.min.x*2)
    assert(p.object.deleteResult(actor).ok)
    assert(not p.object.exists(actor))
  end
  local invalid=p.spawn.scriptedResult('model:0:511',{x=0,y=0,z=0},{placement='world'})
  assert(not invalid.ok,'missing model group was accepted')
  local live=p.spawn.scriptedResult(model.id,{x=0,y=0,z=0},{placement='world'})
  assert(live.ok and not engine.releaseModel(model.id).ok,'live model was released')
  assert(p.object.deleteResult(live.primary).ok)
  assert(engine.releaseModel(model.id).ok)
  assert(not p.spawn.scriptedResult(model.id,{x=0,y=0,z=0},{placement='world'}).ok,'released model ID was accepted')
  for i=1,20 do
    local next=engine.model(engine.assetPath)
    assert(next.ok,next.message)
    assert(next.id~=model.id,'reused slot accepted stale model ID')
    assert(engine.releaseModel(next.id).ok)
  end
end}
