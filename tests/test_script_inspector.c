#include "../shared/script/pangea_script.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#ifndef _WIN32
#include <unistd.h>
#endif

static void test_native_request_transport(void)
{
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
	PangeaScriptGameInfo game = {.gameId = "OttoMatic-Android", .gameName = "Inspector transport"};
	assert(PangeaScript_Init(&game) == PANGEA_SCRIPT_OK);
	FILE* source = fopen("inspector-fixture.lua", "w");
	assert(source && fputs("return {onFrame=function() end}", source) >= 0 && fclose(source) == 0);
	assert(PangeaScript_SetStartupScript("inspector-fixture.lua") == PANGEA_SCRIPT_OK);
	PangeaScriptObjectHandle object;
	for (int i = 0; i < 70; i++) assert(PangeaScript_RegisterScriptedObject("transport.object", 0, 0, 0, &object) == PANGEA_SCRIPT_OK);
	assert(setenv("PANGEA_SCRIPT_INSPECTOR", "1", 1) == 0);
	assert(setenv("PANGEA_SCRIPT_INSPECTOR_REQUEST", "inspector-request.fixture", 1) == 0);
	FILE* output = tmpfile();
	assert(output);
	fflush(stdout);
	int original = dup(fileno(stdout));
	assert(original >= 0 && dup2(fileno(output), fileno(stdout)) >= 0);
	FILE* request = fopen("inspector-request.fixture", "w");
	assert(request && fprintf(request, "17 64 0 0 0") > 0 && fclose(request) == 0);
	PangeaScriptFrameContext frame = {.frameNum = 1, .deltaSeconds = .1f};
	assert(PangeaScript_CallFrameHook(&frame) == PANGEA_SCRIPT_OK);
	assert(access("inspector-request.fixture", F_OK) != 0);
	request = fopen("inspector-request.fixture", "w");
	assert(request && fputs("malformed request", request) >= 0 && fclose(request) == 0);
	assert(PangeaScript_CallFrameHook(&frame) == PANGEA_SCRIPT_OK);
	assert(access("inspector-request.fixture", F_OK) != 0);
	request = fopen("inspector-request.fixture", "w");
	assert(request && fprintf(request, "18 0 0 %d %u", object.id, object.generation + 1) > 0 && fclose(request) == 0);
	assert(PangeaScript_CallFrameHook(&frame) == PANGEA_SCRIPT_OK);
	request = fopen("inspector-request.fixture", "w");
	assert(request && fprintf(request, "19 0 0 %d %u state 32 -", object.id, object.generation) > 0 && fclose(request) == 0);
	assert(PangeaScript_CallFrameHook(&frame) == PANGEA_SCRIPT_OK);
	fflush(stdout);
	assert(dup2(original, fileno(stdout)) >= 0 && close(original) == 0);
	rewind(output);
	char bytes[32768];
	size_t count = fread(bytes, 1, sizeof(bytes) - 1, output);
	bytes[count] = 0;
	assert(strstr(bytes, "[PangeaInspectorPage] {\"sequence\":17,"));
	assert(strstr(bytes, "\"offset\":64") && strstr(bytes, "\"total\":70"));
	assert(strstr(bytes, "\"sequence\":18") && strstr(bytes, "stale object handle"));
	assert(strstr(bytes, "[PangeaInspectorState] {\"sequence\":19,") && strstr(bytes, "state path unavailable"));
	assert(fclose(output) == 0);
	assert(unsetenv("PANGEA_SCRIPT_INSPECTOR") == 0 && unsetenv("PANGEA_SCRIPT_INSPECTOR_REQUEST") == 0);
	PangeaScript_Shutdown();
#endif
}

