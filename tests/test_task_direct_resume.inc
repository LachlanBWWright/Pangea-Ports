static void test_direct_task_deadlines_and_ownership(PangeaScriptBackend* backend)
{
	char error[1024] = {0};
	const char* deadlines =
		"local thread local ended=false "
		"local id=pangea.task.start(function() thread=coroutine.running() "
		"pangea.task.wait(100) pangea.task.wait(10) ended=true end) "
		"return {onFrame=function(ctx) if ctx.frameNum==1 then "
		"local ok,delay=coroutine.resume(thread) assert(ok and delay==10) "
		"elseif ctx.frameNum==2 then assert(ended and not pangea.task.isActive(id)) end end}";
	assert(PangeaScriptBackend_Load(backend, deadlines, error, sizeof(error)) == PANGEA_SCRIPT_OK);
	call_frame(backend, 1, 1);
	call_frame(backend, 2, 11);
	const char* ownership =
		"local thread,child,unowned return {onObjectFrame=function() "
		"pangea.task.start(function() thread=coroutine.running() pangea.task.wait(100) "
		"child=pangea.time.after(100,function() end) pangea.task.wait(100) end) end,"
		"onFrame=function(ctx) if ctx.frameNum==1 then assert(coroutine.resume(thread)) "
		"assert(pangea.time.isActive(child)) unowned=pangea.time.after(100,function() end) "
		"else assert(not pangea.time.isActive(child)) assert(pangea.time.isActive(unowned)) end end}";
	assert(PangeaScriptBackend_Load(backend, ownership, error, sizeof(error)) == PANGEA_SCRIPT_OK);
	PangeaScriptObjectFrameContext object = {.object = {.id = 1, .generation = 1}, .event = "spawn"};
	PangeaScriptObjectFrameResult result = {0};
	assert(PangeaScriptBackend_CallObjectFrameHook(backend, &object, &result, error, sizeof(error)) == PANGEA_SCRIPT_OK);
	call_frame(backend, 1, 1);
	PangeaScriptBackend_ClearObjectResources(backend, object.object);
	call_frame(backend, 2, 2);
	const char* invalid =
		"local thread local id=pangea.task.start(function() thread=coroutine.running() "
		"pangea.task.wait(100) coroutine.yield('invalid delay') end) "
		"return {onFrame=function(ctx) if ctx.frameNum==1 then "
		"local ok,message=coroutine.resume(thread) assert(not ok and message:find('finite')) "
		"assert(not pangea.task.isActive(id)) end end}";
	assert(PangeaScriptBackend_Load(backend, invalid, error, sizeof(error)) == PANGEA_SCRIPT_OK);
	call_frame(backend, 1, 1);
	call_frame(backend, 2, 101);
}
