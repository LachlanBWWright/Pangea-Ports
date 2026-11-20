#include "sandbox.h"
#include "scene_entities.h"
#include <stdio.h>
#include <string.h>

static bool gameStarted,levelLoaded;

static void clearActors(void)
{
	for (int i=0;i<SANDBOX_ACTORS;i++)
		if (gWorld.actors[i].active && PangeaScript_ObjectExists(gWorld.actors[i].handle))
			PangeaScript_UnregisterObject(gWorld.actors[i].handle);
	memset(gWorld.actors,0,sizeof(gWorld.actors));
}

static bool call(PangeaScriptHook hook)
{
	PangeaScriptLevelContext level={.levelNum=gSession.packaged ? gSession.currentScene : 0,
		.levelName=gSession.packaged ? gSession.package.scenes[gSession.currentScene].id : "sandbox"};
	PangeaScriptStatus status=PangeaScript_CallLevelHook(hook,&level);
	if (status==PANGEA_SCRIPT_OK) return true;
	gSession.paused=true;
	snprintf(gSession.error,sizeof(gSession.error),"Lua lifecycle failed: %s",PangeaScript_GetStatusLastError());
	fprintf(stderr,"%s\n",gSession.error);
	return false;
}

bool Sandbox_Begin(void)
{
	gSession.paused=false; gSession.error[0]='\0';
	gameStarted=true;
	if (!call(PANGEA_SCRIPT_HOOK_GAME_START)) return false;
	return Sandbox_LoadScene();
}

bool Sandbox_LoadScene(void)
{
	levelLoaded=true;
	if (!Sandbox_StaticBodies())
	{ gSession.paused=true; snprintf(gSession.error,sizeof(gSession.error),"Cannot allocate scene collider actors"); return false; }
	if (!Sandbox_SpawnSceneEntities(&gSession.scene,gSession.error,sizeof(gSession.error)))
	{ gSession.paused=true; return false; }
	if (!call(PANGEA_SCRIPT_HOOK_LEVEL_LOAD)) return false;
	return call(PANGEA_SCRIPT_HOOK_LEVEL_START);
}

bool Sandbox_End(void)
{
	bool ok=Sandbox_UnloadScene();
	char error[sizeof(gSession.error)]; memcpy(error,gSession.error,sizeof(error));
	if (gameStarted && !call(PANGEA_SCRIPT_HOOK_GAME_SHUTDOWN)) ok=false;
	gameStarted=false;
	clearActors();
	if (error[0]) memcpy(gSession.error,error,sizeof(error));
	return ok;
}

bool Sandbox_UnloadScene(void)
{
	if (!levelLoaded) return true;
	levelLoaded=false;
	bool ok=call(PANGEA_SCRIPT_HOOK_LEVEL_UNLOAD);
	/* Shared teardown invalidates every registration even when the callback fails. */
	clearActors();
	return ok;
}
