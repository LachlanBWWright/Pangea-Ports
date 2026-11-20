#include "sandbox.h"
#include "collision_state.h"
#include <lua.h>
#include <lauxlib.h>
#include <string.h>
#include <math.h>

SandboxActor* Sandbox_LuaActor(lua_State* lua,int index)
{
	if (!lua_istable(lua,index)) return NULL;
	index=lua_absindex(lua,index);
	lua_getfield(lua,index,"id"); lua_getfield(lua,index,"generation");
	bool valid=lua_isinteger(lua,-2) && lua_isinteger(lua,-1) && lua_tointeger(lua,-2)>0 && lua_tointeger(lua,-2)<=SANDBOX_ACTORS &&
		lua_tointeger(lua,-1)>0 && (unsigned long long)lua_tointeger(lua,-1)<=UINT32_MAX;
	PangeaScriptObjectHandle handle={valid ? (int)lua_tointeger(lua,-2) : 0,valid ? (uint32_t)lua_tointeger(lua,-1) : 0};
	lua_pop(lua,2); return valid ? Sandbox_Actor(handle) : NULL;
}

static bool configure(lua_State* lua,SandboxActor* actor)
{
	if (!lua_istable(lua,2)) return false;
	lua_getfield(lua,2,"mode");
	const char* mode=lua_type(lua,-1)==LUA_TSTRING ? lua_tostring(lua,-1) : "";
	int motion=!strcmp(mode,"dynamic") ? 1 : !strcmp(mode,"static") ? 2 : !strcmp(mode,"kinematic") ? 0 : -1;
	lua_pop(lua,1); if (motion<0) return false;
	actor->motion=motion; actor->gravity=motion==1 ? -980 : 0; actor->vectorGravity=false; actor->collision=true;
	lua_getfield(lua,2,"halfExtents");
	if (!lua_isnil(lua,-1))
	{
		PEVector half;
		if (!Sandbox_Vector(lua,-1,&half) || half.x<=0 || half.y<=0 || half.z<=0) { lua_pop(lua,1); return false; }
		actor->halfExtents=half; actor->customBounds=true;
	}
	lua_pop(lua,1);
	lua_getfield(lua,2,"gravity"); bool hasGravity=!lua_isnil(lua,-1); lua_pop(lua,1);
	if (hasGravity && !Sandbox_Number(lua,2,"gravity",&actor->gravity)) return false;
	lua_getfield(lua,2,"layer");
	if (!lua_isnil(lua,-1))
	{
		const char* layer=lua_type(lua,-1)==LUA_TSTRING ? lua_tostring(lua,-1) : "";
		if (!Sandbox_CollisionLayer(layer,&actor->layer)) { lua_pop(lua,1); return false; }
	}
	lua_pop(lua,1);
	lua_getfield(lua,2,"collision");
	if (!lua_isnil(lua,-1) && !lua_isboolean(lua,-1)) { lua_pop(lua,1); return false; }
	if (lua_isboolean(lua,-1)) actor->collision=lua_toboolean(lua,-1);
	lua_pop(lua,1);
	const char* numbers[]={"restitution","friction","groundThreshold"};
	float* values[]={&actor->restitution,&actor->friction,&actor->groundThreshold};
	for (int i=0;i<3;i++)
	{
		lua_getfield(lua,2,numbers[i]); bool supplied=!lua_isnil(lua,-1); lua_pop(lua,1);
		if (supplied && (!Sandbox_Number(lua,2,numbers[i],values[i]) || *values[i]<0 || *values[i]>1)) return false;
	}
	lua_getfield(lua,2,"gravityVector");
	if (!lua_isnil(lua,-1)) { if (!Sandbox_Vector(lua,-1,&actor->gravityVector)) { lua_pop(lua,1); return false; } actor->vectorGravity=true; }
	lua_pop(lua,1);
	lua_getfield(lua,2,"groundUp");
	if (!lua_isnil(lua,-1))
	{
		PEVector up;
		if (!Sandbox_Vector(lua,-1,&up)) { lua_pop(lua,1); return false; }
		float length=sqrtf(up.x*up.x+up.y*up.y+up.z*up.z);
		if (length<.00001f) { lua_pop(lua,1); return false; }
		actor->groundUp=(PEVector){up.x/length,up.y/length,up.z/length};
	}
	lua_pop(lua,1);
	lua_getfield(lua,2,"mask");
	if (!lua_isnil(lua,-1))
	{
		if (!lua_isinteger(lua,-1) || lua_tointeger(lua,-1)<0 || lua_tointeger(lua,-1)>65535) { lua_pop(lua,1); return false; }
		actor->collisionMask=(unsigned)lua_tointeger(lua,-1);
	}
	lua_pop(lua,1);
	lua_getfield(lua,2,"sensor");
	if (!lua_isnil(lua,-1) && !lua_isboolean(lua,-1)) { lua_pop(lua,1); return false; }
	if (lua_isboolean(lua,-1)) actor->sensor=lua_toboolean(lua,-1);
	lua_pop(lua,1); return true;
}

