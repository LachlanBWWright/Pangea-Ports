#include "sandbox.h"
#include "pangea_inspector_json.h"
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#else
#define EMSCRIPTEN_KEEPALIVE
#endif

EMSCRIPTEN_KEEPALIVE const char* PangeaSandbox_GetUI(void) { return Sandbox_UIJSON(); }
EMSCRIPTEN_KEEPALIVE int PangeaSandbox_UIAction(const char* id,unsigned int generation,unsigned int revision)
{ return Sandbox_UIAction(id,generation,revision) ? 0 : 1; }
EMSCRIPTEN_KEEPALIVE int PangeaSandbox_OpenPackage(const char* path)
{ return path && Sandbox_OpenPackage(path,false) ? 0 : 1; }
EMSCRIPTEN_KEEPALIVE int PangeaSandbox_Reload(void)
{ return gSession.packaged && Sandbox_OpenPackage(gSession.package.manifest,false) ? 0 : 1; }
EMSCRIPTEN_KEEPALIVE int PangeaSandbox_ChangeScene(const char* id)
{
	if (!id) return 1;
	for (int i=0;i<gSession.package.sceneCount;i++) if (!SDL_strcmp(id,gSession.package.scenes[i].id)) return Sandbox_Transition(i) ? 0 : 1;
	return 1;
}

EMSCRIPTEN_KEEPALIVE const char* PangeaSandbox_GetSession(void)
{
	static char bytes[65536]; PangeaInspectorJSON json={bytes,sizeof(bytes),0,false};
	InspectorJSON_Append(&json,"{\"version\":1,\"packaged\":%s,\"paused\":%s,\"generation\":%u,\"frame\":%u,\"time\":%.9g,\"packageId\":",
		gSession.packaged ? "true" : "false",gSession.paused || gSession.physicsPaused ? "true" : "false",gSession.generation,gSession.levelFrame,gSession.levelTime);
	InspectorJSON_String(&json,gSession.package.id); InspectorJSON_Append(&json,",\"scene\":");
	InspectorJSON_String(&json,gSession.packaged ? gSession.package.scenes[gSession.currentScene].id : "sandbox");
	InspectorJSON_Append(&json,",\"root\":"); InspectorJSON_String(&json,gSession.package.root);
	InspectorJSON_Append(&json,",\"error\":"); InspectorJSON_String(&json,gSession.error);
	InspectorJSON_Append(&json,",\"scenes\":[");
	for (int i=0;i<gSession.package.sceneCount;i++)
	{
		InspectorJSON_Append(&json,"%s{\"id\":",i ? "," : ""); InspectorJSON_String(&json,gSession.package.scenes[i].id);
		InspectorJSON_Append(&json,",\"name\":"); InspectorJSON_String(&json,gSession.package.scenes[i].name); InspectorJSON_Append(&json,"}");
	}
	InspectorJSON_Append(&json,"]}"); return json.overflow ? "{}" : bytes;
}
