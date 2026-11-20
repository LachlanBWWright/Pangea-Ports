#include "sandbox.h"
#include "activation.h"
#include <lua.h>
#include <string.h>

static void handles(lua_State* lua,const PangeaScriptObjectHandle* values,int count)
{
	lua_createtable(lua,count,0);
	for (int i=0;i<count;i++)
	{
		lua_createtable(lua,0,2);
		lua_pushinteger(lua,values[i].id); lua_setfield(lua,-2,"id");
		lua_pushinteger(lua,values[i].generation); lua_setfield(lua,-2,"generation");
		lua_rawseti(lua,-2,i+1);
	}
}

static int activation(lua_State* lua)
{
	PEVector center; float radius=0,hysteresis=0; const char* tag=NULL;
	if (!Sandbox_MutationAllowed(lua) || !Sandbox_Vector(lua,1,&center) || !lua_istable(lua,2) || !Sandbox_Number(lua,2,"radius",&radius))
		return Sandbox_Result(lua,false,"Activation requires callback, center and positive radius");
	lua_getfield(lua,2,"hysteresis"); bool supplied=!lua_isnil(lua,-1); lua_pop(lua,1);
	if (supplied && !Sandbox_Number(lua,2,"hysteresis",&hysteresis)) return Sandbox_Result(lua,false,"Invalid activation hysteresis");
	lua_getfield(lua,2,"tag");
	if (!lua_isnil(lua,-1))
	{
		size_t length=0;
		if (lua_type(lua,-1)!=LUA_TSTRING || !(tag=lua_tolstring(lua,-1,&length)) || !length || length>=64 || strlen(tag)!=length)
		{ lua_pop(lua,1); return Sandbox_Result(lua,false,"Activation tag requires 1..63 bytes"); }
	}
	SandboxActivationChanges changes;
	bool ok=Sandbox_ActivateRadius(center,radius,hysteresis,tag,&changes);
	lua_pop(lua,1);
	if (!ok) return Sandbox_Result(lua,false,"Activation requires bounded positive radius and successful actor lifecycle transitions");
	Sandbox_Result(lua,true,"");
	handles(lua,changes.activated,changes.activatedCount); lua_setfield(lua,-2,"activated");
	handles(lua,changes.deactivated,changes.deactivatedCount); lua_setfield(lua,-2,"deactivated");
	return 1;
}

void Sandbox_AddActivationModule(lua_State* lua)
{
	lua_pushcfunction(lua,activation); lua_setfield(lua,-2,"activation");
}
