#include "sandbox.h"
#include "terrain_visibility.h"
#include <stdio.h>
#include <string.h>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#else
#define EMSCRIPTEN_KEEPALIVE
#endif

static char error[512];
static int resourceTypes,resourceCount;

EMSCRIPTEN_KEEPALIVE int PangeaSandbox_SelectGroup(int group)
{
	error[0]='\0';
	PEVector min,max;
	int model=gWorld.previewModel;
	if (model<0 || model>=gWorld.modelCount || !PEModel_GroupBounds(&gWorld.models[model],group,&min,&max))
	{ snprintf(error,sizeof(error),"Model group is unavailable"); return 1; }
	for (int i=0;i<SANDBOX_ACTORS;i++)
		if (gWorld.actors[i].active) { gWorld.actors[i].model=model; gWorld.actors[i].group=group; return 0; }
	snprintf(error,sizeof(error),"No actor available for preview");
	return 1;
}

EMSCRIPTEN_KEEPALIVE const char* PangeaSandbox_GetGroups(void)
{
	static char groups[4096];
	size_t used=0;
	groups[used++]='[';
	int model=gWorld.previewModel;
	if (model>=0 && model<gWorld.modelCount) for (int i=0;i<PE_MAX_MESHES;i++)
	{
		PEVector min,max;
		if (!PEModel_GroupBounds(&gWorld.models[model],i,&min,&max)) continue;
		int written=snprintf(groups+used,sizeof(groups)-used,"%s%d",used>1 ? "," : "",i);
		if (written<0 || (size_t)written>=sizeof(groups)-used) return "[]";
		used+=written;
	}
	groups[used++]=']'; groups[used]='\0';
	return groups;
}

EMSCRIPTEN_KEEPALIVE const char* PangeaSandbox_GetError(void) { return error; }

EMSCRIPTEN_KEEPALIVE int PangeaSandbox_SetDensity(int cells)
{
	error[0]='\0';
	if (cells<1 || cells>256) { snprintf(error,sizeof(error),"Density must be 1..256"); return 1; }
	Sandbox_InvalidateTerrain();
	return PETerrain_Retessellate(&gWorld.terrain,cells,error,sizeof(error)) ? 0 : 1;
}

EMSCRIPTEN_KEEPALIVE int PangeaSandbox_Import(const char* path)
{
	error[0]='\0';
	if (!path) { snprintf(error,sizeof(error),"Missing asset path"); return 1; }
	const char* extension=strrchr(path,'.');
	if (extension && !SDL_strcasecmp(extension,".rsrc"))
		return PEResource_Inspect(path,&resourceTypes,&resourceCount,error,sizeof(error)) ? 0 : 1;
	int model=0;
	if (!Sandbox_LoadModel(path,&model,error,sizeof(error))) return 1;
	for (int i=0;i<SANDBOX_ACTORS;i++) if (gWorld.actors[i].active) { gWorld.actors[i].scale=1; break; }
	for (int group=0;group<PE_MAX_MESHES;group++)
	{
		PEVector min,max;
		if (!PEModel_GroupBounds(&gWorld.models[model],group,&min,&max)) continue;
		return PangeaSandbox_SelectGroup(group);
	}
	return 1;
}

EMSCRIPTEN_KEEPALIVE const char* PangeaSandbox_GetState(void)
{
	static char state[1024];
	size_t vertices=0,triangles=0; int actors=0,meshes=0,materials=0;
	int chunks=0;
	Sandbox_TerrainStats(&gWorld.terrain,&chunks,&vertices,&triangles);
	for (int i=0;i<SANDBOX_ACTORS;i++) actors+=gWorld.actors[i].active;
	int models=0;
	for (int i=0;i<gWorld.modelCount;i++) { meshes+=gWorld.models[i].meshCount; materials+=gWorld.models[i].materialCount; models+=gWorld.models[i].meshCount>0; }
	float height=0; PEVector normal;
	PETerrain_Sample(&gWorld.terrain,337,419,&height,&normal);
	const SandboxActor* preview=NULL;
	for (int i=0;i<SANDBOX_ACTORS;i++) if (gWorld.actors[i].active) { preview=&gWorld.actors[i]; break; }
	snprintf(state,sizeof(state),"{\"actors\":%d,\"models\":%d,\"meshes\":%d,\"materials\":%d,\"chunks\":%d,\"vertices\":%zu,\"triangles\":%zu,\"density\":%u,\"sampleHeight\":%.9g,\"resourceTypes\":%d,\"resources\":%d,\"actorX\":%.9g,\"actorZ\":%.9g,\"group\":%d}",
		actors,models,meshes,materials,chunks,vertices,triangles,gWorld.terrain.config.cellsPerChunk,height,resourceTypes,resourceCount,
		preview ? preview->position.x : 0,preview ? preview->position.z : 0,preview ? preview->group : -1);
	return state;
}
