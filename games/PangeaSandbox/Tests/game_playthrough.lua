-- Production controllers and input edges; native collision has separate C coverage.
local root=assert(arg[1],'usage: lua game_playthrough.lua <Workshop directory>')
package.path=root..'/?.lua;'..package.path
local objects,keys,events,saved={},{},{},{}
local current,queued,ui,paused='menu',nil,nil,false
local function ok() return {ok=true} end
local function copy(v) return {x=v.x,y=v.y,z=v.z} end
local p={object={},spawn={},persistence={},world={
  sweepBox=function() return nil,{ok=true} end,raycast=function() return nil,{ok=true} end}}
p.spawn.scriptedResult=function(_,position)
  local actor={position=copy(position),velocity={x=0,y=0,z=0},active=true}
  objects[#objects+1]=actor; return {ok=true,primary=actor}
end
p.object.position=function(actor) return copy(actor.position) end
p.object.velocity=function(actor) return copy(actor.velocity) end
p.object.setVelocityResult=function(actor,value) actor.velocity=copy(value); return ok() end
p.object.setPositionResult=function(actor,value) actor.position=copy(value); return ok() end
p.object.setRotationResult=ok; p.object.setScaleResult=ok
p.object.deleteResult=function(actor) assert(actor.active); actor.active=false; return ok() end
p.persistence.get=function(key) return saved[key] end
p.persistence.set=function(key,_,value) saved[key]=value; return true end
local engine={title=ok,camera=ok,color=ok}
engine.bindInput=ok
engine.input=function() return {value=0,held=false,pressed=false,released=false} end
engine.key=function(key) return keys[key] or false end
engine.body=function(actor,config) actor.body=config; return ok() end
engine.bodyInfo=function() return {grounded=true} end
engine.ui=function(value) ui=value; return ok() end
engine.uiEvents=function() local result=events; events={}; return result end
engine.pause=function(value) paused=value; return ok() end
engine.transition=function(scene) queued=scene; return ok() end
package.preload.pangea=function() return p end
package.preload.engine=function() return engine end
local controllers={menu=require('scenes.menu'),arena=require('scenes.arena'),results=require('scenes.results')}
local state=require('game.state')
local levels=require('game.levels')
local frame=0
local function start(scene)
  if controllers[current].onLevelUnload then controllers[current].onLevelUnload() end
  objects={}; current=scene; paused=false; controllers[current].onLevelStart()
end
local function tick(count)
  for _=1,count or 1 do
    frame=frame+1
    controllers[current].onFrame({frameNum=frame,levelTimeSeconds=frame/60,deltaSeconds=paused and 0 or 1/60})
    if queued then local scene=queued; queued=nil; start(scene) end
    if not paused then
      for _,actor in ipairs(objects) do
        if actor.active and actor.body and actor.body.mode~='static' then
          actor.position.x=actor.position.x+actor.velocity.x/60
          actor.position.z=actor.position.z+actor.velocity.z/60
          actor.position.y=actor.body.halfExtents.y
        end
      end
    end
  end
end
local function action(id)
  local found=false
  for _,widget in ipairs(ui.widgets) do if widget.id==id and not widget.disabled then found=true end end
  assert(found,'button unavailable: '..id); events={{id=id}}; tick()
end
local function hero()
  for _,actor in ipairs(objects) do if actor.body and actor.body.mode=='dynamic' then return actor end end
  error('hero missing')
end
local function travel(x,z)
  for _=1,1000 do
    local at=hero().position
    keys.D=at.x<x-4; keys.A=at.x>x+4; keys.S=at.z<z-4; keys.W=at.z>z+4
    if math.abs(at.x-x)<5 and math.abs(at.z-z)<5 then break end
    tick(); if current=='results' then keys={}; return end
    assert(not ui.modal,'died during traversal')
  end
  keys={}; tick()
end
start('menu'); action('options'); action('assist'); assert(saved['signal.assist']==true); action('assist'); action('back')
action('play'); assert(current=='arena')
action('pause'); local before=copy(hero().position); keys.D=true; tick(30)
assert(hero().position.x==before.x); keys={}; action('resume')
travel(700,480); tick(1000); assert(ui.title=='Signal lost' and state.deaths==1)
action('restart'); assert(state.health==100 and state.score==state.stageScore)
for stage=1,3 do
  local level=levels[stage]
  for _=1,2600 do
    local target
    for _,actor in ipairs(objects) do
      if actor.active and actor.body and actor.body.mode=='kinematic' then target=actor; break end
    end
    if not target then break end
    local at=hero().position; local destination=target.position
    local distance=math.sqrt((at.x-destination.x)^2+(at.z-destination.z)^2)
    keys.D=distance>90 and at.x<destination.x; keys.A=distance>90 and at.x>destination.x
    keys.S=distance>90 and at.z<destination.z; keys.W=distance>90 and at.z>destination.z
    keys.J=frame%40==0; tick(); assert(not ui.modal,'combat failed')
  end
  keys={}
  for _,point in ipairs(level.signals) do travel(point[1],point[2]) end
  travel(820,820); assert(current=='results','stage did not complete')
  if stage<3 then action('again'); assert(state.stage==stage+1) end
end
assert(state.finished and saved['signal.unlocked']==3 and saved['signal.best']>500)
action('home'); action('continue'); assert(state.stage==3)
saved['signal.unlocked']='corrupt'; saved['signal.best']={}; state.load()
assert(state.unlocked==1 and state.best==0)
p.persistence.set=function() return false end
state.begin(1); state.advance(); assert(state.stage==2 and state.saveError)
print('Lua campaign: options, pause, enemy attack, death, restart, combat, three stages, victory and saved progression passed')
