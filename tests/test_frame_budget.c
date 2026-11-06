#include "../shared/script/pangea_script_backend.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#endif

static int nativeCalls;

static PangeaScriptStatus save_value(const char* key, const unsigned char* bytes, int length)
{
	(void)key; (void)bytes; (void)length;
	nativeCalls++;
	return PANGEA_SCRIPT_OK;
}

static int exhaust_objects(PangeaScriptBackend* backend)
{
	char error[1024] = {0};
	PangeaScriptObjectFrameContext object = {0};
	PangeaScriptObjectFrameResult result = {0};
	for (int i = 0; i < 10001; i++)
	{
		PangeaScriptStatus status = PangeaScriptBackend_CallObjectFrameHook(backend, &object, &result, error, sizeof(error));
		if (status == PANGEA_SCRIPT_OK) continue;
		assert(status == PANGEA_SCRIPT_BUDGET_EXCEEDED);
		assert(strstr(error, "aggregate frame instruction budget"));
		return i;
	}
	assert(!"aggregate budget never exhausted");
	return 0;
}

static void test_short_callbacks_and_reload(PangeaScriptBackend* backend)
{
	const char* source = "return {onObjectFrame=function() end}";
	char error[1024] = {0};
	assert(PangeaScriptBackend_Load(backend, source, error, sizeof(error)) == PANGEA_SCRIPT_OK);
	PangeaScriptFrameContext frame = {.frameNum = 1};
	assert(PangeaScriptBackend_CallFrameHook(backend, &frame, error, sizeof(error)) == PANGEA_SCRIPT_OK);
	assert(exhaust_objects(backend) > 100);
	assert(PangeaScriptBackend_CallFrameHook(backend, &frame, error, sizeof(error)) == PANGEA_SCRIPT_BUDGET_EXCEEDED);
	assert(PangeaScriptBackend_Reload(backend, source, error, sizeof(error)) == PANGEA_SCRIPT_OK);
	assert(exhaust_objects(backend) == 0);
	PangeaScriptBackend* candidate = NULL;
	assert(PangeaScriptBackend_Stage(backend, source, &candidate, error, sizeof(error)) == PANGEA_SCRIPT_OK);
	PangeaScriptBackend_Activate(candidate, backend);
	assert(exhaust_objects(candidate) == 0);
	PangeaScriptBackend_Destroy(candidate);
	frame.frameNum++;
	assert(PangeaScriptBackend_CallFrameHook(backend, &frame, error, sizeof(error)) == PANGEA_SCRIPT_OK);
	assert(exhaust_objects(backend) > 100);
}

static void test_timers_tasks_and_nested_events(PangeaScriptBackend* backend)
{
	char error[1024] = {0};
	const char* source =
		"local function work() local n=0 for i=1,50 do n=n+i end end "
		"pangea.events.on('work',work) "
		"for i=1,128 do pangea.time.after(0,function() pangea.events.emit('work') end) end "
		"return {onFrame=function() for i=1,64 do pangea.task.start(function() "
		"pangea.task.wait(0) pangea.events.emit('work') end) end end, "
		"onObjectFrame=function() pangea.events.emit('work') end}";
	assert(PangeaScriptBackend_Load(backend, source, error, sizeof(error)) == PANGEA_SCRIPT_OK);
	PangeaScriptFrameContext frame = {.frameNum = 1};
	assert(PangeaScriptBackend_CallFrameHook(backend, &frame, error, sizeof(error)) == PANGEA_SCRIPT_OK);
	int afterTimers = exhaust_objects(backend);
	frame.frameNum++;
	assert(PangeaScriptBackend_CallFrameHook(backend, &frame, error, sizeof(error)) == PANGEA_SCRIPT_OK);
	int afterTasks = exhaust_objects(backend);
	frame.frameNum++;
	/* Existing tasks consume the same allowance on the next frame too. */
	assert(PangeaScriptBackend_CallFrameHook(backend, &frame, error, sizeof(error)) == PANGEA_SCRIPT_OK);
	assert(afterTimers > 0 && afterTasks > afterTimers);
}

static void test_public_host_recovery(const PangeaScriptGameInfo* game)
{
#ifdef __EMSCRIPTEN__
	EM_ASM({ FS.mkdirTree("Data/Scripts/dist"); });
#else
	assert(system("mkdir -p Data/Scripts/dist") == 0);
#endif
	const char* path = "Data/Scripts/dist/frame-budget-test.lua";
	FILE* file = fopen(path, "w");
	assert(file);
	assert(fputs("return {onDamage=function() pangea.persistence.set('counter',1,true) end}", file) >= 0);
	assert(fclose(file) == 0);
	assert(PangeaScript_Init(game) == PANGEA_SCRIPT_OK);
	assert(PangeaScript_SetStartupScript(path) == PANGEA_SCRIPT_OK);
	PangeaScriptFrameContext frame = {.frameNum = 1};
	assert(PangeaScript_CallFrameHook(&frame) == PANGEA_SCRIPT_OK);
	PangeaScriptDamageContext damage = {.damage = 1};
	PangeaScriptDamageResult result = {0};
	int accepted = 0;
	for (; accepted < 10001; accepted++)
	{
		PangeaScriptStatus status = PangeaScript_CallDamageHook(&damage, &result);
		if (status == PANGEA_SCRIPT_OK) continue;
		assert(status == PANGEA_SCRIPT_BUDGET_EXCEEDED);
		break;
	}
	assert(accepted > 100 && accepted < 10001);
	int calls = nativeCalls;
	for (int i = 0; i < 10; i++) assert(PangeaScript_CallDamageHook(&damage, &result) == PANGEA_SCRIPT_BUDGET_EXCEEDED);
	assert(nativeCalls == calls);
	frame.frameNum++;
	assert(PangeaScript_CallFrameHook(&frame) == PANGEA_SCRIPT_OK);
	assert(PangeaScript_CallDamageHook(&damage, &result) == PANGEA_SCRIPT_OK);
	assert(nativeCalls == calls + 1);
	PangeaScript_Shutdown();
	assert(remove(path) == 0);
}

