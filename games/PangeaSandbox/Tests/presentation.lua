local engine = require('engine')
assert(not engine.presentation({nodes={}}).ok, 'staging mutated live presentation')
return {onLevelStart=function()
  assert(engine.presentation({referenceWidth=640,referenceHeight=480,nodes={
    {type='rectangle',id='overlay',view=1,x=16,y=16,width=200,height=80,layer=20,
     color={r=.5,g=.25,b=.75,a=.8},anchorX=0,anchorY=0,pivotX=0,pivotY=0,blend='alpha'},
    {type='rectangle',id='player2',view=2,anchorX=1,anchorY=1,pivotX=1,pivotY=1,width=40,height=40,rotation=.2},
  }}).ok)
  assert(not engine.presentation({nodes={{type='sprite',image='image:0@1'}}}).ok)
  assert(not engine.presentation({nodes={{type='text',font='missing',text='test'}}}).ok)
  assert(not engine.presentation({nodes={{type='rectangle',width=-1}}}).ok)
  assert(not engine.presentation({nodes={{type='rectangle',view=5}}}).ok)
  assert(not engine.presentation({nodes={{type='rectangle',blend='weird'}}}).ok)
  assert(not engine.presentation({nodes={{type='rectangle',text=string.char(0xc0,0xaf)}}}).ok)
  assert(not engine.presentation({nodes={{type='rectangle',id='same'},{type='rectangle',id='same'}}}).ok)
  assert(not engine.presentation({referenceWidth=0,nodes={}}).ok)
  assert(not engine.image('../../not-allowed.png').ok)
  assert(not engine.releaseImage('image:0@1').ok)
  assert(not engine.releaseFont('missing').ok)
  assert(not engine.font({id='bad',image='missing',lineHeight=12,glyphs={}}).ok)
  assert(engine.measureText('missing','text')==nil)
  assert(engine.presentation({nodes={}}).ok)
end}
