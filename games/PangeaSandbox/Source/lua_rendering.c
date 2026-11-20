#include "render_models.h"
#include "render_budget.h"
#include <lua.h>

static int info(lua_State* lua)
{
	SandboxRenderBudgetInfo info=Sandbox_RenderBudgetInfo(&gRenderBudget);
	lua_createtable(lua,0,7);
	lua_pushinteger(lua,info.bytes); lua_setfield(lua,-2,"modelCacheBytes");
	lua_pushinteger(lua,info.limit); lua_setfield(lua,-2,"modelCacheLimit");
	lua_pushinteger(lua,info.textures); lua_setfield(lua,-2,"textures");
	lua_pushinteger(lua,info.meshes); lua_setfield(lua,-2,"meshes");
	lua_pushinteger(lua,info.evictions); lua_setfield(lua,-2,"evictions");
	lua_pushinteger(lua,info.fallbacks); lua_setfield(lua,-2,"immediateFallbacks");
	lua_pushinteger(lua,Sandbox_RenderCacheGPUBytes()); lua_setfield(lua,-2,"geometryGPUBytes");
	return 1;
}

void Sandbox_AddRenderingModule(lua_State* lua)
{
	lua_pushcfunction(lua,info); lua_setfield(lua,-2,"renderingInfo");
}
