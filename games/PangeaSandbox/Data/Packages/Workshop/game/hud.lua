local engine=require('engine')
local state=require('game.state')
local M={}
function M.show(run)
  local widgets
  if run.dead then
    widgets={{id='lost',type='text',text='The signal faded. Your unlocked stages are saved.'},
      {id='restart',type='button',text='Restart this scene',shortcut='Return'},
      {id='home',type='button',text='Return to Workshop',shortcut='Escape'}}
  elseif run.paused then
    widgets={{id='resume',type='button',text='Resume',shortcut='Escape'},
      {id='restart',type='button',text='Restart this scene'},
      {id='home',type='button',text='Return to Workshop'}}
  else
    widgets={{id='hint',type='text',text='Move: WASD / stick. Jump: Space / south. Pulse: J / east / right trigger.'},
      {id='objective',type='text',text=run.level.hint},
      {id='health',type='meter',text='Signal integrity',value=state.health,max=100},
      {id='progress',type='text',text='Signals '..run.collected..'/'..#run.signals..' / Sentinels '..run.alive},
      {id='pulse',type='text',text=run.player.cooldown>0 and 'Pulse recharging' or 'Pulse ready [J]'},
      {id='pause',type='button',text='Pause',shortcut='Escape'}}
  end
  assert(engine.pause(run.paused or run.dead).ok)
  assert(engine.ui({title=run.dead and 'Signal lost' or run.paused and 'Paused' or 'Collision garden',
    modal=run.paused or run.dead,widgets=widgets}).ok)
end
return M
