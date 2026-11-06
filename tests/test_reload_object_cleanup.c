#include "../shared/script/pangea_script.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct Body
{
	PangeaScriptVector3 position;
	bool deleted;
} Body;

static Body bodies[64];
static int bodyCount, deletedCount, destroyedCount, timerCount;
static const char* const scriptPath = "reload-object-cleanup.lua";

static bool get_position(void* native, PangeaScriptVector3* output)
{
	Body* body = native;
	*output = body->position;
	return !body->deleted;
}

static bool delete_body(void* native)
{
	Body* body = native;
	assert(!body->deleted);
	body->deleted = true;
	deletedCount++;
	return true;
}

static const PangeaScriptObjectOps ops = {.getPosition = get_position, .deleteObject = delete_body};

static PangeaScriptStatus spawn(const char* id, float x, float y, float z, PangeaScriptObjectHandle* output)
{
	assert(bodyCount < 64);
	Body* body = &bodies[bodyCount++];
	*body = (Body){.position = {x, y, z}};
	PangeaScriptObjectRegistration registration = {
		.nativeObject = body, .ops = &ops, .objectType = id,
		.capabilityLevel = PANGEA_SCRIPT_CAPABILITY_FULL,
	};
	return PangeaScript_RegisterObject(&registration, output);
}

static PangeaScriptStatus spawn_native(const char* id, float x, float y, float z, const int params[4], PangeaScriptObjectHandle* output)
{
	(void)params;
	return spawn(id, x, y, z, output);
}

static PangeaScriptStatus save(const char* key, const unsigned char* bytes, int length)
{
	(void)bytes; (void)length;
	if (strcmp(key, "destroyed") == 0) destroyedCount++;
	if (strcmp(key, "orphan-timer") == 0) timerCount++;
	return PANGEA_SCRIPT_OK;
}

static void write_source(const char* source)
{
	FILE* file = fopen(scriptPath, "w");
	assert(file);
	assert(fputs(source, file) >= 0);
	assert(fclose(file) == 0);
}

static void frame(unsigned int number)
{
	PangeaScriptFrameContext context = {.frameNum = number, .levelTimeSeconds = (float)number};
	assert(PangeaScript_CallFrameHook(&context) == PANGEA_SCRIPT_OK);
}

static void test_reload_cleanup(bool nativeVisuals)
{
	PangeaScript_Shutdown();
	bodyCount = deletedCount = destroyedCount = timerCount = 0;
	PangeaScriptGameInfo game = {
		.gameId = "reload", .gameName = "Reload cleanup", .spawnNative = spawn_native,
		.spawnScripted = nativeVisuals ? spawn : NULL, .savePersistent = save,
	};
	assert(PangeaScript_Init(&game) == PANGEA_SCRIPT_OK);
	const char* source =
		"local spawned=false return {onFrame=function() if spawned then return end spawned=true "
		"assert(pangea.spawn.scripted('visual',{x=0,y=0,z=0})) "
		"assert(pangea.spawn.native('native',{x=0,y=0,z=0})) "
		"pangea.time.after(100,function() pangea.persistence.set('orphan-timer',1,true) end) end, "
		"onObjectFrame=function(ctx) if ctx.event=='destroy' then "
		"assert(pangea.persistence.set('destroyed',1,true)) end end}";
	write_source(source);
	assert(PangeaScript_SetStartupScript(scriptPath) == PANGEA_SCRIPT_OK);
	PangeaScriptObjectHandle ordinary;
	assert(spawn("ordinary", 0, 0, 0, &ordinary) == PANGEA_SCRIPT_OK);
	for (unsigned int generation = 1; generation <= 5; generation++)
	{
		frame(generation);
		assert(PangeaScript_GetRegisteredObjectCount() == 3);
		assert(PangeaScript_SetObjectScriptControlled(ordinary, true));
		PangeaScriptObjectHandle oldHandles[3];
		for (int i = 0; i < 3; i++) assert(PangeaScript_GetRegisteredObjectHandle(i, &oldHandles[i]));
		int beforeDelete = deletedCount, beforeDestroy = destroyedCount;
		write_source("return {");
		assert(PangeaScript_Reload() == PANGEA_SCRIPT_PARSE_ERROR);
		assert(deletedCount == beforeDelete && destroyedCount == beforeDestroy);
		assert(PangeaScript_GetRegisteredObjectCount() == 3);
		assert(PangeaScript_ObjectIsScriptControlled(ordinary));
		for (int i = 0; i < 3; i++) assert(PangeaScript_ObjectExists(oldHandles[i]));
		PangeaScriptFrameContext deactivateFrame = {.frameNum = generation};
		for (int i = 0; i < 3; i++)
			if (oldHandles[i].id != ordinary.id)
				assert(PangeaScript_ApplyObjectLifecycle(oldHandles[i], &deactivateFrame, PANGEA_SCRIPT_OBJECT_DEACTIVATE) == PANGEA_SCRIPT_OK);
		write_source(source);
		assert(PangeaScript_Reload() == PANGEA_SCRIPT_OK);
		assert(PangeaScript_GetRegisteredObjectCount() == 1);
		assert(PangeaScript_ObjectExists(ordinary));
		assert(!PangeaScript_ObjectIsScriptControlled(ordinary));
		assert(!bodies[0].deleted);
		assert(deletedCount == beforeDelete + (nativeVisuals ? 2 : 1));
		assert(destroyedCount == beforeDestroy + 3);
		for (int i = 0; i < 3; i++)
			assert(PangeaScript_ObjectExists(oldHandles[i]) == (oldHandles[i].id == ordinary.id));
	}
	write_source("return {onFrame=function() end}");
	assert(PangeaScript_Reload() == PANGEA_SCRIPT_OK);
	frame(200);
	assert(timerCount == 0);
	assert(PangeaScript_GetRegisteredObjectCount() == 1);
	PangeaScript_Shutdown();
}

