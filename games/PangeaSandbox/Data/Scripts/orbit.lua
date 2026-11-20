local p=require('pangea')
local engine=require('engine')
local actor
return {onFrame=function(ctx)
  if not actor then
    local h={}
    for z=0,8 do for x=0,8 do h[#h+1]=(x-4)*(z-4)*3 end end
    assert(engine.terrain({samplesX=9,samplesZ=9,sizeX=1000,sizeZ=750,chunkSize=400,cellsPerChunk=16,heights=h}).ok)
    actor=assert(p.spawn.scripted('box',{x=500,y=100,z=375}))
    assert(p.object.setScaleResult(actor,40).ok)
  end
  local t=ctx.levelTimeSeconds
  local position={x=500+math.cos(t)*250,y=150+math.sin(t*2)*70,z=375+math.sin(t)*200}
  assert(p.object.setPositionResult(actor,position).ok)
  assert(p.object.setRotationResult(actor,{x=0,y=t,z=0}).ok)
  assert(engine.camera({x=1100,y=700,z=1200},{x=500,y=60,z=375}).ok)
  engine.title('Pangea Sandbox | Lua orbit controller | Same native executable')
  p.level.state().controller='orbit'
end}
