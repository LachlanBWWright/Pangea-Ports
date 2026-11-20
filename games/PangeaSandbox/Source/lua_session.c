#include "sandbox.h"
#include <lua.h>
#include <lauxlib.h>
#include <string.h>
#include <stdio.h>

static int package_info(lua_State* lua)
{
	lua_createtable(lua,0,4);
	lua_pushstring(lua,gSession.packaged ? gSession.package.id : "standalone"); lua_setfield(lua,-2,"id");
	lua_pushinteger(lua,1); lua_setfield(lua,-2,"version");
	lua_newtable(lua);
	for (int i=0;i<gSession.package.sceneCount;i++)
	{
		const PESceneEntry* scene=&gSession.package.scenes[i];
		lua_createtable(lua,0,3);
		lua_pushstring(lua,scene->id); lua_setfield(lua,-2,"id");
		lua_pushstring(lua,scene->name); lua_setfield(lua,-2,"name");
		lua_pushstring(lua,scene->controller); lua_setfield(lua,-2,"controller");
		lua_rawseti(lua,-2,i+1);
	}
	lua_setfield(lua,-2,"scenes"); return 1;
}

static int scene_info(lua_State* lua)
{
	lua_createtable(lua,0,5);
	lua_pushstring(lua,gSession.packaged && gSession.currentScene>=0 ? gSession.package.scenes[gSession.currentScene].id : "sandbox"); lua_setfield(lua,-2,"id");
	lua_pushinteger(lua,gSession.generation); lua_setfield(lua,-2,"generation");
	lua_pushstring(lua,gSession.error); lua_setfield(lua,-2,"error");
	lua_pushboolean(lua,gSession.pendingScene>=0); lua_setfield(lua,-2,"transitionPending");
	return 1;
}

static int transition(lua_State* lua)
{
	const char* id=lua_type(lua,1)==LUA_TSTRING ? lua_tostring(lua,1) : NULL;
	int index=-1;
	if (id) for (int i=0;i<gSession.package.sceneCount;i++) if (!strcmp(id,gSession.package.scenes[i].id)) index=i;
	bool ok=Sandbox_MutationAllowed(lua) && Sandbox_Transition(index);
	return Sandbox_Result(lua,ok,ok ? "" : "Scene is unavailable, transition is pending, or mutation is staged");
}

static int asset(lua_State* lua)
{
	const char* id=lua_type(lua,1)==LUA_TSTRING ? lua_tostring(lua,1) : NULL;
	for (int i=0;id && id[0] && i<gWorld.modelCount;i++) if (gWorld.models[i].meshCount && gSession.assetNames[i][0] && !strcmp(id,gSession.assetNames[i]))
	{
		int group=0; while (group<PE_MAX_MESHES && !gWorld.models[i].groups[group].present) group++;
		char value[64]; Sandbox_ModelID(i,group,value,sizeof(value)); lua_pushstring(lua,value); return 1;
	}
	lua_pushnil(lua); return 1;
}

static int pause_simulation(lua_State* lua)
{
	bool ok=Sandbox_MutationAllowed(lua) && lua_isboolean(lua,1);
	if (ok) gSession.physicsPaused=lua_toboolean(lua,1);
	return Sandbox_Result(lua,ok,ok ? "" : "Pause requires a callback and boolean");
}

void Sandbox_AddSessionModule(lua_State* lua)
{
	lua_pushcfunction(lua,package_info); lua_setfield(lua,-2,"packageInfo");
	lua_pushcfunction(lua,scene_info); lua_setfield(lua,-2,"sceneInfo");
	lua_pushcfunction(lua,transition); lua_setfield(lua,-2,"transition");
	lua_pushcfunction(lua,asset); lua_setfield(lua,-2,"asset");
	lua_pushcfunction(lua,pause_simulation); lua_setfield(lua,-2,"pause");
}