static void test_destroy_spawn_cleanup(bool throughGlobalListener)
{
	bodyCount = deletedCount = destroyedCount = timerCount = 0;
	PangeaScriptGameInfo game = {
		.gameId = "reload", .gameName = "Destroy spawn cleanup", .spawnNative = spawn_native,
		.spawnScripted = spawn, .savePersistent = save,
	};
	assert(PangeaScript_Init(&game) == PANGEA_SCRIPT_OK);
	char source[1024];
	snprintf(source, sizeof(source),
		"local function reject() local r=pangea.spawn.nativeResult('cleanup-child',{x=0,y=0,z=0}) "
		"assert(not r.ok and r.reason=='incompatible-item' and r.message:find('retiring')) "
		"assert(pangea.spawn.scripted('cleanup-child',{x=0,y=0,z=0})==nil) end "
		"pangea.events.on('cleanup',reject) "
		"local spawned=false return {onFrame=function() if not spawned then spawned=true "
		"assert(pangea.spawn.native('root',{x=0,y=0,z=0})) end end, "
		"onObjectFrame=function(ctx) if ctx.event=='destroy' and ctx.objectType~='cleanup-child' then "
		"%s end end}", throughGlobalListener ? "pangea.events.emit('cleanup')"
			: "reject()");
	write_source(source);
	assert(PangeaScript_SetStartupScript(scriptPath) == PANGEA_SCRIPT_OK);
	PangeaScriptObjectHandle ordinary;
	assert(spawn("ordinary", 0, 0, 0, &ordinary) == PANGEA_SCRIPT_OK);
	frame(1);
	assert(PangeaScript_GetRegisteredObjectCount() == 2);
	write_source("return {}");
	assert(PangeaScript_Reload() == PANGEA_SCRIPT_OK);
	assert(PangeaScript_GetRegisteredObjectCount() == 1);
	assert(PangeaScript_ObjectExists(ordinary));
	assert(deletedCount == 1 && bodyCount == 2);
	PangeaScriptObjectHandle afterReload;
	const int params[4] = {0};
	assert(PangeaScript_SpawnNative("after-reload", 0, 0, 0, params, &afterReload) == PANGEA_SCRIPT_OK);
	assert(PangeaScript_DeleteObject(afterReload));
	PangeaScript_Shutdown();
}

static void test_reload_preserves_retirement_budget(void)
{
	bodyCount = deletedCount = destroyedCount = timerCount = 0;
	PangeaScriptGameInfo game = {
		.gameId = "reload", .gameName = "Retirement budget", .spawnNative = spawn_native,
	};
	assert(PangeaScript_Init(&game) == PANGEA_SCRIPT_OK);
	write_source("return {onFrame=function() for i=1,40 do "
		"assert(pangea.spawn.native('retiring',{x=0,y=0,z=0})) end end, "
		"onObjectFrame=function(ctx) if ctx.event=='destroy' then "
		"local n=0 for i=1,15000 do n=n+i end end end}");
	assert(PangeaScript_SetStartupScript(scriptPath) == PANGEA_SCRIPT_OK);
	frame(1);
	assert(PangeaScript_GetRegisteredObjectCount() == 40);
	write_source("return {onFrame=function() end}");
	assert(PangeaScript_Reload() == PANGEA_SCRIPT_OK);
	assert(PangeaScript_GetRegisteredObjectCount() == 0 && deletedCount == 40);
	PangeaScriptFrameContext sameFrame = {.frameNum = 1};
	assert(PangeaScript_CallFrameHook(&sameFrame) == PANGEA_SCRIPT_BUDGET_EXCEEDED);
	assert(strstr(PangeaScript_GetStatusInspectorJSON(), "\"instructions\":1000000"));
	frame(2);
	PangeaScript_Shutdown();
}

int main(void)
{
	test_reload_cleanup(false);
	test_reload_cleanup(true);
	test_destroy_spawn_cleanup(false);
	test_destroy_spawn_cleanup(true);
	test_reload_preserves_retirement_budget();
	assert(remove(scriptPath) == 0);
	puts("Reload object cleanup passed");
	return 0;
}
