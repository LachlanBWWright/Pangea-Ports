local engine=require('engine')
local p=require('pangea')
assert(engine.version==1 and #p.game.supportedHooks==7)
local config={samplesX=2,samplesZ=2,sizeX=500,sizeZ=500,chunkSize=500,cellsPerChunk=8,heights={0,0,0,0}}
assert(not engine.terrain(config).ok,'module evaluation mutated native state')
assert(engine.terrainInfo().chunks==0)
return {onFrame=function(ctx)
  if ctx.frameNum~=1 then return end
  assert(engine.terrain(config).ok)
  assert(not engine.density(257).ok and engine.terrainInfo().cellsPerChunk==8)
  config.heights[1]=0/0
  assert(not engine.terrain(config).ok and engine.height(0,0)==0)
  assert(not engine.resources('../../private.rsrc').ok)
end}