static void test_nested_state_query(void)
{
	PangeaScriptGameInfo game = {.gameId = "OttoMatic-Android", .gameName = "Nested inspector"};
	assert(PangeaScript_Init(&game) == PANGEA_SCRIPT_OK);
	FILE* source = fopen("inspector-nested.lua", "w");
	assert(source && fputs(
		"return {onObjectFrame=function(ctx) local s=pangea.object.state(ctx.object) "
		"s.nested={answer=42,[1]={value='numeric'},['1']={value='string'}} "
		"s.nested.self=s.nested s.nested.root=s "
		"s.large={} for i=1,300 do s.large[i]=i end "
		"s.long=string.rep('x',1000) s.weird={[true]={},[{}]={}} "
		"s.deep={} local d=s.deep for i=1,20 do d.next={} d=d.next end "
		"s.hostile=setmetatable({safe=7},{__index=function() error('index invoked') end,"
		"__pairs=function() error('pairs invoked') end,__tostring=function() error('tostring invoked') end}) end}", source) >= 0 && fclose(source) == 0);
	assert(PangeaScript_SetStartupScript("inspector-nested.lua") == PANGEA_SCRIPT_OK);
	PangeaScriptObjectHandle object;
	assert(PangeaScript_RegisterScriptedObject("inspector.nested", 0, 0, 0, &object) == PANGEA_SCRIPT_OK);
	PangeaScriptFrameContext frame = {.frameNum = 1, .deltaSeconds = .1f};
	assert(PangeaScript_CallObjectEvent(object, &frame, "spawn") == PANGEA_SCRIPT_OK);
	int errors = PangeaScript_GetErrorCount();
	const char* page = PangeaScript_GetObjectStateInspectorJSON(object.id, object.generation, "s6e6573746564", 0, 64);
	assert(strstr(page, "\"value\":\"42\"") && strstr(page, "\"cycle\":true"));
	assert(strstr(page, "\"key\":1,") && strstr(page, "\"key\":\"1\""));
	assert(strstr(PangeaScript_GetObjectStateInspectorJSON(object.id, object.generation, "s6e6573746564/n1", 0, 64), "\"value\":\"numeric\""));
	assert(strstr(PangeaScript_GetObjectStateInspectorJSON(object.id, object.generation, "s6e6573746564/s31", 0, 64), "\"value\":\"string\""));
	page = PangeaScript_GetObjectStateInspectorJSON(object.id, object.generation, "s6c61726765", 128, 64);
	assert(strstr(page, "\"total\":300") && strstr(page, "\"nextOffset\":192"));
	assert(strstr(PangeaScript_GetObjectStateInspectorJSON(object.id, object.generation, "s6c61726765", 256, 64), "\"nextOffset\":null"));
	assert(strstr(PangeaScript_GetObjectStateInspectorJSON(object.id, object.generation, "s686f7374696c65", 0, 64), "\"value\":\"7\""));
	assert(strstr(PangeaScript_GetObjectStateInspectorJSON(object.id, object.generation, "s686f7374696c65/s6d697373696e67", 0, 64), "unavailable"));
	assert(strstr(PangeaScript_GetObjectStateInspectorJSON(object.id, object.generation, "s7765697264", 0, 64), "\"key\":null"));
	assert(strstr(PangeaScript_GetObjectStateInspectorJSON(object.id, object.generation, "", 0, 64), "\"truncated\":true"));
	const char* invalid[] = {"nNaN", "ninf", "s0", "szz", "s6e6573746564/", "garbage"};
	for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++)
		assert(strstr(PangeaScript_GetObjectStateInspectorJSON(object.id, object.generation, invalid[i], 0, 64), "unavailable"));
	char deep[256] = "s64656570";
	for (int i = 0; i < 15; i++) strcat(deep, "/s6e657874");
	assert(strstr(PangeaScript_GetObjectStateInspectorJSON(object.id, object.generation, deep, 0, 64), "\"expandable\":false"));
	strcat(deep, "/s6e657874");
	assert(strstr(PangeaScript_GetObjectStateInspectorJSON(object.id, object.generation, deep, 0, 64), "unavailable"));
	assert(PangeaScript_GetErrorCount() == errors);
	assert(PangeaScript_CallFrameHook(&frame) == PANGEA_SCRIPT_OK);
	assert(PangeaScript_DeleteObject(object));
	assert(strstr(PangeaScript_GetObjectStateInspectorJSON(object.id, object.generation, "", 0, 64), "stale object handle"));
	PangeaScript_Shutdown();
	remove("inspector-nested.lua");
}

