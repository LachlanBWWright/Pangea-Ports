#include "sandbox.h"
#include "input.h"
#include "engine_limits.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

static void discard(SandboxWorld* world,PESceneData* data)
{
	if (world)
	{
		PETerrain_Dispose(&world->terrain);
		for (int i=0;i<world->modelCount;i++) PEModel_Dispose(&world->models[i]);
		free(world);
	}
	PEScene_Dispose(data);
}

static SandboxWorld* prepare(const PEPackage* package,int index,PESceneData* data)
{
	SandboxWorld* world=calloc(1,sizeof(*world));
	if (!world) { snprintf(gSession.error,sizeof(gSession.error),"Cannot allocate staged world"); return NULL; }
	bool valid=PEScene_Load(package,index,data,gSession.error,sizeof(gSession.error));
	if (valid && data->boxCount+data->entityCount>Sandbox_LimitsActors())
	{
		snprintf(gSession.error,sizeof(gSession.error),"Scene colliders and entities exceed the actor budget");
		valid=false;
	}
	for (int i=0;valid && i<data->assetCount;i++)
	{
		int slot;
		valid=Sandbox_LoadModelInto(world,data->assets[i].path,&slot,gSession.error,sizeof(gSession.error));
	}
	if (!valid) { discard(world,data); return NULL; }
	world->terrain=data->terrain; memset(&data->terrain,0,sizeof(data->terrain));
	world->camera=(PEVector){1000,900,1400}; world->target=(PEVector){500,0,500}; world->fov=60;
	return world;
}

static void publish(SandboxWorld* world,PESceneData* data,int index)
{
	SDL_Window* window=gWorld.window;
	char approved[1024]; memcpy(approved,gWorld.assetPath,sizeof(approved));
	Sandbox_ResetSceneGraphics(); Sandbox_Clear();
	gWorld=*world; gWorld.window=window; memcpy(gWorld.assetPath,approved,sizeof(approved)); free(world);
	PEScene_Dispose(&gSession.scene); gSession.scene=*data; memset(data,0,sizeof(*data));
	memset(gSession.assetNames,0,sizeof(gSession.assetNames));
	for (int i=0;i<gSession.scene.assetCount;i++) snprintf(gSession.assetNames[i],sizeof(gSession.assetNames[i]),"%s",gSession.scene.assets[i].id);
	gSession.currentScene=index; gSession.pendingScene=-1;
	gSession.levelFrame=0; gSession.levelTime=0; gSession.generation++;
	Sandbox_UIReset();
	Sandbox_InputReset();
	gSession.paused=false;
	gSession.physicsPaused=false;
}

bool Sandbox_Transition(int index)
{
	if (!gSession.packaged || index<0 || index>=gSession.package.sceneCount || gSession.pendingScene>=0) return false;
	gSession.pendingScene=index; return true;
}

bool Sandbox_ApplyTransition(void)
{
	if (gSession.pendingScene<0) return true;
	int index=gSession.pendingScene; gSession.pendingScene=-1; gSession.error[0]='\0';
	PESceneData data={0}; SandboxWorld* next=prepare(&gSession.package,index,&data);
	if (!next) return false;
	if (!Sandbox_UnloadScene()) { discard(next,&data); return false; }
	publish(next,&data,index);
	if (Sandbox_LoadScene()) return true;
	gSession.paused=true; snprintf(gSession.error,sizeof(gSession.error),"Scene callback failed: %s",PangeaScript_GetLastError()); return false;
}