static int body(lua_State* lua)
{
	SandboxActor* actor=Sandbox_LuaActor(lua,1);
	if (!actor || !Sandbox_MutationAllowed(lua)) return Sandbox_Result(lua,false,"Body requires a live actor and callback context");
	SandboxActor next=*actor;
	bool ok=configure(lua,&next);
	if (ok) *actor=next;
	return Sandbox_Result(lua,ok,ok ? "" : "Body requires mode, positive halfExtents, finite gravity and a named layer");
}

static int info(lua_State* lua)
{
	SandboxActor* actor=Sandbox_LuaActor(lua,1);
	if (!actor) { lua_pushnil(lua); return 1; }
	lua_createtable(lua,0,5);
	lua_pushboolean(lua,actor->grounded); lua_setfield(lua,-2,"grounded");
	lua_pushboolean(lua,actor->collision); lua_setfield(lua,-2,"collision");
	lua_pushstring(lua,actor->motion==1 ? "dynamic" : actor->motion==2 ? "static" : "kinematic"); lua_setfield(lua,-2,"mode");
	lua_pushnumber(lua,actor->gravity); lua_setfield(lua,-2,"gravity");
	lua_pushinteger(lua,actor->collisionMask); lua_setfield(lua,-2,"mask");
	lua_pushinteger(lua,actor->layer); lua_setfield(lua,-2,"layer");
	lua_pushboolean(lua,actor->sensor); lua_setfield(lua,-2,"sensor");
	lua_createtable(lua,0,2);
	lua_pushinteger(lua,actor->groundObject.id); lua_setfield(lua,-2,"id");
	lua_pushinteger(lua,actor->groundObject.generation); lua_setfield(lua,-2,"generation"); lua_setfield(lua,-2,"groundObject");
	lua_createtable(lua,0,3);
	lua_pushnumber(lua,actor->contactNormal.x); lua_setfield(lua,-2,"x");
	lua_pushnumber(lua,actor->contactNormal.y); lua_setfield(lua,-2,"y");
	lua_pushnumber(lua,actor->contactNormal.z); lua_setfield(lua,-2,"z"); lua_setfield(lua,-2,"contactNormal");
	return 1;
}

static int color(lua_State* lua)
{
	SandboxActor* actor=Sandbox_LuaActor(lua,1); PEColor value={0};
	bool ok=actor && Sandbox_MutationAllowed(lua) && lua_istable(lua,2) && Sandbox_Number(lua,2,"r",&value.r) &&
		Sandbox_Number(lua,2,"g",&value.g) && Sandbox_Number(lua,2,"b",&value.b) && Sandbox_Number(lua,2,"a",&value.a) &&
		value.r>=0 && value.r<=1 && value.g>=0 && value.g<=1 && value.b>=0 && value.b<=1 && value.a>=0 && value.a<=1;
	if (ok) actor->color=value;
	return Sandbox_Result(lua,ok,ok ? "" : "Color requires a live actor, callback and r/g/b/a channels in 0..1");
}

void Sandbox_AddBodyModule(lua_State* lua)
{
	lua_pushcfunction(lua,body); lua_setfield(lua,-2,"body");
	lua_pushcfunction(lua,info); lua_setfield(lua,-2,"bodyInfo");
	lua_pushcfunction(lua,color); lua_setfield(lua,-2,"color");
}
