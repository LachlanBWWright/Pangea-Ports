local engine=require('engine')
local M={}
local sounds={}
function M.start()
  if not engine.tone then return end
  for name,frequency in pairs({collect=880,pulse=220,hurt=100,complete=660}) do
    local result=engine.tone(frequency,.12,'triangle')
    if result.ok then sounds[name]=result.id end
  end
end
function M.play(name)
  if sounds[name] then engine.playSound(sounds[name],.18,false) end
end
function M.finish()
  for _,id in pairs(sounds) do engine.releaseSound(id) end
  sounds={}
end
return M
