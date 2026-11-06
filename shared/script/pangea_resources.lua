local currentOwner, notices, withOwner = ...
local p = require("pangea")
local resources, groups = {}, {}
local pending, eventIndex, watchIndex, watched = {}, 1, 0, {}
local function result(ok, message)
  return {ok=ok, code=ok and 0 or 5, reason=ok and "ok" or "bad-argument", message=message or ""}
end
local function key(handle) return handle.id .. ":" .. handle.generation end
local function finite(value)
  return type(value)=="number" and value==value and value>-math.huge and value<math.huge
end
local function active(values, predicate)
  local retained={}
  for _, value in ipairs(values) do if predicate(value) then retained[#retained+1]=value end end
  return retained
end

function resources.create(options)
  if options~=nil and type(options)~="table" then return nil, result(false, "Resource options must be a table") end
  options = options or {}
  if options.owner and not p.object.exists(options.owner) then return nil, result(false, "Resource owner is stale") end
  if #groups >= 64 then return nil, result(false, "Resource group capacity reached") end
  if options.checkpoint~=nil and options.checkpoint~="clear" and options.checkpoint~="retain" then return nil,result(false,"Checkpoint policy must be clear or retain") end
  if options.scope~=nil and options.scope~="level" and options.scope~="object" then return nil,result(false,"Resource scope must be level or object") end
  local owner=options.owner or currentOwner()
  if options.scope=="level" then owner=nil end
  if options.scope=="object" and not owner then return nil,result(false,"Object scope requires an owner") end
  local group = {owner=owner, objects={}, timers={}, tasks={}, controls={}, watches={}, closed=false, checkpoint=options.checkpoint or "clear"}
  local keepOnOwnerDestroy = options.keepOnOwnerDestroy == true

  function group:track(handle)
    if self.closed or not p.object.exists(handle) then return result(false, "A live object and open group are required") end
    self.objects=active(self.objects,p.object.exists)
    if #self.objects >= 256 then return result(false, "Resource group object capacity reached") end
    for _, existing in ipairs(self.objects) do if key(existing)==key(handle) then return result(true) end end
    if keepOnOwnerDestroy or not self.owner and currentOwner() then
      local released=p.object.releaseOwnership(handle)
      if not released.ok then return released end
    end
    self.objects[#self.objects+1] = handle
    return result(true)
  end

  function group:forget(handle)
    local retained = {}
    for _, existing in ipairs(self.objects) do if key(existing)~=key(handle) then retained[#retained+1]=existing end end
    self.objects = retained
  end

  function group:hud(handle)
    self.hudHandles=active(self.hudHandles,p.ui.isActive)
    if self.closed or not p.ui.isActive(handle) or #self.hudHandles>=256 then return result(false,"A live HUD handle and open group are required") end
    for _, existing in ipairs(self.hudHandles) do if existing.id==handle.id and existing.generation==handle.generation then return result(true) end end
    self.hudHandles[#self.hudHandles+1]=handle
    return result(true)
  end
  group.hudHandles={}
  group.subscriptions={}

  function group:on(event, callback)
    self.subscriptions=active(self.subscriptions,p.events.isActive)
    if self.closed or #self.subscriptions>=128 then return nil,result(false,"Subscription group is closed or full") end
    local subscription,status=withOwner(self.owner,p.events.on,event,callback)
    if subscription then self.subscriptions[#self.subscriptions+1]=subscription end
    return subscription,status
  end

  function group:off(subscription)
    local removed=p.events.off(subscription)
    self.subscriptions=active(self.subscriptions,p.events.isActive)
    return removed
  end

  function group:control(handle)
    self.controls=active(self.controls,function(lease) return p.object.hasControl(lease.handle,lease.token) end)
    if self.closed or #self.controls >= 256 then return result(false, "Control group is closed or full") end
    local acquired = withOwner(self.owner,p.object.acquireControl,handle)
    if acquired.ok then self.controls[#self.controls+1]={handle=handle,token=acquired.token} end
    return acquired
  end

  function group:every(seconds, callback)
    self.timers=active(self.timers,p.time.isActive)
    if self.closed or #self.timers >= 256 or not finite(seconds) or seconds<=0 or type(callback)~="function" then
      return nil, result(false, "Timer requires an open group, positive interval and callback")
    end
    local timer,status = withOwner(self.owner,p.time.every,seconds,callback)
    if timer then self.timers[#self.timers+1]=timer end
    return timer,status
  end

  function group:task(callback)
    self.tasks=active(self.tasks,p.task.isActive)
    if self.closed or #self.tasks >= 256 or type(callback)~="function" then return nil, result(false, "Task requires an open group and callback") end
    local task,status = withOwner(self.owner,p.task.start,callback)
    if task then self.tasks[#self.tasks+1]=task end
    return task,status
  end

  function group:sequence(steps, onComplete)
    if type(steps)~="table" or #steps>256 or onComplete~=nil and type(onComplete)~="function" then return nil, result(false, "Sequence requires bounded steps and an optional completion callback") end
    for _, step in ipairs(steps) do if type(step)~="function" then return nil, result(false, "Sequence steps must be functions") end end
    return self:task(function()
      local outcome=result(true)
      for _, step in ipairs(steps) do
        if self.closed then return end
        outcome=step(self) or result(true)
        if not outcome.ok or outcome.blocked then break end
      end
      if not self.closed and onComplete then onComplete(outcome) end
    end)
  end

  function group:livingCount()
    local count = 0
    for _, handle in ipairs(self.objects) do
      local state = p.object.lifeState(handle)
      if state == "unknown" then return nil, result(false, "An object's combat lifecycle is unavailable") end
      if state == "alive" then count=count+1 end
    end
    return count, result(true)
  end

  function group:watch(handle, callbacks)
    if self.closed or #self.watches >= 256 then return result(false, "Watch group is closed or full") end
    if not p.object.exists(handle) or type(callbacks)~="table" or callbacks.onDeath~=nil and type(callbacks.onDeath)~="function" or callbacks.onRemoved~=nil and type(callbacks.onRemoved)~="function" then
      return result(false, "Watch requires a live handle and callback table")
    end
    self.watches[#self.watches+1]={handle=handle,callbacks=callbacks}
    return result(true)
  end

  function group:clear(reason)
    if self.closed then return result(true) end
    self.closed=true
    local restored=true
    local failedHud={}
    for _, subscription in ipairs(self.subscriptions) do p.events.off(subscription) end
    self.subscriptions={}
    for _, handle in ipairs(self.hudHandles) do
      if p.ui.isActive(handle) and not p.ui.remove(handle).ok then restored=false; failedHud[#failedHud+1]=handle end
    end
    self.hudHandles=failedHud
    for _, timer in ipairs(self.timers) do p.time.cancel(timer) end
    for _, task in ipairs(self.tasks) do p.task.cancel(task) end
    local failedControls, failedObjects = {}, {}
    for _, lease in ipairs(self.controls) do
      if p.object.exists(lease.handle) and p.object.hasControl(lease.handle,lease.token) then
        if not p.object.releaseControl(lease.handle,lease.token).ok then restored=false; failedControls[#failedControls+1]=lease end
      end
    end
    if not (reason=="owner-destroy" and keepOnOwnerDestroy) then
      for _, handle in ipairs(self.objects) do
        if p.object.exists(handle) and not p.object.deleteResult(handle).ok then restored=false; failedObjects[#failedObjects+1]=handle end
      end
    end
    self.objects, self.controls, self.timers, self.tasks, self.watches = failedObjects, failedControls, {}, {}, {}
    self.closed=restored
    local retained={}
    for _, existing in ipairs(groups) do if existing~=self or not restored then retained[#retained+1]=existing end end
    groups=retained
    return result(restored, restored and "" or "One or more native resources could not be released")
  end

  groups[#groups+1]=group
  return group, result(true)
end

local function prepare_notices()
  watched={}
  for _, group in ipairs(groups) do
    for _, watch in ipairs(group.watches) do
      local id=key(watch.handle)
      watched[id]=watched[id] or {}
      watched[id][#watched[id]+1]={group=group,watch=watch}
    end
  end
  pending,eventIndex,watchIndex=notices(),1,0
  resources._pending=#pending>0
end

local function deliver_watch(event)
  local entries=watched[key(event.object)] or {}
  watchIndex=watchIndex+1
  local entry=entries[watchIndex]
  if not entry then eventIndex=eventIndex+1; watchIndex=0; return false end
  local group,watch=entry.group,entry.watch
  if group.closed then return false end
  local callback=event.death and watch.callbacks.onDeath or not event.death and watch.callbacks.onRemoved
  if not event.death then watch.removed=true end
  if not callback then return false end
  local ok,message=pcall(withOwner,group.owner,callback,watch.handle,event)
  return true,not ok and message or nil
end

function resources._update()
  local executed=false
  local failure
  if not resources._pending then prepare_notices() end
  while eventIndex<=#pending do
    local event=pending[eventIndex]
    if event.event then
      eventIndex=eventIndex+1
      local ok,delivered=pcall(p.events.emit,"player."..event.event,event)
      if not ok then failure=delivered else executed=executed or delivered>0 end
    else
      local called,message=deliver_watch(event)
      executed=executed or called
      failure=message or failure
    end
  end
  pending,watched={},{}
  resources._pending=false
  for _, group in ipairs(groups) do
    group.watches=active(group.watches,function(watch) return not watch.removed end)
  end
  if failure then error(failure,0) end
  return executed
end

function resources._cleanup(owner, reason)
  local snapshot={table.unpack(groups)}
  for _, group in ipairs(snapshot) do
    if (not owner or group.owner and key(owner)==key(group.owner)) and not (reason=="checkpoint-reset" and group.checkpoint=="retain") then
      local released=group:clear(reason)
      if not released.ok then p.log.warn(released.message) end
    end
  end
end

function resources.fade(handle, opacity, seconds)
  local initial=p.object.opacity(handle)
  if not initial or not finite(seconds) or seconds<=0 or not finite(opacity) or opacity<0 or opacity>1 then return result(false, "Fade requires supported opacity and a positive duration") end
  local started=p.time.level()
  while p.object.exists(handle) do
    local t=math.min(1,(p.time.level()-started)/seconds)
    local applied=p.object.setOpacityResult(handle,initial+(opacity-initial)*t)
    if not applied.ok or t==1 then return applied end
    p.task.wait(0)
  end
  return result(false, "Object was removed during fade")
end

function resources.move(handle, destination, seconds, category)
  local function failed(message)
    local status=result(false,message)
    status.contacts={}
    return status
  end
  local origin=p.object.position(handle)
  if not origin or not finite(seconds) or seconds<=0 or type(destination)~="table" or not finite(destination.x) or not finite(destination.y) or not finite(destination.z) then return failed("Movement requires a live object, finite destination and positive duration") end
  local started=p.time.level()
  while p.object.exists(handle) do
    local t=math.min(1,(p.time.level()-started)/seconds)
    local position=p.object.position(handle)
    local moved=p.object.moveKinematic(handle,{
      x=origin.x+(destination.x-origin.x)*t-position.x,
      y=origin.y+(destination.y-origin.y)*t-position.y,
      z=origin.z+(destination.z-origin.z)*t-position.z,
    },category or "solid")
    if not moved.ok or moved.blocked or t==1 then return moved end
    p.task.wait(0)
  end
  return failed("Object was removed during movement")
end

return resources
