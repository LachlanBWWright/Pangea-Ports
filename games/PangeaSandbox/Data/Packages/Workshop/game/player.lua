local p=require('pangea')
local engine=require('engine')
local actors=require('game.actors')
local M={}
function M.create()
  assert(engine.bindInput('moveX',{keys={'D','Right'},negativeKeys={'A','Left'},axis='leftx'}).ok)
  assert(engine.bindInput('moveZ',{keys={'S','Down'},negativeKeys={'W','Up'},axis='lefty'}).ok)
  assert(engine.bindInput('jump',{keys={'Space'},buttons={'south'}}).ok)
  assert(engine.bindInput('pulse',{keys={'J'},buttons={'east'},axis='righttrigger'}).ok)
  return {actor=actors.spawn(140,80,150,{r=.98,g=.7,b=.22,a=1},{x=18,y=24,z=18},'dynamic'),
    jumpHeld=false,pulseHeld=false,cooldown=0,invincible=0,pulse=0}
end
function M.update(player,dt,paused)
  local velocity=p.object.velocity(player.actor)
  local x=engine.input('moveX').value
  local z=engine.input('moveZ').value
  if x==0 then x=(engine.key('D') and 1 or 0)-(engine.key('A') and 1 or 0) end
  if z==0 then z=(engine.key('S') and 1 or 0)-(engine.key('W') and 1 or 0) end
  local length=math.sqrt(x*x+z*z)
  if length>1 then x=x/length; z=z/length end
  local jumpInput,pulseInput=engine.input('jump'),engine.input('pulse')
  local jump,pulse=jumpInput.held or engine.key('Space'),pulseInput.held or engine.key('J')
  local jumpPressed=jumpInput.pressed or (jump and not player.jumpHeld)
  if not paused and jumpPressed and engine.bodyInfo(player.actor).grounded then velocity.y=330 end
  player.jumpHeld=jump
  velocity.x=paused and 0 or x*220; velocity.z=paused and 0 or z*220
  assert(p.object.setVelocityResult(player.actor,velocity).ok)
  if paused then player.pulseHeld=pulse; return false end
  player.cooldown=math.max(0,player.cooldown-dt)
  player.invincible=math.max(0,player.invincible-dt)
  player.pulse=math.max(0,player.pulse-dt)
  local fired=(pulseInput.pressed or (pulse and not player.pulseHeld)) and player.cooldown==0
  player.pulseHeld=pulse
  if fired then player.cooldown=.55; player.pulse=.15 end
  local color=player.invincible>0 and {r=1,g=.3,b=.25,a=1} or {r=.98,g=.7,b=.22,a=1}
  assert(engine.color(player.actor,color).ok)
  return fired
end
return M
