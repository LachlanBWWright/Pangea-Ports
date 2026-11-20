local p=require('pangea')
local engine=require('engine')
local actor,density
local heights={}
for z=0,16 do for x=0,16 do
  heights[#heights+1]=math.sin(x*.45)*math.cos(z*.4)*65
end end

return {onFrame=function(ctx)
  if not actor then
    assert(engine.terrain({samplesX=17,samplesZ=17,sizeX=1000,sizeZ=1000,chunkSize=500,cellsPerChunk=8,heights=heights}).ok)
    local id='box'
    if engine.assetPath~='' then local model=engine.model(engine.assetPath); assert(model.ok,model.message); id=model.id end
    local spawned=p.spawn.scriptedResult(id,{x=500,y=120,z=500},{placement='world'})
    assert(spawned.ok,spawned.message)
    actor=spawned.primary
    assert(p.object.setScaleResult(actor,id=='box' and 30 or 1).ok)
    density=8
  end
  density=engine.terrainInfo().cellsPerChunk
  local desired=engine.key('3') and 32 or engine.key('2') and 16 or engine.key('1') and 8 or density
  if desired~=density then
    local before=engine.height(337,419)
    assert(engine.density(desired).ok)
    assert(engine.height(337,419)==before,'render density changed collision heights')
    density=desired
  end
  local pos=p.object.position(actor)
  local dx=(engine.key('D') and 1 or 0)-(engine.key('A') and 1 or 0)
  local dz=(engine.key('S') and 1 or 0)-(engine.key('W') and 1 or 0)
  pos.x=math.max(15,math.min(985,pos.x+dx*180*ctx.deltaSeconds))
  pos.z=math.max(15,math.min(985,pos.z+dz*180*ctx.deltaSeconds))
  pos.y=assert(engine.height(pos.x,pos.z))+30
  assert(p.object.setPositionResult(actor,pos).ok)
  assert(engine.camera({x=pos.x+450,y=pos.y+450,z=pos.z+600},pos).ok)
  engine.title('Pangea Sandbox | Lua ground controller | WASD move | 1/2/3 terrain density: '..density)
  p.level.state().controller='ground'
end}
