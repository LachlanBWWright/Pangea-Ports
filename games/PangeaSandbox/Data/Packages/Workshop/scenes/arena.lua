local p=require('pangea')
local engine=require('engine')
local state=require('game.state')
local levels=require('game.levels')
local actors=require('game.actors')
local player=require('game.player')
local enemies=require('game.enemies')
local hud=require('game.hud')
local sound=require('game.sound')
local effects=require('game.effects')
local run
local function refresh()
  local signature=table.concat({tostring(run.paused),tostring(run.dead),state.health,run.collected,run.alive,
    run.player.cooldown>0 and 'charging' or 'ready'},':')
  if signature~=run.signature then run.signature=signature; hud.show(run) end
end
local function collect(position,time)
  for i,signal in ipairs(run.signals) do
    if not signal.collected then
      local at=p.object.position(signal.actor)
      if actors.distance(position,at)<48 and math.abs(position.y-at.y)<85 then
        signal.collected=true; run.collected=run.collected+1; state.score=state.score+25
        actors.remove(signal.actor)
        sound.play('collect')
        effects.burst('collect')
      else actors.rotate(signal.actor,time+i) end
    end
  end
end
return {
  onLevelStart=function()
    state.load()
    sound.start()
    local level=levels[state.stage]
    run={level=level,player=player.create(),enemies=enemies.create(level),signals={},
      paused=false,dead=false,collected=0,alive=#level.enemies,signature='',time=0}
    effects.start(run.player.actor)
    for _,point in ipairs(level.signals) do
      run.signals[#run.signals+1]={actor=actors.spawn(point[1],35,point[2],{r=1,g=.8,b=.25,a=1},{x=13,y=25,z=13})}
    end
    run.goal=actors.spawn(820,30,820,{r=.3,g=.9,b=.55,a=1},{x=26,y=30,z=26})
    run.pulse=actors.spawn(140,2,150,{r=.7,g=.9,b=1,a=0},{x=100,y=2,z=100})
    engine.title('SIGNAL / '..level.name)
    refresh()
  end,
  onFrame=function(ctx)
    for _,event in ipairs(engine.uiEvents()) do
      if event.id=='pause' or event.id=='resume' then run.paused=not run.paused; refresh() end
      if event.id=='home' then assert(engine.transition('menu').ok); return end
      if event.id=='restart' then state.health=100; state.score=state.stageScore; assert(engine.transition('arena').ok); return end
    end
    local dt=ctx.deltaSeconds
    local position=p.object.position(run.player.actor)
    assert(engine.camera({x=position.x+500,y=position.y+650,z=position.z+600},position).ok)
    local fired=player.update(run.player,dt,run.paused or run.dead)
    if fired then sound.play('pulse'); effects.burst('pulse') end
    if run.paused or run.dead then return end
    run.time=run.time+dt
    actors.position(run.pulse,position.x,position.y-20,position.z)
    assert(engine.color(run.pulse,{r=.7,g=.9,b=1,a=run.player.pulse>0 and .65 or 0}).ok)
    collect(position,run.time)
    local hits,alive=enemies.update(run.enemies,position,dt,fired,run.level,run.player.actor)
    run.alive=alive
    if hits>0 and run.player.invincible==0 then
      state.health=math.max(0,state.health-(state.assist and 10 or 25))
      run.player.invincible=1.1
      sound.play('hurt')
      effects.burst('hurt')
    end
    if position.y< -200 then state.health=0 end
    if state.health==0 then run.dead=true; state.deaths=state.deaths+1 end
    if run.collected==#run.signals and alive==0 and actors.distance(position,{x=820,z=820})<55 then
      state.lastRun=math.floor(run.time)
      sound.play('complete')
      state.advance(); assert(engine.transition('results').ok); return
    end
    refresh()
  end,
  onLevelUnload=function() sound.finish(); effects.finish() end,
}
