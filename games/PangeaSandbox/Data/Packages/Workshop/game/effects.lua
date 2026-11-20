local engine=require('engine')
local M={}
local emitters={}
function M.start(hero)
  if not engine.emitter then return end
  for name,color in pairs({collect={r=1,g=.8,b=.2,a=1},pulse={r=.4,g=.8,b=1,a=1},hurt={r=1,g=.2,b=.3,a=1}}) do
    emitters[name]=engine.emitter({owner=hero,position={x=0,y=0,z=0},velocity={x=0,y=80,z=0},
      spread={x=90,y=60,z=90},acceleration={x=0,y=-160,z=0},color=color,
      size=5,lifetime=.45,rate=0,seed=17})
  end
end
function M.burst(name)
  if emitters[name] then engine.burst(emitters[name],14) end
end
function M.finish()
  for _,emitter in pairs(emitters) do engine.stopEmitter(emitter) end
  emitters={}
end
return M
