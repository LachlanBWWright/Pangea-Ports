#include "collision_state.h"
#include <lua.h>

static int define(lua_State* lua)
{
	bool valid=Sandbox_MutationAllowed(lua) && lua_type(lua,1)==LUA_TSTRING && lua_isinteger(lua,2);
	lua_Integer bit=valid ? lua_tointeger(lua,2) : -1;
	bool ok=valid && bit>=2 && bit<=15 && Sandbox_DefineCollisionLayer(lua_tostring(lua,1),(unsigned)bit);
	return Sandbox_Result(lua,ok,ok ? "" : "Layer requires a unique identifier and bit index 2..15");
}
static void handle(lua_State* lua,PangeaScriptObjectHandle value)
{
	lua_createtable(lua,0,2); lua_pushinteger(lua,value.id); lua_setfield(lua,-2,"id");
	lua_pushinteger(lua,value.generation); lua_setfield(lua,-2,"generation");
}
static int contacts(lua_State* lua)
{
	if (!Sandbox_MutationAllowed(lua)) return Sandbox_Result(lua,false,"Contacts must be consumed from a callback");
	SandboxContact events[SANDBOX_CONTACT_EVENTS]; unsigned dropped=0;
	int count=Sandbox_Contacts(events,SANDBOX_CONTACT_EVENTS,&dropped);
	lua_createtable(lua,count,0);
	for (int i=0;i<count;i++)
	{
		const SandboxContact* e=&events[i]; lua_createtable(lua,0,5);
		handle(lua,e->a); lua_setfield(lua,-2,"a"); handle(lua,e->b); lua_setfield(lua,-2,"b");
		lua_pushstring(lua,e->phase==0 ? "enter" : e->phase==1 ? "stay" : "exit"); lua_setfield(lua,-2,"phase");
		lua_pushboolean(lua,e->sensor); lua_setfield(lua,-2,"sensor");
		lua_createtable(lua,0,3); lua_pushnumber(lua,e->normal.x); lua_setfield(lua,-2,"x");
		lua_pushnumber(lua,e->normal.y); lua_setfield(lua,-2,"y"); lua_pushnumber(lua,e->normal.z); lua_setfield(lua,-2,"z");
		lua_setfield(lua,-2,"normal"); lua_rawseti(lua,-2,i+1);
	}
	lua_pushinteger(lua,dropped); return 2;
}
void Sandbox_AddCollisionModule(lua_State* lua)
{
	lua_pushcfunction(lua,define); lua_setfield(lua,-2,"collisionLayer");
	lua_pushcfunction(lua,contacts); lua_setfield(lua,-2,"contacts");
}
