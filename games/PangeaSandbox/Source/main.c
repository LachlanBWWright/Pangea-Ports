#include "sandbox.h"
#include "terrain_visibility.h"
#include "audio.h"
#include "input.h"
#include "camera.h"
#include <SDL3/SDL_main.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <errno.h>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

static bool running=true,headless=false;
static unsigned int frame,limit;
static unsigned int tickRate=60;
static uint64_t lastTick;

static bool positive_integer(const char* text,unsigned int maximum,unsigned int* output)
{
	char* end=NULL;
	errno=0;
	unsigned long value=strtoul(text,&end,10);
	if (errno || end==text || *end || text[0]=='-' || !value || value>maximum) return false;
	*output=(unsigned int)value;
	return true;
}

static bool simulate(float delta)
{
	frame++;
	if (!Sandbox_Step(delta) && headless) return false;
	if (limit && frame>=limit) running=false;
	return true;
}

static bool tick(void)
{
	Sandbox_AudioPause(gSession.paused || gSession.physicsPaused);
	Sandbox_AudioUpdate();
	SDL_Event event;
	while (SDL_PollEvent(&event))
	{
		Sandbox_InputEvent(&event);
		if (event.type==SDL_EVENT_QUIT) running=false;
		if (event.type==SDL_EVENT_WINDOW_FOCUS_LOST) memset(gWorld.keys,0,sizeof(gWorld.keys));
		if (Sandbox_UIInput(&event)) continue;
		if (event.type==SDL_EVENT_KEY_DOWN || event.type==SDL_EVENT_KEY_UP)
		{
			if (event.key.scancode==SDL_SCANCODE_ESCAPE) running=false;
			if (event.key.scancode<SDL_SCANCODE_COUNT) gWorld.keys[event.key.scancode]=event.type==SDL_EVENT_KEY_DOWN;
		}
	}
	uint64_t now=SDL_GetPerformanceCounter();
	const double step=1.0/(gSession.packaged ? gSession.package.tickRate : tickRate);
	double elapsed=headless ? step : (double)(now-lastTick)/SDL_GetPerformanceFrequency();
	lastTick=now;
	static double accumulated;
	accumulated=fmin(accumulated+elapsed,step*8);
	for (int ticks=0;running && accumulated>=step && ticks<8;ticks++)
	{
		if (!simulate((float)step)) return false;
		accumulated-=step;
	}
	if (!headless) Sandbox_Render();
	return true;
}

static bool finish(void)
{
	bool ok=Sandbox_End();
	size_t vertices=0,triangles=0; int actors=0;
	int chunks=0;
	Sandbox_TerrainStats(&gWorld.terrain,&chunks,&vertices,&triangles);
	for (int i=0;i<SANDBOX_ACTORS;i++) actors+=gWorld.actors[i].active;
	printf("{\"frames\":%u,\"actors\":%d,\"terrainChunks\":%d,\"vertices\":%zu,\"triangles\":%zu,\"cellsPerChunk\":%u}\n",
		frame,actors,chunks,vertices,triangles,gWorld.terrain.config.cellsPerChunk);
	PangeaScript_Shutdown(); Sandbox_Clear(); Sandbox_RenderShutdown(); Sandbox_UIShutdown(); Sandbox_InputShutdown(); PEAssets_Shutdown(); SDL_Quit();
	return ok;
}

#ifdef __EMSCRIPTEN__
static void web_tick(void)
{
	if (!tick() || !running) { emscripten_cancel_main_loop(); finish(); }
}
#endif

