local engine=require('engine')
local paused=false
local function controls()
  assert(engine.pause(paused).ok)
  assert(engine.ui({title='Engine foundation',widgets={
    {id='description',type='text',text='A neutral scene for authoring scripted Pangea content.'},
    {id='pause',type='button',text=paused and 'Resume' or 'Pause',shortcut='Escape'},
  }}).ok)
end
return {
  onLevelStart=function()
    paused=false
    assert(engine.title('Pangea Engine').ok)
    assert(engine.camera({x=1100,y=800,z=1300},{x=500,y=0,z=500}).ok)
    controls()
  end,
  onFrame=function()
    for _,event in ipairs(engine.uiEvents()) do
      if event.id=='pause' then paused=not paused; controls() end
    end
  end,
}
