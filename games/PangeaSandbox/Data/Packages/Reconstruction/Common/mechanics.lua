local p=require('pangea')
local engine=require('engine')
local M={}
function M.ok(result) assert(result.ok,result.message); return result end
function M.spawn(model,position)
  local actor=M.ok(p.spawn.scriptedResult(model,position,{placement='world'})).primary
  M.ok(engine.body(actor,{mode='kinematic',collision=false,halfExtents={x=10,y=10,z=10}}))
  return actor
end
function M.position(actor,at) M.ok(p.object.setPositionResult(actor,at)) end
function M.rig(actor)
  M.ok(engine.defineAnimation(actor,{bones={{parent=0}},clips={{name='attachment motion',duration=1,events={{time=.2,type=6,value=1}},tracks={
    {{time=0},{time=1,translation={x=0,y=50,z=0}}}
  }}}}))
  M.ok(engine.playAnimation(actor,1,{loop=true}))
end
function M.bind(player)
  local devices=engine.inputDevices()
  M.ok(engine.inputPlayer(player,{keyboard=true,gamepad=devices[player] or 0}))
  M.ok(engine.bindInput('forward',{negativeKeys={player==1 and 'W' or 'Up'},axis='lefty',scale=-1},player))
  M.ok(engine.bindInput('turn',{keys={player==1 and 'D' or 'Right'},axis='leftx'},player))
  M.ok(engine.bindInput('action',{keys={player==1 and 'Space' or 'Return'},buttons={'south'}},player))
end
function M.move(state,profile,player,dt)
  local item=state.players[player]
  local forward=engine.input('forward',player).value
  local turn=engine.input('turn',player).value
  local action=engine.input('action',player)
  if math.abs(forward)>.1 then state.moved[player]=true end
  if math.abs(turn)>.1 then state.turned[player]=true end
  if action.pressed then state.actions[player]=state.actions[player]+1 end
  if profile.transform and action.pressed then
    item.ball=not item.ball
    M.ok(engine.body(item.actor,{mode='kinematic',collision=false,halfExtents={x=10,y=item.ball and 10 or 25,z=10}}))
  end
  item.heading=item.heading+turn*dt
  local speed=profile.speed*(item.ball and 2 or 1)
  if profile.movement=='vehicle' then
    item.speed=math.max(0,math.min(speed,item.speed+forward*dt*300-dt*20))
    forward=1; speed=item.speed
  end
  item.at.x=item.at.x+math.sin(item.heading)*forward*speed*dt
  item.at.z=item.at.z+math.cos(item.heading)*forward*speed*dt
  local size=engine.terrainInfo()
  item.at.x=math.max(1,math.min(size.sizeX-1,item.at.x))
  item.at.z=math.max(1,math.min(size.sizeZ-1,item.at.z))
  local floor=assert(engine.height(item.at.x,item.at.z))
  if profile.movement=='flight' then item.altitude=math.max(80,item.altitude+(action.held and 180 or -15)*dt) end
  item.at.y=floor+item.altitude
  M.position(item.actor,item.at)
  M.ok(p.object.setRotationResult(item.actor,{x=0,y=item.heading,z=profile.movement=='flight' and -turn*.6 or 0}))
  local half=profile.players==2
  M.ok(engine.view(player,{position={x=item.at.x,y=item.at.y+180,z=item.at.z-300},target=item.at,
    up={x=profile.movement=='flight' and math.sin(turn*.4) or 0,y=1,z=0},
    x=half and (player-1)*.5 or 0,y=0,width=half and .5 or 1,height=1,enabled=true}))
  return action
end
function M.projectile(state,item)
  local projectile=M.spawn('box',{x=item.at.x,y=item.at.y,z=item.at.z+30})
  M.ok(p.object.setVelocityResult(projectile,{x=0,y=0,z=600}))
  state.projectiles[#state.projectiles+1]=projectile
end
return M
