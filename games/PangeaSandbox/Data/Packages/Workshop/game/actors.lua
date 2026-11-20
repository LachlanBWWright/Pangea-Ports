local p=require('pangea')
local engine=require('engine')
local M={}
function M.spawn(x,y,z,color,size,mode)
  local result=p.spawn.scriptedResult('box',{x=x,y=y,z=z},{placement='world'})
  assert(result.ok,result.message)
  local actor=result.primary
  assert(engine.color(actor,color).ok)
  assert(engine.body(actor,{mode=mode or 'static',halfExtents=size,
    layer=mode and 'solid' or 'sensor',gravity=-700}).ok)
  return actor
end
function M.distance(a,b)
  local dx,dz=a.x-b.x,a.z-b.z
  return math.sqrt(dx*dx+dz*dz)
end
function M.remove(actor) assert(p.object.deleteResult(actor).ok) end
function M.velocity(actor,x,y,z)
  assert(p.object.setVelocityResult(actor,{x=x,y=y,z=z}).ok)
end
function M.position(actor,x,y,z)
  assert(p.object.setPositionResult(actor,{x=x,y=y,z=z}).ok)
end
function M.rotate(actor,angle)
  assert(p.object.setRotationResult(actor,{x=0,y=angle,z=0}).ok)
end
return M
