#include "scene_entities.h"
#include <lua.h>
#include <string.h>

static int entity(lua_State* lua)
{
	size_t length=0;
	const char* id=lua_type(lua,1)==LUA_TSTRING ? lua_tolstring(lua,1,&length) : NULL;
	PangeaScriptObjectHandle handle={0};
	if (!id || !length || length>=64 || strlen(id)!=length || !Sandbox_FindSceneEntity(id,&handle))
	{ lua_pushnil(lua); return 1; }
	lua_createtable(lua,0,2);
	lua_pushinteger(lua,handle.id); lua_setfield(lua,-2,"id");
	lua_pushinteger(lua,handle.generation); lua_setfield(lua,-2,"generation");
	return 1;
}

void Sandbox_AddSceneEntitiesModule(lua_State* lua)
{
	lua_pushcfunction(lua,entity); lua_setfield(lua,-2,"entity");
}
