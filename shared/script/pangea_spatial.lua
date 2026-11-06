local p=require("pangea")
local spatial={}
local function finite(n) return type(n)=="number" and n==n and n>-math.huge and n<math.huge end
local function vector(v) return type(v)=="table" and finite(v.x) and finite(v.y) and finite(v.z) end
local function result(ok,reason,message)
  return {ok=ok,code=ok and 0 or 5,reason=reason,message=message or ""}
end

function spatial.findGround(candidates,options)
  options=options or {}
  local extent=options.halfExtents or {x=0,y=1,z=0}
  local slope,variation=options.minNormalY or 0.75,options.maxHeightDifference or 40
  local elevation=options.elevation or 0
  if type(candidates)~="table" or #candidates<1 or #candidates>64 or not vector(extent)
    or extent.x<0 or extent.y<=0 or extent.z<0 or not finite(slope) or slope<0 or slope>1
    or not finite(variation) or variation<0 or not finite(elevation) or elevation<0 then return result(false,"bad-argument","Bounded candidates and valid footprint required") end
  for _,point in ipairs(candidates) do
    if not vector(point) then return result(false,"bad-argument","Candidates must be finite vectors") end
  end
  for _,point in ipairs(candidates) do
    local valid,height,low=true,-math.huge,math.huge
    for _,x in ipairs({-extent.x,0,extent.x}) do
      for _,z in ipairs({-extent.z,0,extent.z}) do
        local terrain=p.world.sampleTerrain(point.x+x,point.z+z)
        if not terrain or terrain.normal.y<slope or options.dry~=false and terrain.waterHeight and terrain.waterHeight>terrain.height then
          valid=false
        else height=math.max(height,terrain.height); low=math.min(low,terrain.height) end
      end
    end
    if valid and height-low<=variation then
      height=height+elevation
      local bounds={min={x=point.x-extent.x,y=height+0.1,z=point.z-extent.z},
        max={x=point.x+extent.x,y=height+extent.y*2,z=point.z+extent.z}}
      local hits,status=p.world.overlapBox(bounds,options.category or "solid")
      if not status or not status.ok then return status or result(false,"unsupported","Clearance query unavailable") end
      local clear=true
      for _,handle in ipairs(hits) do
        if not options.ignore or handle.id~=options.ignore.id or handle.generation~=options.ignore.generation then clear=false end
      end
      if clear then
        for _,delta in ipairs({{x=.01,y=-.01,z=.01},{x=-.01,y=-.01,z=-.01}}) do
          local hit,checked=p.world.sweepBox(bounds,delta,options.category or "solid",options.ignore)
          if not checked or not checked.ok then return checked or result(false,"unsupported","Geometry clearance unavailable") end
          if hit then clear=false; break end
        end
      end
      if clear then
        local found=result(true,"ok")
        found.position={x=point.x,y=height,z=point.z}
        found.bounds=bounds
        return found
      end
    end
  end
  return result(false,"no-placement","No dry, flat, clear footprint among the candidates")
end

function spatial.crossing(from,to,shape)
  if not vector(from) or not vector(to) or type(shape)~="table" then return result(false,"bad-argument","Finite segment and shape required") end
  local delta={x=to.x-from.x,y=to.y-from.y,z=to.z-from.z}
  local fraction
  if shape.kind=="sphere" and vector(shape.center) and finite(shape.radius) and shape.radius>0 then
    local x,y,z=from.x-shape.center.x,from.y-shape.center.y,from.z-shape.center.z
    local a=delta.x^2+delta.y^2+delta.z^2
    local b=2*(x*delta.x+y*delta.y+z*delta.z)
    local c=x*x+y*y+z*z-shape.radius^2
    if c<=0 then fraction=0
    elseif a>0 and b*b-4*a*c>=0 then fraction=(-b-math.sqrt(b*b-4*a*c))/(2*a) end
  elseif shape.kind=="box" and vector(shape.min) and vector(shape.max) then
    local enter,leave=0,1
    for _,axis in ipairs({"x","y","z"}) do
      if shape.min[axis]>shape.max[axis] then return result(false,"bad-argument","Box bounds are inverted") end
      if delta[axis]==0 then
        if from[axis]<shape.min[axis] or from[axis]>shape.max[axis] then enter=2 end
      else
        local a,b=(shape.min[axis]-from[axis])/delta[axis],(shape.max[axis]-from[axis])/delta[axis]
        enter=math.max(enter,math.min(a,b)); leave=math.min(leave,math.max(a,b))
      end
    end
    if enter<=leave then fraction=enter end
  elseif shape.kind=="checkpoint" and vector(shape.center) and vector(shape.normal)
    and finite(shape.radius) and shape.radius>0 then
    local n=shape.normal
    local length=math.sqrt(n.x*n.x+n.y*n.y+n.z*n.z)
    if length==0 then return result(false,"bad-argument","Checkpoint normal must be nonzero") end
    local a=(from.x-shape.center.x)*n.x+(from.y-shape.center.y)*n.y+(from.z-shape.center.z)*n.z
    local b=a+delta.x*n.x+delta.y*n.y+delta.z*n.z
    if a<0 and b>=0 or shape.twoSided and a>0 and b<=0 then
      local t=a/(a-b)
      local x,y,z=from.x+delta.x*t-shape.center.x,from.y+delta.y*t-shape.center.y,from.z+delta.z*t-shape.center.z
      if x*x+y*y+z*z<=shape.radius^2 then fraction=t end
    end
  else return result(false,"bad-argument","Expected sphere, box or checkpoint shape") end
  local crossed=fraction~=nil and fraction>=0 and fraction<=1
  local outcome=result(true,"ok")
  outcome.crossed=crossed
  if crossed then
    outcome.fraction=fraction
    outcome.position={x=from.x+delta.x*fraction,y=from.y+delta.y*fraction,z=from.z+delta.z*fraction}
  end
  return outcome
end

return spatial
