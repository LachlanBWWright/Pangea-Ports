local p=require('pangea')
local M={stage=1,score=0,stageScore=0,health=100,finished=false,deaths=0}
local function number(value,fallback,maximum)
  if type(value)~='number' or value~=value or value<0 or value>maximum then return fallback end
  return math.floor(value)
end
local function save(key,value)
  if not p.persistence.set(key,1,value) then M.saveError=true end
end
function M.load()
  M.unlocked=math.max(1,number(p.persistence.get('signal.unlocked',1),1,3))
  M.best=number(p.persistence.get('signal.best',1),0,1000000)
  M.assist=p.persistence.get('signal.assist',1)==true
end
function M.begin(stage)
  M.stage=stage or 1; M.score=0; M.stageScore=0; M.health=100; M.finished=false; M.deaths=0
end
function M.advance()
  M.score=M.score+100
  if M.stage==3 then
    M.finished=true; M.best=math.max(M.best,M.score)
    save('signal.best',M.best)
    return true
  end
  M.stage=M.stage+1; M.stageScore=M.score; M.health=math.min(100,M.health+35)
  M.unlocked=math.max(M.unlocked,M.stage)
  save('signal.unlocked',M.unlocked)
  return false
end
function M.toggleAssist()
  M.assist=not M.assist
  save('signal.assist',M.assist)
end
return M
