#include "../shared/script/pangea_script_backend.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void load(PangeaScriptBackend* backend, const char* source)
{
	char error[1024] = {0};
	PangeaScriptStatus status = PangeaScriptBackend_Load(backend, source, error, sizeof(error));
	if (status != PANGEA_SCRIPT_OK) fprintf(stderr, "load: %s\n", error);
	assert(status == PANGEA_SCRIPT_OK);
}

static void frame(PangeaScriptBackend* backend, unsigned int number, bool budgetError)
{
	char error[1024] = {0};
	PangeaScriptFrameContext context = {.frameNum = number, .levelTimeSeconds = (float)number};
	PangeaScriptStatus status = PangeaScriptBackend_CallFrameHook(backend, &context, error, sizeof(error));
	if (budgetError)
	{
		assert(status == PANGEA_SCRIPT_BUDGET_EXCEEDED);
		assert(strstr(error, "instruction budget"));
		return;
	}
	if (status != PANGEA_SCRIPT_OK) fprintf(stderr, "frame %u: %s\n", number, error);
	assert(status == PANGEA_SCRIPT_OK);
}

static void test_close_suspended_task(PangeaScriptBackend* backend)
{
	load(backend,
		"local thread,task local closed=0 "
		"return {onFrame=function(ctx) if ctx.frameNum==1 then "
		"task=pangea.task.start(function() thread=coroutine.running() "
		"local guard <close> = setmetatable({},{__close=function() closed=closed+1 end}) "
		"pangea.task.wait(1) error('closed task resumed') end) "
		"assert(coroutine.close(thread)) assert(closed==1) "
		"assert(not pangea.task.isActive(task)) assert(not pangea.task.cancel(task)) "
		"assert(coroutine.close(thread)) "
		"else assert(closed==1 and not pangea.task.isActive(task)) end end}");
	frame(backend, 1, false);
	frame(backend, 2, false);
	frame(backend, 3, false);
}

static void test_close_error_retires_task(PangeaScriptBackend* backend)
{
	load(backend,
		"local thread,task local closed=0 "
		"return {onFrame=function(ctx) if ctx.frameNum==1 then "
		"task=pangea.task.start(function() thread=coroutine.running() "
		"local guard <close> = setmetatable({},{__close=function() closed=closed+1 error('close failure') end}) "
		"pangea.task.wait(1) error('closed task resumed') end) "
		"local ok,message=coroutine.close(thread) assert(not ok and message:find('close failure')) "
		"assert(closed==1 and not pangea.task.isActive(task)) "
		"else assert(closed==1 and not pangea.task.isActive(task)) end end}");
	frame(backend, 1, false);
	frame(backend, 2, false);
}

static void test_running_task_close_preserves_task(PangeaScriptBackend* backend)
{
	load(backend,
		"local task local done=false return {onFrame=function(ctx) if ctx.frameNum==1 then "
		"task=pangea.task.start(function() local thread=coroutine.running() "
		"local ok,message=pcall(coroutine.close,thread) "
		"assert(not ok and message:find('running')) pangea.task.wait(1) "
		"assert(pangea.task.isActive(task)) done=true end) "
		"assert(pangea.task.isActive(task)) "
		"else assert(done and not pangea.task.isActive(task)) end end}");
	frame(backend, 1, false);
	frame(backend, 2, false);
}

static void test_close_cancellation_keeps_replacement(PangeaScriptBackend* backend)
{
	load(backend,
		"local thread,task,child local done=false "
		"return {onFrame=function(ctx) if ctx.frameNum==1 then "
		"task=pangea.task.start(function() thread=coroutine.running() "
		"local guard <close> = setmetatable({},{__close=function() "
		"assert(pangea.task.cancel(task)) "
		"child=pangea.task.start(function() pangea.task.wait(1) done=true end) end}) "
		"pangea.task.wait(10) end) "
		"assert(coroutine.close(thread)) assert(not pangea.task.isActive(task)) "
		"assert(pangea.task.isActive(child)) "
		"else assert(done and not pangea.task.isActive(child)) end end}");
	frame(backend, 1, false);
	frame(backend, 2, false);
}

static void test_ordinary_and_cancelled_coroutine_close(PangeaScriptBackend* backend)
{
	load(backend,
		"return {onFrame=function() "
		"for _,fails in ipairs({false,true}) do local closed=0 "
		"local thread=coroutine.create(function() "
		"local guard <close> = setmetatable({},{__close=function() closed=closed+1 "
		"if fails then error('ordinary close error') end end}) coroutine.yield(42) end) "
		"local ok,value=coroutine.resume(thread) assert(ok and value==42) "
		"local success,message=coroutine.close(thread) assert(closed==1) "
		"assert(success==not fails) if fails then assert(message:find('ordinary close error')) end end "
		"local thread local task=pangea.task.start(function() thread=coroutine.running() pangea.task.wait(100) end) "
		"assert(pangea.task.cancel(task)) assert(coroutine.close(thread)) end}");
	frame(backend, 1, false);
	frame(backend, 2, false);
}

static void test_close_metamethod_budget(PangeaScriptBackend* backend)
{
	const char* prefixes[] = {"local task=pangea.task.start(function()", "coroutine.resume(coroutine.create(function()"};
	const char* suffixes[] = {"pangea.task.wait(100) end)", "coroutine.yield() end))"};
	for (int i = 0; i < 2; i++)
	{
		char source[1024];
		snprintf(source, sizeof(source),
			"local thread,task return {onFrame=function(ctx) if ctx.frameNum==1 then %s "
			"thread=coroutine.running() local guard <close> = setmetatable({},{__close=function() while true do end end}) %s "
			"pcall(coroutine.close,thread) error('budget swallowed') end end}", prefixes[i], suffixes[i]);
		load(backend, source);
		frame(backend, 1, true);
		frame(backend, 2, false);
	}
}

int main(void)
{
	PangeaScriptGameInfo game = {.gameId = "OttoMatic-Android", .gameName = "Task close"};
	PangeaScriptBackend* backend = PangeaScriptBackend_Create(&game);
	assert(backend);
	test_close_suspended_task(backend);
	test_close_error_retires_task(backend);
	test_running_task_close_preserves_task(backend);
	test_close_cancellation_keeps_replacement(backend);
	test_ordinary_and_cancelled_coroutine_close(backend);
	test_close_metamethod_budget(backend);
	PangeaScriptBackend_Destroy(backend);
	puts("Task close tests passed");
	return 0;
}
