local engine=require('engine')
local mechanics=require('mechanics')
local geometry=require('world.geometry')
local M={}
function M.placements(world,mapPixels)
  local size=engine.terrainInfo()
  for index=1,math.min(8,#world.items) do
    local source=world.items[index]
    local x,z=source.x*world.worldTileSize/mapPixels,source.z*world.worldTileSize/mapPixels
    if x>=0 and z>=0 and x<=size.sizeX and z<=size.sizeZ then
      mechanics.spawn('box',{x=x,y=assert(engine.height(x,z))+10,z=z})
    end
  end
end
function M.route(world,mapPixels)
  local routes=world.decoded.SpPt or world.decoded.PaPt
  if not routes then return nil end
  for _,points in pairs(routes) do
    if #points>1 then
      local scaled={}
      for index,point in ipairs(points) do scaled[index]={x=point.x*world.worldTileSize/mapPixels,z=point.z*world.worldTileSize/mapPixels} end
      return scaled
    end
  end
end
function M.follow(state,dt)
  if not state.route then return end
  state.routeTime=(state.routeTime or 0)+dt*30
  local first=math.floor(state.routeTime)%#state.route+1
  local second=first%#state.route+1
  local a,b=state.route[first],state.route[second]
  local fraction=state.routeTime%1
  local x=a.x+(b.x-a.x)*fraction
  local z=a.z+(b.z-a.z)*fraction
  local y=engine.height(x,z)
  if y then
    local previous=state.lastCarrier
    mechanics.position(state.carrier,{x=x,y=y+60,z=z})
    if previous and (previous.x-x)^2+(previous.z-z)^2>.01 then state.pathMoved=true end
    state.lastCarrier={x=x,z=z}
  end
end
function M.water(world,profile)
  local meshes={}
  if not profile.waterOffset then return meshes end
  for index=1,math.min(8,#world.water) do
    local water=world.water[index]
    local points={}
    local scale=world.worldTileSize/profile.mapPixels
    for _,nub in ipairs(water.nubs) do points[#points+1]={x=nub.x*scale,z=nub.z*scale} end
    if #points>1 and points[1].x==points[#points].x and points[1].z==points[#points].z then table.remove(points) end
    local hotspot=assert(engine.height(water.hotSpotX*scale,water.hotSpotZ*scale))
    local spec,error=geometry.water(points,hotspot+profile.waterOffset,{uvScale=225,
      materials={{r=.1,g=.5,b=.8,a=.65,blend='alpha',depthWrite=false}}})
    assert(spec,error)
    local mesh=mechanics.ok(engine.mesh(spec))
    mechanics.spawn(mesh.id,{x=0,y=0,z=0})
    meshes[#meshes+1]=mesh.id
  end
  assert(#meshes>0,'Original water fixture contains no liquid bodies')
  return meshes
end
function M.checkpoint(world,mapPixels)
  local checkpoints=world.decoded.CkPt and world.decoded.CkPt[1000]
  if not checkpoints or not checkpoints[1] then return nil end
  local source=checkpoints[1]
  local scale=world.worldTileSize/mapPixels
  local dx,dz=source.x2-source.x1,source.z2-source.z1
  local length=math.sqrt(dx*dx+dz*dz)
  assert(length>0,'Original checkpoint is degenerate')
  return {x=(source.x1+source.x2)*scale/2,z=(source.z1+source.z2)*scale/2,
    nx=-dz/length,nz=dx/length,length=length*scale}
end
function M.crossed(checkpoint,from,to)
  local before=(from.x-checkpoint.x)*checkpoint.nx+(from.z-checkpoint.z)*checkpoint.nz
  local after=(to.x-checkpoint.x)*checkpoint.nx+(to.z-checkpoint.z)*checkpoint.nz
  if before>=0 or after<0 then return false end
  local alpha=-before/(after-before)
  local x=from.x+(to.x-from.x)*alpha-checkpoint.x
  local z=from.z+(to.z-from.z)*alpha-checkpoint.z
  return math.abs(x*checkpoint.nz-z*checkpoint.nx)<=checkpoint.length*.5
end
return M