static void test_quota_errors_escape_protected_calls(PangeaScriptBackend* backend)
{
	const char* probes[] = {
		"while true do pcall(function() local n=0 for i=1,10000 do n=n+i end end) end",
		"while true do xpcall(function() while true do end end,function() while true do end end) end",
		"while true do coroutine.resume(coroutine.create(function() while true do end end)) end",
		"while true do coroutine.resume(coroutine.running()) end",
		"while true do pcall(coroutine.wrap(function() while true do end end)) end",
		"pangea.task.start(function() while true do pcall(function() while true do end end) end end)",
	};
	char source[1024], error[1024];
	for (size_t i = 0; i < sizeof(probes) / sizeof(probes[0]); i++)
	{
		snprintf(source, sizeof(source), "return {onFrame=function() %s end}", probes[i]);
		assert(PangeaScriptBackend_Load(backend, source, error, sizeof(error)) == PANGEA_SCRIPT_OK);
		PangeaScriptFrameContext frame = {.frameNum = 1};
		assert(PangeaScriptBackend_CallFrameHook(backend, &frame, error, sizeof(error)) == PANGEA_SCRIPT_BUDGET_EXCEEDED);
		assert(strstr(error, "instruction budget"));
	}
	const char* ordinary =
		"local thread=coroutine.create(function(value) coroutine.yield(value,2) return 3 end) "
		"local ok,a,b=coroutine.resume(thread,42) assert(ok and a==42 and b==2) "
		"local ok,value=coroutine.resume(thread) assert(ok and value==3) "
		"local ok,message=pcall(function() error('ordinary') end) assert(not ok and message:find('ordinary')) "
		"local ok,message=xpcall(function() error('original') end,function() return 'handled' end) assert(not ok and message=='handled') "
		"return {onFrame=function() pangea.task.start(function() local ok,value=pcall(function() pangea.task.wait(0) return 42 end) "
		"assert(ok and value==42) local ok,value=xpcall(function() pangea.task.wait(0) return 24 end,function(e) return e end) "
		"assert(ok and value==24) end) end}";
	assert(PangeaScriptBackend_Load(backend, ordinary, error, sizeof(error)) == PANGEA_SCRIPT_OK);
	for (unsigned int i = 1; i <= 3; i++)
	{
		PangeaScriptFrameContext frame = {.frameNum = i};
		assert(PangeaScriptBackend_CallFrameHook(backend, &frame, error, sizeof(error)) == PANGEA_SCRIPT_OK);
	}
}

static void test_saved_task_threads_remain_budgeted(PangeaScriptBackend* backend)
{
	const char* resumes[] = {
		"coroutine.resume(thread)",
		"pcall(coroutine.resume,thread)",
		"pangea.task.cancel(task) coroutine.resume(thread)",
	};
	char source[1024], error[1024];
	for (size_t i = 0; i < sizeof(resumes) / sizeof(resumes[0]); i++)
	{
		snprintf(source, sizeof(source),
			"local thread,task return {onFrame=function(ctx) "
			"if ctx.frameNum==1 then task=pangea.task.start(function() "
			"thread=coroutine.running() pangea.task.wait(100) while true do end end) "
			"elseif ctx.frameNum==2 then %s end end}", resumes[i]);
		assert(PangeaScriptBackend_Load(backend, source, error, sizeof(error)) == PANGEA_SCRIPT_OK);
		for (unsigned int frameNum = 1; frameNum <= 3; frameNum++)
		{
			PangeaScriptFrameContext frame = {.frameNum = frameNum};
			PangeaScriptStatus expected = frameNum == 2 ? PANGEA_SCRIPT_BUDGET_EXCEEDED : PANGEA_SCRIPT_OK;
			assert(PangeaScriptBackend_CallFrameHook(backend, &frame, error, sizeof(error)) == expected);
			if (frameNum == 2) assert(strstr(error, "instruction budget"));
		}
	}
}

int main(void)
{
	PangeaScriptGameInfo game = {.gameId = "OttoMatic-Android", .gameName = "Frame budget", .savePersistent = save_value};
	PangeaScriptBackend* backend = PangeaScriptBackend_Create(&game);
	assert(backend);
	test_short_callbacks_and_reload(backend);
	test_timers_tasks_and_nested_events(backend);
	test_quota_errors_escape_protected_calls(backend);
	test_saved_task_threads_remain_budgeted(backend);
	PangeaScriptBackend_Destroy(backend);
	test_public_host_recovery(&game);
	puts("Aggregate frame budget tests passed");
	return 0;
}