int main(int argc,char** argv)
{
	Sandbox_CamerasReset();
#ifdef __EMSCRIPTEN__
	const char* script="Data/Scripts/ground.lua";
#else
	const char* script=SANDBOX_SAMPLE_DIR "ground.lua";
#endif
	const char* inspect=NULL; const char* packagePath=NULL;
	bool explicitScript=false;
	for (int i=1;i<argc;i++)
	{
		if (!strcmp(argv[i],"--headless")) headless=true;
		else if (!strcmp(argv[i],"--frames") && i+1<argc)
		{
			if (!positive_integer(argv[++i],10000000,&limit)) { fprintf(stderr,"--frames requires an integer in 1..10000000\n"); return 1; }
		}
		else if (!strcmp(argv[i],"--tick-rate") && i+1<argc)
		{
			if (!positive_integer(argv[++i],240,&tickRate)) { fprintf(stderr,"--tick-rate requires an integer in 1..240\n"); return 1; }
		}
		else if (!strcmp(argv[i],"--script") && i+1<argc) { script=argv[++i]; explicitScript=true; }
		else if (!strcmp(argv[i],"--package") && i+1<argc) packagePath=argv[++i];
		else if (!strcmp(argv[i],"--user-data") && i+1<argc) snprintf(gSession.userDataRoot,sizeof(gSession.userDataRoot),"%s",argv[++i]);
		else if (!strcmp(argv[i],"--model") && i+1<argc) { snprintf(gWorld.assetPath,sizeof(gWorld.assetPath),"%s",argv[++i]); explicitScript=true; }
		else if (!strcmp(argv[i],"--inspect") && i+1<argc) { inspect=argv[++i]; headless=true; }
		else { fprintf(stderr,"Unknown or incomplete option: %s\n",argv[i]); return 1; }
	}
	char error[512]={0};
	PETerrain_SetStreamingDefault(true);
	if (!SDL_Init(headless ? 0 : SDL_INIT_VIDEO|SDL_INIT_GAMEPAD) || !PEAssets_Init(error,sizeof(error)))
	{ fprintf(stderr,"Initialization failed: %s %s\n",error,SDL_GetError()); return 1; }
	Sandbox_InputInit();
#ifndef __EMSCRIPTEN__
	char bundledPackage[2048];
	if (!inspect && !packagePath && !explicitScript)
	{
		const char* base=SDL_GetBasePath();
		int written=snprintf(bundledPackage,sizeof(bundledPackage),"%sData/Packages/Foundation/package.json",base ? base : "");
		if (written>0 && (size_t)written<sizeof(bundledPackage) && SDL_GetPathInfo(bundledPackage,NULL)) packagePath=bundledPackage;
		else packagePath=SANDBOX_PACKAGE_DIR "package.json";
	}
#else
	(void)explicitScript;
#endif
	if (inspect)
	{
		const char* extension=strrchr(inspect,'.'); int index=0,types=0,resources=0;
		bool resource=extension && !strcmp(extension,".rsrc");
		bool ok=resource ? PEResource_Inspect(inspect,&types,&resources,error,sizeof(error)) : Sandbox_LoadModel(inspect,&index,error,sizeof(error));
		if (ok) printf("{\"meshes\":%d,\"materials\":%d,\"resourceTypes\":%d,\"resources\":%d}\n",resource ? 0 : gWorld.models[index].meshCount,resource ? 0 : gWorld.models[index].materialCount,types,resources);
		else fprintf(stderr,"%s\n",error);
		Sandbox_Clear(); PEAssets_Shutdown(); SDL_Quit(); return ok ? 0 : 1;
	}
	if (packagePath)
	{
		if (!Sandbox_OpenPackage(packagePath,true)) { fprintf(stderr,"%s\n",gSession.error); PEAssets_Shutdown(); SDL_Quit(); return 1; }
		script=gSession.package.entry; tickRate=gSession.package.tickRate;
	}
	if (!headless && !Sandbox_RenderInit(error,sizeof(error))) { fprintf(stderr,"%s\n",error); PEAssets_Shutdown(); SDL_Quit(); return 1; }
	gWorld.camera=(PEVector){1000,900,1400}; gWorld.target=(PEVector){500,0,500}; gWorld.fov=60;
	PangeaScriptGameInfo game=Sandbox_GameInfo();
	char entry[256];
	if (!PEAssets_PrepareEntry(script,entry,sizeof(entry),gWorld.assetPath,sizeof(gWorld.assetPath),error,sizeof(error)))
	{ fprintf(stderr,"%s\n",error); finish(); return 1; }
	if (PangeaScript_Init(&game)!=PANGEA_SCRIPT_OK || PangeaScript_SetStartupScript(entry)!=PANGEA_SCRIPT_OK)
	{ fprintf(stderr,"Script startup failed: %s\n",PangeaScript_GetLastError()); finish(); return 1; }
	if (!Sandbox_Begin()) { finish(); return 1; }
	lastTick=SDL_GetPerformanceCounter();
#ifdef __EMSCRIPTEN__
	if (!tick()) { finish(); return 1; }
	emscripten_set_main_loop(web_tick,0,true);
#else
	bool ok=true;
	while (running && ok) ok=tick();
	if (!finish()) ok=false;
	return ok ? 0 : 1;
#endif
	return 0;
}