static int spawnedNative;

static bool get_position(void* object, PangeaScriptVector3* position)
{
	(void)object;
	*position = (PangeaScriptVector3){0};
	return true;
}

static const PangeaScriptObjectOps nativeOps = {.getPosition = get_position};

static PangeaScriptStatus spawn_without_definition(const char* id, float x, float y, float z, PangeaScriptObjectHandle* handle)
{
	(void)x; (void)y; (void)z;
	PangeaScriptObjectRegistration registration = {.nativeObject = &spawnedNative, .objectType = id, .ops = &nativeOps};
	return PangeaScript_RegisterObject(&registration, handle);
}

static void test_capacity_pagination(bool escaped)
{
	PangeaScriptGameInfo game = {.gameId = "OttoMatic-Android", .gameName = "Inspector capacity"};
	assert(PangeaScript_Init(&game) == PANGEA_SCRIPT_OK);
	FILE* source = fopen("inspector-fixture.lua", "w");
	assert(source);
	assert(fputs(escaped
		? "return {onFrame=function(ctx) local value=string.rep(string.char(2),256) local prefix=string.rep(string.char(1),90)\n"
		: "return {onFrame=function(ctx) local value=string.rep('x',256) local prefix='key'\n", source) >= 0);
	int native[70];
	PangeaScriptObjectHandle last = {0};
	for (int i = 0; i < 70; i++)
	{
		PangeaScriptObjectHandle object;
		PangeaScriptObjectRegistration registration = {.nativeObject = &native[i], .objectType = "dense", .ops = &nativeOps};
		assert(PangeaScript_RegisterObject(&registration, &object) == PANGEA_SCRIPT_OK);
		fprintf(source, "do local s=pangea.object.state({id=%d,generation=%u}) for i=1,32 do s[prefix..i]=value end end\n", object.id, object.generation);
		last = object;
	}
	assert(fputs("end}", source) >= 0 && fclose(source) == 0);
	assert(PangeaScript_SetStartupScript("inspector-fixture.lua") == PANGEA_SCRIPT_OK);
	PangeaScriptFrameContext frame = {.frameNum = 1, .deltaSeconds = .1f};
	PangeaScriptStatus status = PangeaScript_CallFrameHook(&frame);
	if (status != PANGEA_SCRIPT_OK) fprintf(stderr, "%s\n", PangeaScript_GetLastError());
	assert(status == PANGEA_SCRIPT_OK);
	assert(strcmp(PangeaScript_GetStatusInspectorJSON(), "null") != 0);
	const char* direct = PangeaScript_GetObjectInspectorJSON(last.id, last.generation);
	assert(strstr(direct, "\"error\":null"));
	if (escaped) assert(strstr(direct, "\\u0001") && strstr(direct, "\\u0002"));
	int offset = 0, pages = 0;
	do
	{
		const char* page = PangeaScript_GetObjectInspectorPageJSON(offset, 64, 0);
		assert(strstr(page, "\"total\":70"));
		assert(escaped ? strstr(page, "\\u0002") != NULL : strstr(page, "\"key32\":\"xxxxxxxx") != NULL);
		const char* next = strstr(page, "\"nextOffset\":");
		assert(next);
		if (strstr(next, "null")) break;
		int previous = offset;
		assert(sscanf(next, "\"nextOffset\":%d", &offset) == 1);
		assert(offset > previous && offset - previous < 64);
		assert(++pages < 70);
	} while (true);
	assert(pages > 1);
	PangeaScript_Shutdown();
}

