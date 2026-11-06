#include "../shared/script/pangea_script.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static const char* scriptPath = "scheduler-spawn-ownership.lua";
static PangeaScriptVector3 positions[32];
static int nextPosition;

static bool get_position(void* object, PangeaScriptVector3* outPosition)
{
	*outPosition = *(PangeaScriptVector3*)object;
	return true;
}

static bool delete_object(void* object)
{
	return object != NULL;
}

static const PangeaScriptObjectOps ops = {.getPosition = get_position, .deleteObject = delete_object};

static PangeaScriptStatus register_object(const char* id, float x, float y, float z, PangeaScriptObjectHandle* outHandle)
{
	assert(nextPosition < 32);
	positions[nextPosition] = (PangeaScriptVector3){x, y, z};
	PangeaScriptObjectRegistration registration = {
		.nativeObject = &positions[nextPosition++], .ops = &ops, .objectType = id,
		.capabilityLevel = PANGEA_SCRIPT_CAPABILITY_FULL,
	};
	return PangeaScript_RegisterObject(&registration, outHandle);
}

static PangeaScriptStatus spawn_native(const char* id, float x, float y, float z, const int params[4], PangeaScriptObjectHandle* outHandle)
{
	(void)params;
	return register_object(id, x, y, z, outHandle);
}

static void load(const char* source)
{
	PangeaScript_Shutdown();
	nextPosition = 0;
	FILE* script = fopen(scriptPath, "wb");
	assert(script);
	assert(fwrite(source, 1, strlen(source), script) == strlen(source));
	assert(fclose(script) == 0);
	PangeaScriptGameInfo game = {
		.gameId = "OttoMatic-Android", .gameName = "Scheduler spawn ownership",
		.spawnScripted = register_object, .spawnNative = spawn_native,
	};
	assert(PangeaScript_Init(&game) == PANGEA_SCRIPT_OK);
	assert(PangeaScript_SetStartupScript(scriptPath) == PANGEA_SCRIPT_OK);
}

static void frame(unsigned int number, PangeaScriptStatus expected)
{
	PangeaScriptFrameContext context = {.frameNum = number, .levelTimeSeconds = (float)number};
	PangeaScriptStatus status = PangeaScript_CallFrameHook(&context);
	if (status != expected) fprintf(stderr, "frame %u: %s\n", number, PangeaScript_GetLastError());
	assert(status == expected);
}

static PangeaScriptObjectHandle parent(float id)
{
	PangeaScriptObjectHandle handle;
	assert(register_object("parent", id, 0, 0, &handle) == PANGEA_SCRIPT_OK);
	PangeaScriptFrameContext context = {0};
	assert(PangeaScript_CallObjectEvent(handle, &context, "spawn") == PANGEA_SCRIPT_OK);
	return handle;
}

static void test_scheduled_child_cleanup(void)
{
	const char* factories[] = {
		"pangea.time.after(1,function() %s end)",
		"pangea.task.start(function() pangea.task.wait(1) %s end)",
		"pangea.events.once('go',function() %s end)",
	};
	const char* spawns[] = {"scripted", "native"};
	for (int kind = 0; kind < 3; kind++)
	{
		for (int spawn = 0; spawn < 2; spawn++)
		{
			char child[256], scheduled[512], source[1024];
			snprintf(child, sizeof(child), "assert(pangea.spawn.%s('child',{x=0,y=0,z=0}))", spawns[spawn]);
			snprintf(scheduled, sizeof(scheduled), factories[kind], child);
			snprintf(source, sizeof(source),
				"return {onObjectFrame=function(ctx) if ctx.event=='spawn' and ctx.objectType=='parent' then %s end end,"
				"onFrame=function() pangea.events.emit('go') end}", scheduled);
			load(source);
			PangeaScriptObjectHandle first = parent(1), second = parent(2);
			frame(1, PANGEA_SCRIPT_OK);
			assert(PangeaScript_GetRegisteredObjectCount() == 4);
			assert(PangeaScript_DeleteObject(first));
			assert(PangeaScript_GetRegisteredObjectCount() == 2);
			assert(PangeaScript_ObjectExists(second));
			assert(PangeaScript_DeleteObject(second));
			assert(PangeaScript_GetRegisteredObjectCount() == 0);
		}
	}
}

static void test_unowned_listener_from_owned_callback(void)
{
	load("pangea.events.on('global',function() assert(pangea.spawn.scripted('global-child',{x=0,y=0,z=0})) end) "
		"return {onObjectFrame=function(ctx) if ctx.objectType=='parent' and ctx.event=='spawn' then "
		"pangea.events.emit('global') end end}");
	PangeaScriptObjectHandle owner = parent(1);
	assert(PangeaScript_GetRegisteredObjectCount() == 2);
	assert(PangeaScript_DeleteObject(owner));
	assert(PangeaScript_GetRegisteredObjectCount() == 1);
}

static void test_error_restores_scope(void)
{
	const char* factories[] = {
		"pangea.time.after(1,function() %s end)",
		"pangea.task.start(function() pangea.task.wait(1) %s end)",
		"pangea.events.once('fail',function() %s end)",
	};
	for (int kind = 0; kind < 3; kind++)
	{
		char scheduled[512], source[1024];
		snprintf(scheduled, sizeof(scheduled), factories[kind],
			"assert(pangea.spawn.scripted('owned-child',{x=0,y=0,z=0})) error('owned failure')");
		snprintf(source, sizeof(source),
			"return {onObjectFrame=function(ctx) if ctx.objectType=='parent' and ctx.event=='spawn' then %s end end,"
			"onFrame=function(ctx) if ctx.frameNum==1 then pangea.events.emit('fail') "
			"elseif ctx.frameNum==2 then assert(pangea.spawn.scripted('global-child',{x=0,y=0,z=0})) end end}", scheduled);
		load(source);
		PangeaScriptObjectHandle owner = parent(1);
		frame(1, PANGEA_SCRIPT_RUNTIME_ERROR);
		frame(2, PANGEA_SCRIPT_OK);
		assert(PangeaScript_GetRegisteredObjectCount() == 3);
		assert(PangeaScript_DeleteObject(owner));
		assert(PangeaScript_GetRegisteredObjectCount() == 1);
	}
}

static void test_owned_listener_uses_its_owner(void)
{
	load("return {onObjectFrame=function(ctx) if ctx.objectType=='parent' and ctx.event=='spawn' then "
		"if ctx.position.x==1 then pangea.events.once('owned',function() "
		"assert(pangea.spawn.scripted('child',{x=0,y=0,z=0})) end) "
		"else pangea.events.emit('owned') end end end}");
	PangeaScriptObjectHandle first = parent(1), emitter = parent(2);
	assert(PangeaScript_GetRegisteredObjectCount() == 3);
	assert(PangeaScript_DeleteObject(emitter));
	assert(PangeaScript_GetRegisteredObjectCount() == 2);
	assert(PangeaScript_DeleteObject(first));
	assert(PangeaScript_GetRegisteredObjectCount() == 0);
}

int main(void)
{
	test_scheduled_child_cleanup();
	test_unowned_listener_from_owned_callback();
	test_error_restores_scope();
	test_owned_listener_uses_its_owner();
	PangeaScript_Shutdown();
	assert(remove(scriptPath) == 0);
	puts("Scheduler spawned-child ownership passed");
	return 0;
}
