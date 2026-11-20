local engine=require('engine')
local controllers={}
for _,scene in ipairs(engine.packageInfo().scenes) do
  controllers[scene.id]=require(scene.controller)
end
local callbacks={}
for _,name in ipairs({'onGameStart','onLevelLoad','onLevelStart','onFrame','onObjectFrame','onLevelUnload','onGameShutdown'}) do
  callbacks[name]=function(ctx)
    local controller=controllers[engine.sceneInfo().id]
    if controller and controller[name] then return controller[name](ctx) end
  end
end
return callbacks