static void test_script_created_priority(void)
{
	PangeaScriptGameInfo game = {.gameId = "Bugdom-android", .gameName = "Dense inspector", .spawnScripted = spawn_without_definition};
	assert(PangeaScript_Init(&game) == PANGEA_SCRIPT_OK);
	assert(PangeaScript_SetStartupScript("inspector-fixture.lua") == PANGEA_SCRIPT_OK);
	int native[70];
	PangeaScriptObjectHandle lastNative = {0};
	for (int i = 0; i < 70; i++)
	{
		PangeaScriptObjectRegistration registration = {.nativeObject = &native[i], .objectType = "native", .ops = &nativeOps};
		PangeaScriptObjectHandle handle;
		assert(PangeaScript_RegisterObject(&registration, &handle) == PANGEA_SCRIPT_OK);
		assert(!PangeaScript_ObjectIsScriptControlled(handle));
		lastNative = handle;
	}
	PangeaScriptObjectHandle created;
	assert(PangeaScript_RegisterScriptedObject("inspector.created", 0, 0, 0, &created) == PANGEA_SCRIPT_OK);
	assert(!PangeaScript_ObjectIsScriptControlled(created));
	const char* snapshot = PangeaScript_GetStatusInspectorJSON();
	assert(strstr(snapshot, "\"type\":\"inspector.created\""));
	assert(strstr(snapshot, "\"truncated\":true"));
	const char* page = PangeaScript_GetObjectInspectorPageJSON(0, 64, 0);
	assert(strstr(page, "\"total\":71") && strstr(page, "\"nextOffset\":64"));
	assert(strstr(page, "\"type\":\"inspector.created\""));
	page = PangeaScript_GetObjectInspectorPageJSON(64, 64, 0);
	assert(strstr(page, "\"nextOffset\":null") && strstr(page, "\"truncated\":false"));
	assert(strstr(page, "\"id\":70,") && !strstr(page, "\"id\":1,"));
	page = PangeaScript_GetObjectInspectorPageJSON(0, 1, 1);
	assert(strstr(page, "\"total\":1") && strstr(page, "\"nextOffset\":null"));
	assert(!strstr(page, "\"type\":\"native\""));
	page = PangeaScript_GetObjectInspectorPageJSON(71, 64, 0);
	assert(strstr(page, "\"objects\":[]") && strstr(page, "\"error\":null"));
	assert(strstr(PangeaScript_GetObjectInspectorPageJSON(72, 64, 0), "offset exceeds"));
	assert(strstr(PangeaScript_GetObjectInspectorPageJSON(-1, 64, 0), "invalid inspector page"));
	assert(strstr(PangeaScript_GetObjectInspectorPageJSON(0, 65, 0), "invalid inspector page"));
	assert(strstr(PangeaScript_GetObjectInspectorPageJSON(0, 0, 0), "invalid inspector page"));
	assert(strstr(PangeaScript_GetObjectInspectorPageJSON(0, 1, 2), "invalid inspector page"));
	assert(strstr(PangeaScript_GetObjectInspectorJSON(lastNative.id, lastNative.generation), "\"type\":\"native\""));
	PangeaScript_Shutdown();
}

#include "test_script_object_resources.inc"

