#include "../shared/script/pangea_script_backend.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char snapshot[65536];

static const char* inspect(PangeaScriptBackend* backend)
{
	PangeaInspectorJSON json = {snapshot, sizeof(snapshot), 0, false};
	PangeaScriptBackend_WriteInspector(backend, &json);
	assert(!json.overflow);
	return snapshot;
}

static void frame(PangeaScriptBackend* backend, unsigned int number)
{
	PangeaScriptFrameContext context = {.levelNum = 2, .frameNum = number, .deltaSeconds = .1f, .levelTimeSeconds = (float)number};
	char error[2048] = {0};
	assert(PangeaScriptBackend_CallFrameHook(backend, &context, error, sizeof(error)) == PANGEA_SCRIPT_OK);
}

static void assert_instruction_totals(const char* json)
{
	const char* current = strstr(json, "\"frame\":{");
	assert(current);
	const char* limit = strstr(current, "\"previousFrame\":");
	assert(limit);
	const char* total = strstr(current, "\"instructions\":");
	assert(total && total < limit);
	unsigned long expected = strtoul(total + strlen("\"instructions\":"), NULL, 10);
	const char* unattributed = strstr(current, "\"unattributedInstructions\":");
	assert(unattributed && unattributed < limit);
	unsigned long sum = strtoul(unattributed + strlen("\"unattributedInstructions\":"), NULL, 10);
	for (const char* entry = strstr(total + 1, "\"instructions\":"); entry && entry < limit; entry = strstr(entry + 1, "\"instructions\":"))
		sum += strtoul(entry + strlen("\"instructions\":"), NULL, 10);
	assert(expected > 0 && expected == sum);
}

static void test_bounded_inspector(void)
{
	PangeaScriptGameInfo game = {.gameId = "OttoMatic-Android", .gameName = "Bounded diagnostics"};
	assert(PangeaScript_Init(&game) == PANGEA_SCRIPT_OK);
	PangeaScriptObjectHandle objects[64];
	for (int i = 0; i < 64; i++)
		assert(PangeaScript_RegisterScriptedObject("diagnostics.object", 0, 0, 0, &objects[i]) == PANGEA_SCRIPT_OK);
	FILE* file = fopen("diagnostics-large.lua", "w");
	assert(file);
	assert(fputs("local callbacks={} for i=1,64 do callbacks[i]=assert(load('return function(ctx) local s=pangea.object.state(ctx.object) for k=1,32 do s[string.rep(\"k\",90)..k]=string.rep(\"v\",250) end end','@'..string.rep('module-path/',10)..i))() end return {onFrame=function() end,onObjectFrame=function(ctx) callbacks[ctx.object.id](ctx) end}", file) >= 0);
	assert(fclose(file) == 0);
	assert(PangeaScript_SetStartupScript("diagnostics-large.lua") == PANGEA_SCRIPT_OK);
	for (int number = 1; number <= 2; number++)
	{
		PangeaScriptFrameContext frameContext = {.frameNum = (unsigned int)number, .levelTimeSeconds = (float)number};
		assert(PangeaScript_CallFrameHook(&frameContext) == PANGEA_SCRIPT_OK);
		for (int i = 0; i < 64; i++)
		{
			PangeaScriptStatus status = PangeaScript_CallObjectEvent(objects[i], &frameContext, "update");
			if (status != PANGEA_SCRIPT_OK) fprintf(stderr, "bounded inspector object %d: %s\n", i, PangeaScript_GetLastError());
			assert(status == PANGEA_SCRIPT_OK);
		}
	}
	const char* json = PangeaScript_GetStatusInspectorJSON();
	assert(strcmp(json, "null") != 0);
	assert(strstr(json, "module-path/"));
	assert(strstr(json, "\"truncated\":true"));
	assert(strlen(json) < 262144 && json[strlen(json) - 1] == '}');
	puts(json);
	PangeaScript_Shutdown();
	assert(remove("diagnostics-large.lua") == 0);
}

int main(void)
{
	PangeaScriptGameInfo game = {.gameId = "OttoMatic-Android", .gameName = "Diagnostics fixture"};
	PangeaScriptBackend* backend = PangeaScriptBackend_Create(&game);
	assert(backend);
	char error[2048] = {0};
	const char* source = "local started=false return {onFrame=function(ctx) "
		"if not started then started=true pangea.events.on('nested',function() local x=0 for i=1,200 do x=x+i end end) "
		"pangea.time.after(0,function() local x=0 for i=1,200 do x=x+i end end) "
		"pangea.task.start(function() pangea.task.wait(0) local x=0 for i=1,200 do x=x+i end end) end "
		"pangea.events.emit('nested') end,onObjectFrame=function(ctx) error('object failure') end}";
	assert(PangeaScriptBackend_Load(backend, source, error, sizeof(error)) == PANGEA_SCRIPT_OK);
	frame(backend, 1);
	frame(backend, 2);
	const char* json = inspect(backend);
	assert_instruction_totals(json);
	assert(strstr(json, "\"callback\":\"event:nested\""));
	assert(strstr(json, "\"callback\":\"timer\""));
	assert(strstr(json, "\"callback\":\"task\""));
	assert(strstr(json, "\"callback\":\"onFrame\""));
	assert(strstr(json, "\"previousFrame\":{\"level\":2,\"frame\":1"));
	assert(strstr(json, "\"frame\":{\"level\":2,\"frame\":2,\"instructions\":"));
	PangeaScriptObjectFrameContext object = {.object = {7, 3}, .levelNum = 2, .event = "move"};
	PangeaScriptObjectFrameResult result = {0};
	assert(PangeaScriptBackend_CallObjectFrameHook(backend, &object, &result, error, sizeof(error)) == PANGEA_SCRIPT_RUNTIME_ERROR);
	json = inspect(backend);
	assert(strstr(json, "\"kind\":\"callback-error\""));
	assert(strstr(json, "\"callback\":\"onObjectFrame\""));
	assert(strstr(json, "\"object\":{\"id\":7,\"generation\":3}"));
	assert(strstr(json, "\"source\":\"@Data/Scripts/dist/main.lua\",\"line\":1"));
	assert(strstr(json, "object failure"));
	assert_instruction_totals(json);
	assert(PangeaScriptBackend_Reload(backend, "return {onFrame=function() pangea.events.emit('failure') end,onObjectFrame=function() local x=0 for i=1,200 do x=x+i end end}", error, sizeof(error)) == PANGEA_SCRIPT_OK);
	for (int i = 0; i < 40; i++)
	{
		object.object.id = i + 1;
		assert(PangeaScriptBackend_CallObjectFrameHook(backend, &object, &result, error, sizeof(error)) == PANGEA_SCRIPT_OK);
	}
	json = inspect(backend);
	assert(strstr(json, "\"truncated\":true"));
	assert_instruction_totals(json);
	assert(PangeaScriptBackend_Reload(backend, "pangea.events.on('failure',function() error('nested failure') end) return {onFrame=function() pangea.events.emit('failure') end}", error, sizeof(error)) == PANGEA_SCRIPT_OK);
	PangeaScriptFrameContext failureFrame = {.levelNum = 2, .frameNum = 3};
	assert(PangeaScriptBackend_CallFrameHook(backend, &failureFrame, error, sizeof(error)) == PANGEA_SCRIPT_RUNTIME_ERROR);
	json = inspect(backend);
	assert(strstr(json, "\"lastFailure\":{\"callback\":\"event:failure\""));
	puts(json);
	PangeaScriptBackend_Destroy(backend);
	test_bounded_inspector();
	return 0;
}
