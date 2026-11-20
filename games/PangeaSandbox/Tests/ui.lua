local engine=require('engine')
local p=require('pangea')
assert(not engine.ui({title='Staged',widgets={}}).ok)
return {onLevelStart=function()
  local good={title='UI validation',modal=true,widgets={
    {id='text',type='text',text='Safe text <script> is text.'},
    {id='play',type='button',text='Play',shortcut='Return'},
    {id='health',type='meter',text='Health',value=5,max=10},
  }}
  assert(engine.ui(good).ok)
  assert(not engine.ui({widgets={{id='duplicate',type='text',text='A'},{id='duplicate',type='button',text='B'}}}).ok)
  assert(not engine.ui({widgets={{id='meter',type='meter',text='Bad',value=2,max=1}}}).ok)
  assert(not engine.ui({widgets={{id='shortcut',type='button',text='Bad',shortcut='not a key'}}}).ok)
  assert(not engine.ui({widgets={{id='text',type='text',text=string.rep('x',256)}}}).ok)
  local widgets={}
  for i=1,65 do widgets[i]={id='row'..i,type='text',text='Over budget'} end
  assert(not engine.ui({widgets=widgets}).ok)
  local actor=p.spawn.scriptedResult('box',{x=0,y=0,z=0},{placement='world'}).primary
  assert(actor)
  assert(engine.body(actor,{mode='dynamic',halfExtents={x=1,y=2,z=1}}).ok)
  assert(not engine.body(actor,{mode='static',halfExtents={x=-1,y=2,z=1}}).ok)
  assert(engine.bodyInfo(actor).mode=='dynamic','invalid body changed live data')
  assert(not engine.body(actor,{mode='static',layer='unknown'}).ok)
  assert(not engine.color(actor,{r=2,g=0,b=0,a=1}).ok)
  assert(not engine.asset(''))
end}