int main(void)
{
	PangeaScriptGameInfo game = {.gameId = "OttoMatic-Android", .gameName = "Inspector fixture"};
	assert(PangeaScript_Init(&game) == PANGEA_SCRIPT_OK);
	PangeaScriptObjectHandle object;
	assert(PangeaScript_RegisterScriptedObject("inspector.enemy", 1, 2, 3, &object) == PANGEA_SCRIPT_OK);
	assert(PangeaScript_SetObjectScriptControlled(object, true));
	const char* path = "inspector-fixture.lua";
	FILE* source = fopen(path, "w");
	assert(source);
	fprintf(source, "return {onFrame=function(ctx) local s=pangea.object.state({id=%d,generation=%u}) "
		"s.health=7 s.note='quoted\\\" and slash\\\\ and newline\\n' s.nested={} "
		"end,onObjectFrame=function(ctx) if ctx.event=='spawn' then "
		"pangea.time.after(100,function() end) pangea.events.on('test',function() end) "
		"pangea.task.start(function() pangea.task.wait(100) end) end end}", object.id, object.generation);
	assert(fclose(source) == 0);
	assert(PangeaScript_SetStartupScript(path) == PANGEA_SCRIPT_OK);
	PangeaScriptFrameContext frame = {.frameNum = 1, .deltaSeconds = .1f, .levelTimeSeconds = .1f};
	assert(PangeaScript_CallFrameHook(&frame) == PANGEA_SCRIPT_OK);
	assert(PangeaScript_CallObjectEvent(object, &frame, "spawn") == PANGEA_SCRIPT_OK);
	int errors = PangeaScript_GetErrorCount();
	const char* snapshot = PangeaScript_GetStatusInspectorJSON();
	assert(strstr(snapshot, "\"health\":\"7\""));
	assert(strstr(snapshot, "\"timers\":1"));
	assert(strstr(snapshot, "\"tasks\":1") && strstr(snapshot, "\"subscriptions\":1"));
	assert(strstr(snapshot, "\"controlled\":true"));
	assert(strstr(snapshot, "\"nested\":\"[table]\""));
	assert(strstr(snapshot, "\\\" and slash\\\\ and newline\\u000a"));
	assert(PangeaScript_GetErrorCount() == errors);
	puts(snapshot);
	assert(PangeaScript_SetObjectActive(object, false));
	snapshot = PangeaScript_GetStatusInspectorJSON();
	assert(strstr(snapshot, "\"enabled\":false") && strstr(snapshot, "\"timers\":0"));
	assert(PangeaScript_SetObjectActive(object, true));
	assert(PangeaScript_DeleteObject(object));
	snapshot = PangeaScript_GetStatusInspectorJSON();
	assert(strstr(snapshot, "\"objects\":[]"));
	assert(strstr(snapshot, "\"tasks\":0") && strstr(snapshot, "\"subscriptions\":0"));
	PangeaScriptObjectHandle replacement;
	assert(PangeaScript_RegisterScriptedObject("inspector.replacement", 0, 0, 0, &replacement) == PANGEA_SCRIPT_OK);
	assert(replacement.id == object.id && replacement.generation != object.generation);
	assert(strstr(PangeaScript_GetObjectInspectorJSON(object.id, object.generation), "stale object handle"));
	assert(strstr(PangeaScript_GetObjectInspectorJSON(replacement.id, replacement.generation), "inspector.replacement"));
	assert(strstr(PangeaScript_GetObjectInspectorJSON(0, 0), "stale object handle"));
	snapshot = PangeaScript_GetStatusInspectorJSON();
	assert(!strstr(snapshot, "\"health\"") && strstr(snapshot, "\"state\":{}"));
	source = fopen(path, "w");
	assert(source && fputs("return {}", source) >= 0 && fclose(source) == 0);
	assert(PangeaScript_Reload() == PANGEA_SCRIPT_OK);
	for (int i = 0; i < 70; i++) {
		PangeaScriptObjectHandle extra;
		assert(PangeaScript_RegisterScriptedObject("inspector.extra", 0, 0, 0, &extra) == PANGEA_SCRIPT_OK);
	}
	assert(strstr(PangeaScript_GetStatusInspectorJSON(), "\"truncated\":true"));
	assert(PangeaScript_GetErrorCount() == errors);
	PangeaScript_Shutdown();
	test_script_created_priority();
	test_capacity_pagination(false);
	test_capacity_pagination(true);
	test_native_request_transport();
	test_nested_state_query();
	test_object_owned_resources();
	assert(remove(path) == 0);
	return 0;
}
