#include "sandbox.h"
#include "engine_limits.h"
#include <lua.h>

static bool integer(lua_State* lua,const char* key,lua_Integer* value)
{
	lua_getfield(lua,1,key);
	bool ok=lua_isnil(lua,-1) || lua_isinteger(lua,-1);
	if (lua_isinteger(lua,-1)) *value=lua_tointeger(lua,-1);
	lua_pop(lua,1); return ok;
}

static int limits(lua_State* lua)
{
	lua_Integer actors=Sandbox_LimitsActors(),models=Sandbox_LimitsModels(),bytes=(lua_Integer)Sandbox_LimitsModelBytes();
	if (!Sandbox_MutationAllowed(lua) || !lua_istable(lua,1) || !integer(lua,"actors",&actors) || !integer(lua,"models",&models) ||
		!integer(lua,"modelBytes",&bytes) || actors<1 || actors>SANDBOX_ACTORS || models<1 || models>SANDBOX_MODELS || bytes<0)
		return Sandbox_Result(lua,false,"Limits require integer capacities and a lifecycle callback");
	char error[256]={0};
	bool ok=Sandbox_ConfigureLimits((int)actors,(int)models,(size_t)bytes,error,sizeof(error));
	return Sandbox_Result(lua,ok,error);
}

static int info(lua_State* lua)
{
	lua_createtable(lua,0,6);
	lua_pushinteger(lua,Sandbox_LimitsActors()); lua_setfield(lua,-2,"actors");
	lua_pushinteger(lua,Sandbox_LimitsModels()); lua_setfield(lua,-2,"models");
	lua_pushinteger(lua,(lua_Integer)Sandbox_LimitsModelBytes()); lua_setfield(lua,-2,"modelBytes");
	lua_pushinteger(lua,SANDBOX_ACTORS); lua_setfield(lua,-2,"maxActors");
	lua_pushinteger(lua,SANDBOX_MODELS); lua_setfield(lua,-2,"maxModels");
	return 1;
}

void Sandbox_AddLimitsModule(lua_State* lua)
{
	lua_pushcfunction(lua,limits); lua_setfield(lua,-2,"limits");
	lua_pushcfunction(lua,info); lua_setfield(lua,-2,"limitsInfo");
}
