local p=require('pangea')
local engine=require('engine')
local actors=require('game.actors')
local M={}
local function move(enemy,at,dx,dz,dt)
  local bounds={min={x=at.x-22,y=at.y-24,z=at.z-22},max={x=at.x+22,y=at.y+24,z=at.z+22}}
  local delta={x=dx*dt,y=0,z=dz*dt}
  local hit,status=p.world.sweepBox(bounds,delta,'solid',enemy.actor)
  if not status.ok then return end
  local fraction=hit and math.max(0,hit.fraction-.001) or 1
  actors.position(enemy.actor,at.x+delta.x*fraction,at.y,at.z+delta.z*fraction)
  if not hit or fraction>.95 then return end
  -- Follow the blocking edge instead of repeatedly pushing directly into it.
  local speed=math.sqrt(dx*dx+dz*dz)
  local side={x=-hit.normal.z*speed*dt,y=0,z=hit.normal.x*speed*dt}
  local blocked,result=p.world.sweepBox(bounds,side,'solid',enemy.actor)
  if result.ok then
    local slide=blocked and math.max(0,blocked.fraction-.001) or 1
    actors.position(enemy.actor,at.x+side.x*slide,at.y,at.z+side.z*slide)
  end
end
function M.create(level)
  local enemies={}
  for _,point in ipairs(level.enemies) do
    enemies[#enemies+1]={actor=actors.spawn(point[1],25,point[2],{r=.75,g=.2,b=.4,a=1},
      {x=22,y=25,z=22},'kinematic'),health=level.health,windup=0,cooldown=0,stun=0}
  end
  return enemies
end
function M.update(enemies,position,dt,pulse,level,hero)
  local hits,alive=0,0
  for _,enemy in ipairs(enemies) do
    if enemy.health>0 then
      local at=p.object.position(enemy.actor)
      local distance=actors.distance(at,position)
      local hit,status=p.world.raycast(at,position,'solid',enemy.actor)
      local visible=status.ok and (not hit or hit.object and hit.object.id==hero.id)
      enemy.cooldown=math.max(0,enemy.cooldown-dt)
      enemy.stun=math.max(0,enemy.stun-dt)
      if pulse and visible and distance<125 and math.abs(at.y-position.y)<90 then
        enemy.health=enemy.health-1; enemy.stun=.45
        if enemy.health==0 then actors.remove(enemy.actor) end
      end
      if enemy.health>0 then
        alive=alive+1
        local moving=distance>65 and distance<430 and enemy.stun==0
        local speed=moving and level.speed/math.max(distance,1) or 0
        move(enemy,at,(position.x-at.x)*speed,(position.z-at.z)*speed,dt)
        if visible and distance<75 and enemy.cooldown==0 and enemy.stun==0 then
          enemy.windup=enemy.windup+dt
          if enemy.windup>=.65 then hits=hits+1; enemy.windup=0; enemy.cooldown=1.3 end
        else enemy.windup=0 end
        assert(engine.color(enemy.actor,enemy.windup>0 and {r=1,g=.75,b=.3,a=1} or {r=.75,g=.2,b=.4,a=1}).ok)
        actors.rotate(enemy.actor,math.atan(position.x-at.x,position.z-at.z))
      end
    end
  end
  return hits,alive
end
return M
