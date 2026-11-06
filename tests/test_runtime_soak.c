#include "../shared/script/pangea_script.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { OWNERS = 32, CYCLES = 120, FRAMES = 1800 };
static const char* path = "runtime-soak.lua";
static PangeaScriptVector3 bodies[OWNERS * 2];
static int bodyCount;

static bool position(void* body, PangeaScriptVector3* output)
{
	*output = *(PangeaScriptVector3*)body;
	return true;
}

static bool delete_body(void* body)
{
	return body != NULL;
}

static const PangeaScriptObjectOps ops = {.getPosition = position, .deleteObject = delete_body};

static PangeaScriptStatus spawn(const char* id, float x, float y, float z, PangeaScriptObjectHandle* output)
{
	assert(bodyCount < OWNERS * 2);
	bodies[bodyCount] = (PangeaScriptVector3){x, y, z};
	PangeaScriptObjectRegistration registration = {
		.nativeObject = &bodies[bodyCount++], .ops = &ops, .objectType = id,
		.capabilityLevel = PANGEA_SCRIPT_CAPABILITY_FULL,
	};
	return PangeaScript_RegisterObject(&registration, output);
}

static void write_source(const char* source)
{
	FILE* file = fopen(path, "wb");
	assert(file);
	assert(fwrite(source, 1, strlen(source), file) == strlen(source));
	assert(fclose(file) == 0);
}

static void frame(unsigned int number)
{
	PangeaScriptFrameContext context = {
		.frameNum = number, .deltaSeconds = 1.0f / 60.0f, .levelTimeSeconds = number / 60.0f,
	};
	PangeaScriptStatus status = PangeaScript_CallFrameHook(&context);
	if (status != PANGEA_SCRIPT_OK) fprintf(stderr, "%s\n", PangeaScript_GetLastError());
	assert(status == PANGEA_SCRIPT_OK);
}

int main(void)
{
	const char* source =
		"local frames=0 local stopped=false "
		"local ticks,tasks,events=0,0,0 local frozen "
		"return {onObjectFrame=function(ctx) local s=pangea.object.state(ctx.object) "
		"if ctx.event=='spawn' and ctx.objectType=='owner' then "
		"s.value=17 assert(pangea.spawn.scripted('child',ctx.position)) "
		"assert(pangea.time.every(0.25,function() ticks=ticks+1 end)) "
		"assert(pangea.task.start(function() while true do tasks=tasks+1 pangea.task.wait(0.25) end end)) "
		"assert(pangea.events.on('soak',function() events=events+1 end)) "
		"elseif ctx.event=='checkpointReset' then assert(s.value==17,'checkpoint baseline lost') s.value=99 end end, "
		"onFrame=function() frames=frames+1 pangea.events.emit('soak') "
		"if frames%60~=0 then return end local d=pangea.api.diagnostics() "
		"assert(d.memoryUsedBytes<4*1024*1024,'Lua memory exceeded 4 MiB soak bound') "
		"if d.activeTimers==0 then "
		"assert(d.activeTasks==0 and d.activeSubscriptions==0,'owned resources leaked') "
		"if stopped then assert(ticks==frozen[1] and tasks==frozen[2] and events==frozen[3],'retired work ran') "
		"else assert(ticks>0 and tasks>32 and events>0,'owned work never ran') frozen={ticks,tasks,events} stopped=true end "
		"else assert(not stopped,'retired resources reappeared') "
		"assert(d.activeTimers==32 and d.activeTasks==32 and d.activeSubscriptions==32) end end}";
	write_source(source);
	PangeaScriptGameInfo game = {.gameId = "soak", .gameName = "Runtime soak", .spawnScripted = spawn};
	assert(PangeaScript_Init(&game) == PANGEA_SCRIPT_OK);
	assert(PangeaScript_SetStartupScript(path) == PANGEA_SCRIPT_OK);
	unsigned int frameNumber = 0;
	PangeaScriptObjectHandle stale = {0};
	for (int cycle = 0; cycle < CYCLES; cycle++)
	{
		bodyCount = 0;
		PangeaScriptLevelContext level = {.levelNum = cycle % 8};
		assert(PangeaScript_CallLevelHook(PANGEA_SCRIPT_HOOK_LEVEL_LOAD, &level) == PANGEA_SCRIPT_OK);
		PangeaScriptObjectHandle owners[OWNERS];
		for (int i = 0; i < OWNERS; i++)
		{
			assert(spawn("owner", 0, 0, 0, &owners[i]) == PANGEA_SCRIPT_OK);
			assert(!PangeaScript_ObjectExists(stale));
			PangeaScriptFrameContext context = {.frameNum = frameNumber};
			assert(PangeaScript_CallObjectEvent(owners[i], &context, "spawn") == PANGEA_SCRIPT_OK);
		}
		assert(PangeaScript_GetRegisteredObjectCount() == OWNERS * 2);
		for (int i = 0; i < FRAMES; i++)
		{
			frame(++frameNumber);
			if (i == FRAMES / 2 || i == FRAMES / 2 + 60)
			{
				PangeaScriptFrameContext context = {.frameNum = frameNumber};
				for (int owner = 0; owner < OWNERS; owner++)
					assert(PangeaScript_ApplyObjectLifecycle(owners[owner], &context, PANGEA_SCRIPT_OBJECT_CHECKPOINT_RESET) == PANGEA_SCRIPT_OK);
			}
		}
		stale = owners[0];
		PangeaScriptObjectHandle retired[OWNERS * 2];
		for (int i = 0; i < OWNERS * 2; i++)
			assert(PangeaScript_GetRegisteredObjectHandle(i, &retired[i]));
		assert(PangeaScript_CallLevelHook(PANGEA_SCRIPT_HOOK_LEVEL_UNLOAD, &level) == PANGEA_SCRIPT_OK);
		PangeaScript_ResetObjects();
		assert(PangeaScript_GetRegisteredObjectCount() == 0);
		assert(!PangeaScript_ObjectExists(stale));
		for (int i = 0; i < OWNERS * 2; i++) assert(!PangeaScript_ObjectExists(retired[i]));
		write_source("return {");
		assert(PangeaScript_Reload() == PANGEA_SCRIPT_PARSE_ERROR);
		write_source(source);
		PangeaScriptStatus reloaded = PangeaScript_Reload();
		if (reloaded != PANGEA_SCRIPT_OK) fprintf(stderr, "reload %d: %s\n", cycle, PangeaScript_GetLastError());
		assert(reloaded == PANGEA_SCRIPT_OK);
		PangeaScriptStatusInfo status;
		PangeaScript_GetStatusInfo(&status);
		assert(status.enabled && status.bundleLoaded && !status.scriptsDisabled);
		assert(status.callbackFailures == 0 && status.commandRejections == 0 && status.budgetExceededCount == 0);
	}
	PangeaScript_Shutdown();
	assert(remove(path) == 0);
	printf("Soak passed: %d simulated frames (60 minutes), %d reload/unload cycles, %d checkpoint resets, %d owners and children\n",
		CYCLES * FRAMES, CYCLES, CYCLES * 2, OWNERS);
	return 0;
}
