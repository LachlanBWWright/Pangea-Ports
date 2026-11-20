local engine=require('engine')
local geometry=require('world.geometry')
local textures=require('world.textures')
local mechanics=require('mechanics')
local M={}
function M.create(world,profile)
  local col,row,textureId=0,0,0
  local grid=world.decoded and world.decoded.STgd and world.decoded.STgd[1000]
  if grid then
    for index,entry in ipairs(grid) do
      if entry.superTileId>=0 and entry.isEmpty~=1 then
        col=(index-1)%(world.header.mapWidth/8)*8
        row=math.floor((index-1)/(world.header.mapWidth/8))*8
        textureId=entry.superTileId
        break
      end
    end
  end
  local tiled=profile.world=='bugdom' or profile.world=='nanosaur1'
  local spec=assert(geometry.terrain(world,1000,{col=col,row=row,columns=tiled and 1 or 8,rows=tiled and 1 or 8}))
  local mesh=mechanics.ok(engine.mesh(spec))
  if profile.world=='nanosaur1' then
    local data=mechanics.ok(engine.worldBytes('assets/world.trt')).bytes
    local count=string.unpack('>I4',data)
    local tile=world.layers[1000].tiles[1]&0xfff
    assert(tile<count and #data==4+count*2048,'Original tile-set dimensions disagree with terrain')
    mechanics.ok(engine.texturePixels(mesh.id,1,assert(textures.rgb555(data,32,32,4+tile*2048))))
  elseif profile.world=='bugdom' then
    local tile=world.layers[1000].tiles[1]&0xfff
    local image=assert(world.decoded.Xlat[1000][tile+1])
    local pixels=assert(textures.rgb555(assert(world.byType.Timg[1000]).bytes,32,32,image*32*32*2))
    mechanics.ok(engine.texturePixels(mesh.id,1,pixels))
  else
    local data=mechanics.ok(engine.worldBytes('assets/world.data')).bytes
    local chunks=assert(textures.chunks(data,world.header.numUniqueSupertiles))
    local chunk=assert(chunks[textureId+1],'Original supertile texture reference is out of range')
    if profile.world=='nanosaur2' then
      mechanics.ok(engine.textureBytes(mesh.id,1,assert(textures.quickTimeImage(data,chunk))))
      mechanics.ok(engine.meshMaterial(mesh.id,1,{scaleV=-1,offsetV=1}))
    else
      local pixels=profile.world=='billyfrontier' and 256 or 128
      mechanics.ok(engine.texturePixels(mesh.id,1,assert(textures.lzssTexture(data,chunk,pixels,pixels))))
    end
  end
  mechanics.spawn(mesh.id,{x=0,y=.1,z=0})
  if world.layers[1001] and world.layers[1001].heights then
    local ceiling=assert(geometry.terrain(world,1001,{ceiling=true,columns=8,rows=8}))
    mechanics.spawn(mechanics.ok(engine.mesh(ceiling)).id,{x=0,y=0,z=0})
  end
end
return M
