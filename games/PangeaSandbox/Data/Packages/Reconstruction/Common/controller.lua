local p=require('pangea')
local engine=require('engine')
local worldImporter=require('world.pangea')
local mechanics=require('mechanics')
local worldObjects=require('world_objects')
local surface=require('surface')
local M={}
local function status(state,profile)
  local complete=state.elapsed>1 and state.actions[1]>0 and state.moved[1] and state.turned[1] and state.animationEvent and state.jointMoved
  if profile.players==2 then complete=complete and state.actions[2]>0 and state.moved[2] and state.turned[2] end
  if profile.pointer then complete=complete and state.pointerShot end
  if profile.movement=='vehicle' then complete=complete and state.checkpointPassed end
  if profile.transform then complete=complete and state.players[1].ball and engine.bodyInfo(state.players[1].actor).mode=='kinematic' end
  if profile.weapon then complete=complete and #state.projectiles>0 and #state.waterMeshes>0 end
  if profile.movement=='path' then complete=complete and state.pathMoved end
  local report=string.format('%s | resources %d | items %d | time %.1f',profile.name,#(state.world.resources or {}),#state.world.items,state.elapsed)
  mechanics.ok(engine.ui({title=complete and 'Reconstruction probe passed' or profile.name,widgets={
    {id='instructions',type='text',text='W/D + Space; player 2: Up/Right + Return. Mouse click for pointer probe.'},
    {id='report',type='text',text=report},
    {id=complete and 'passed' or 'running',type='text',text=complete and 'Input, movement, asset and world import verified' or 'Exercise controls to complete the probe'},
  }}))
end
function M.create(profile)
  local state
  return {
    onLevelStart=function()
      local worldPath=profile.world=='nanosaur1' and 'assets/world.ter' or 'assets/world.rsrc'
      local world,error=worldImporter.load(worldPath,profile.world,{tileSize=profile.tileSize})
      assert(world,error)
      local layerId=1000
      assert(world.layers[layerId],'Original world contains no floor heightfield')
      local chunk=math.max(world.header.mapWidth,world.header.mapHeight)*world.worldTileSize/8
      mechanics.ok(engine.terrain(assert(world:terrain(layerId,chunk,8))))
      local suffix=(profile.world=='nanosaur1' or profile.world=='bugdom') and '.3dmf' or '.bg3d'
      local model=mechanics.ok(engine.model('assets/model'..suffix))
      state={world=world,players={},moved={},turned={},actions={0,0},projectiles={},elapsed=0}
      if profile.movement=='vehicle' then state.checkpoint=assert(worldObjects.checkpoint(world,profile.mapPixels),'Original race fixture has no checkpoints') end
      local size=engine.terrainInfo()
      for player=1,profile.players do
        mechanics.bind(player)
        local at={x=size.sizeX*.5+player*30,z=size.sizeZ*.5,y=0}
        local heading=0
        if state.checkpoint then
          at.x=state.checkpoint.x-state.checkpoint.nx*20
          at.z=state.checkpoint.z-state.checkpoint.nz*20
          heading=math.atan(state.checkpoint.nx,state.checkpoint.nz)
        end
        local floor=assert(engine.height(at.x,at.z)); at.y=floor+100
        local actor=mechanics.spawn(model.id,at)
        if profile.transform then mechanics.ok(engine.body(actor,{mode='kinematic',collision=false,halfExtents={x=10,y=25,z=10}})) end
        mechanics.rig(actor)
        local child=mechanics.spawn('box',at)
        mechanics.ok(engine.attach(child,actor,{joint=0,position={x=0,y=20,z=0}}))
        state.players[player]={actor=actor,child=child,at=at,heading=heading,speed=0,altitude=100}
      end
      worldObjects.placements(world,profile.mapPixels)
      state.waterMeshes=worldObjects.water(world,profile)
      surface.create(world,profile)
      if profile.movement=='path' then
        state.route=assert(worldObjects.route(world,profile.mapPixels),'Original world contains no spline or path points')
        state.carrier=mechanics.spawn('box',state.players[1].at)
        local rider=mechanics.spawn('box',state.players[1].at)
        mechanics.ok(engine.attach(rider,state.carrier,{position={x=0,y=30,z=0}}))
      end
      mechanics.ok(engine.title(profile.name))
      status(state,profile)
    end,
    onFrame=function(ctx)
      state.elapsed=state.elapsed+ctx.deltaSeconds
      worldObjects.follow(state,ctx.deltaSeconds)
      for _,mesh in ipairs(state.waterMeshes) do
        mechanics.ok(engine.meshMaterial(mesh,1,{offsetU=state.elapsed*.1}))
      end
      for player=1,profile.players do
        local item=state.players[player]
        local previous={x=item.at.x,z=item.at.z}
        local action=mechanics.move(state,profile,player,ctx.deltaSeconds)
        if state.checkpoint and worldObjects.crossed(state.checkpoint,previous,item.at) then state.checkpointPassed=true end
        if profile.weapon and action.pressed then mechanics.projectile(state,item) end
        local matrix=engine.jointMatrix(item.actor,1)
        local attached=engine.worldMatrix(item.child)
        assert(#matrix==16 and #attached==16)
        if attached[14]-item.at.y>25 then state.jointMoved=true end
        for _,event in ipairs(engine.animationEvents(item.actor)) do
          if event.kind=='setFlag' and event.value==1 then state.animationEvent=true end
        end
      end
      if profile.pointer then
        local pointer=engine.pointer()
        if pointer.pressed%2==1 and state.elapsed>=.25 then
          local origin,direction=engine.screenRay(1,pointer.x,pointer.y)
          assert(origin and direction,'Pointer did not produce a valid world ray')
          state.pointerShot=true
        end
      end
      status(state,profile)
    end,
  }
end
return M