bool Sandbox_OpenPackage(const char* path,bool initial)
{
	gSession.error[0]='\0';
	PEPackage* package=calloc(1,sizeof(*package));
	if (!package) { snprintf(gSession.error,sizeof(gSession.error),"Cannot allocate package"); return false; }
	if (!PEPackage_Load(path,package,gSession.error,sizeof(gSession.error))) { free(package); return false; }
	int target=package->initialScene;
	if (!initial && gSession.packaged && !strcmp(package->id,gSession.package.id))
		for (int i=0;i<package->sceneCount;i++) if (!strcmp(package->scenes[i].id,gSession.package.scenes[gSession.currentScene].id)) target=i;
	PEPackageLimits previousLimits=Sandbox_LimitsInfo();
	PEPackageScriptBudgets previousScriptBudgets=Sandbox_ScriptBudgetsInfo();
	if (!Sandbox_StageLimits(package->limits,gSession.error,sizeof(gSession.error))) { free(package); return false; }
	if (!Sandbox_StageScriptBudgets(package->scriptBudgets,gSession.error,sizeof(gSession.error)))
	{
		char ignored[128]; Sandbox_StageLimits(previousLimits,ignored,sizeof(ignored));
		free(package); return false;
	}
	PESceneData data={0}; SandboxWorld* next=prepare(package,target,&data);
	char limitsError[128];
	Sandbox_StageLimits(previousLimits,limitsError,sizeof(limitsError));
	Sandbox_StageScriptBudgets(previousScriptBudgets,limitsError,sizeof(limitsError));
	if (!next) { free(package); return false; }
	if (initial)
	{
		Sandbox_StageLimits(package->limits,limitsError,sizeof(limitsError));
		Sandbox_StageScriptBudgets(package->scriptBudgets,limitsError,sizeof(limitsError));
		gSession.package=*package; gSession.packaged=true;
		publish(next,&data,target); free(package); return true;
	}
	PEPackage* previous=malloc(sizeof(*previous)); char oldRoot[1024],entry[256],asset[1024]="";
	if (!previous || !PEAssets_GetRoot(oldRoot,sizeof(oldRoot))) { free(previous); discard(next,&data); free(package); return false; }
	*previous=gSession.package; bool wasPackaged=gSession.packaged; int oldScene=gSession.currentScene;
	gSession.package=*package; gSession.packaged=true; gSession.currentScene=target;
	Sandbox_StageLimits(package->limits,limitsError,sizeof(limitsError));
	Sandbox_StageScriptBudgets(package->scriptBudgets,limitsError,sizeof(limitsError));
	PangeaScriptPreparedModule* prepared=NULL;
	bool valid=PEAssets_PrepareEntry(package->entry,entry,sizeof(entry),asset,sizeof(asset),gSession.error,sizeof(gSession.error)) &&
		PangeaScript_PrepareStartupScript(entry,&prepared)==PANGEA_SCRIPT_OK;
	gSession.package=*previous; gSession.packaged=wasPackaged; gSession.currentScene=oldScene;
	Sandbox_StageLimits(previousLimits,limitsError,sizeof(limitsError));
	Sandbox_StageScriptBudgets(previousScriptBudgets,limitsError,sizeof(limitsError));
	bool rootRestored=PEAssets_SetRoot(oldRoot,gSession.error,sizeof(gSession.error)); free(previous);
	valid=valid && rootRestored;
	if (!valid)
	{
		if (!gSession.error[0]) snprintf(gSession.error,sizeof(gSession.error),"%s",PangeaScript_GetLastError());
		PangeaScript_DiscardStartupScript(prepared); discard(next,&data); free(package); return false;
	}
	if (!Sandbox_End()) { PangeaScript_DiscardStartupScript(prepared); discard(next,&data); free(package); return false; }
	if (PangeaScript_CommitStartupScript(prepared)!=PANGEA_SCRIPT_OK)
	{
		gSession.paused=true;
		snprintf(gSession.error,sizeof(gSession.error),"Cannot activate prepared package: %s",PangeaScript_GetLastError());
		PangeaScript_DiscardStartupScript(prepared); discard(next,&data); free(package); return false;
	}
	gSession.package=*package; gSession.packaged=true;
	if (!PEAssets_PrepareEntry(package->entry,entry,sizeof(entry),asset,sizeof(asset),gSession.error,sizeof(gSession.error)))
	{
		gSession.paused=true; discard(next,&data); free(package); return false;
	}
	Sandbox_StageLimits(package->limits,limitsError,sizeof(limitsError));
	Sandbox_StageScriptBudgets(package->scriptBudgets,limitsError,sizeof(limitsError));
	publish(next,&data,target); free(package);
	if (Sandbox_Begin()) return true;
	gSession.paused=true; snprintf(gSession.error,sizeof(gSession.error),"Package callback failed: %s",PangeaScript_GetLastError()); return false;
}
