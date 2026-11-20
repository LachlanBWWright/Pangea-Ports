local p=require('pangea')
local actor,step
return {onFrame=function(ctx)
  step=step or ctx.deltaSeconds
  assert(ctx.deltaSeconds==step,'simulation timestep changed')
  assert(math.abs(ctx.levelTimeSeconds-ctx.frameNum*step)<.001,'simulation clock drifted')
  if not actor then
    local result=p.spawn.scriptedResult('box',{x=0,y=0,z=0},{placement='world'})
    assert(result.ok,result.message)
    actor=result.primary
    assert(p.object.setVelocityResult(actor,{x=60,y=0,z=0}).ok)
  end
  local expected=(ctx.frameNum-1)*step*60
  assert(math.abs(p.object.position(actor).x-expected)<.02,'motion disagrees with simulation time')
end}
