local p=require('pangea')
local engine=require('engine')
local state=require('game.state')
return {
  onLevelStart=function()
    assert(engine.camera({x=1000,y=700,z=1200},{x=500,y=0,z=500}).ok)
    local seconds=state.lastRun or 0
    assert(engine.ui({title=state.finished and 'SIGNAL restored' or 'Garden complete',modal=true,widgets={
      {id='time',type='text',text='Stage cleared in '..seconds..' seconds. Score '..state.score},
      {id='story',type='text',text=state.finished and 'Every relay is awake. You brought the light home.' or 'A relay answered. The next signal is stronger.'},
      {id='save',type='text',text=state.saveError and 'Progress could not be saved. This session can continue.' or 'Progress saved locally.'},
      {id='again',type='button',text=state.finished and 'Play again' or 'Next stage',shortcut='Return'},
      {id='home',type='button',text='Return to Workshop',shortcut='Escape'},
    }}).ok)
  end,
  onFrame=function()
    for _,event in ipairs(engine.uiEvents()) do
      if event.id=='again' then
        if state.finished then state.begin(1) end
        assert(engine.transition('arena').ok)
      end
      if event.id=='home' then assert(engine.transition('menu').ok) end
    end
  end,
}
