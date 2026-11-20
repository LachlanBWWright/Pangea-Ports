local p=require('pangea')
local engine=require('engine')
local state=require('game.state')
local prop
local options=false
local function show()
  local widgets=options and {
    {id='explain',type='text',text='Assist reduces damage. Progress is saved between sessions.'},
    {id='assist',type='button',text='Assist: '..(state.assist and 'on' or 'off')},
    {id='back',type='button',text='Back',shortcut='Escape'},
  } or {
    {id='intro',type='text',text='SIGNAL / Recover the light. Silence the sentinels.'},
    {id='play',type='button',text='Enter the collision garden',shortcut='Return'},
    {id='continue',type='button',text='Continue / stage '..state.unlocked,disabled=state.unlocked==1},
    {id='options',type='button',text='Options'},
    {id='guide',type='text',text='Three stages. WASD / Space / J, or stick / south / east. Best score '..state.best},
  }
  assert(engine.ui({title='Pangea Workshop',modal=true,widgets=widgets}).ok)
end
return {
  onLevelStart=function()
    state.load(); options=false
    engine.title('Pangea Workshop')
    local spawned=p.spawn.scriptedResult('box',{x=500,y=160,z=500},{placement='world'})
    assert(spawned.ok,spawned.message); prop=spawned.primary
    assert(p.object.setScaleResult(prop,90).ok)
    assert(engine.camera({x=1050,y=620,z=1100},{x=500,y=80,z=500}).ok)
    show()
  end,
  onFrame=function(ctx)
    assert(p.object.setRotationResult(prop,{x=.2,y=ctx.levelTimeSeconds*.5,z=.15}).ok)
    for _,event in ipairs(engine.uiEvents()) do
      if event.id=='play' or event.id=='continue' then
        state.begin(event.id=='continue' and state.unlocked or 1)
        assert(engine.transition('arena').ok)
      elseif event.id=='options' then options=true; show()
      elseif event.id=='back' then options=false; show()
      elseif event.id=='assist' then state.toggleAssist(); show() end
    end
  end,
}
