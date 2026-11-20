#include "sandbox.h"
#include "effects.h"
#include <lua.h>
#include <lauxlib.h>
#include <string.h>

static bool optional_vector(lua_State* lua,const char* key,PEVector* value)
{
	lua_getfield(lua,1,key);
	bool ok=lua_isnil(lua,-1) || Sandbox_Vector(lua,-1,value);
	lua_pop(lua,1); return ok;
}

static bool optional_number(lua_State* lua,int table,const char* key,float* value)
{
	lua_getfield(lua,table,key); bool absent=lua_isnil(lua,-1); lua_pop(lua,1);
	return absent || Sandbox_Number(lua,table,key,value);
}

static bool read_color(lua_State* lua,int index,PEColor* color)
{
	return lua_istable(lua,index) && Sandbox_Number(lua,index,"r",&color->r) && Sandbox_Number(lua,index,"g",&color->g) &&
		Sandbox_Number(lua,index,"b",&color->b) && Sandbox_Number(lua,index,"a",&color->a) &&
		color->r>=0 && color->r<=1 && color->g>=0 && color->g<=1 && color->b>=0 && color->b<=1 && color->a>=0 && color->a<=1;
}

static int create(lua_State* lua)
{
	SandboxEmitterConfig config={.color={1,1,1,1},.size=8,.lifetime=1,.seed=1};
	bool valid=Sandbox_MutationAllowed(lua) && lua_istable(lua,1);
	if (valid)
	{
		valid=optional_vector(lua,"position",&config.position) && optional_vector(lua,"velocity",&config.velocity) &&
			optional_vector(lua,"spread",&config.spread) && optional_vector(lua,"acceleration",&config.acceleration) &&
			optional_number(lua,1,"size",&config.size) && optional_number(lua,1,"lifetime",&config.lifetime) && optional_number(lua,1,"rate",&config.rate);
		lua_getfield(lua,1,"color");
		valid=valid && (lua_isnil(lua,-1) || read_color(lua,lua_absindex(lua,-1),&config.color)); lua_pop(lua,1);
		lua_getfield(lua,1,"seed");
		if (!lua_isnil(lua,-1))
		{
			valid=valid && lua_isinteger(lua,-1) && lua_tointeger(lua,-1)>=0 && (unsigned long long)lua_tointeger(lua,-1)<=UINT32_MAX;
			if (valid) config.seed=(unsigned int)lua_tointeger(lua,-1);
		}
		lua_pop(lua,1);
		lua_getfield(lua,1,"owner");
		if (!lua_isnil(lua,-1))
		{
			SandboxActor* actor=Sandbox_LuaActor(lua,lua_absindex(lua,-1));
			valid=valid && actor;
			if (actor) config.owner=actor->handle;
		}
		lua_pop(lua,1);
	}
	SandboxEmitterHandle handle={0};
	if (!valid || !Sandbox_EmitterCreate(&config,&handle))
	{ lua_pushnil(lua); lua_pushliteral(lua,"Invalid emitter configuration or emitter budget exhausted"); return 2; }
	lua_createtable(lua,0,2);
	lua_pushinteger(lua,handle.id); lua_setfield(lua,-2,"id");
	lua_pushinteger(lua,handle.generation); lua_setfield(lua,-2,"generation"); return 1;
}

static SandboxEmitterHandle read_handle(lua_State* lua)
{
	SandboxEmitterHandle handle={0};
	if (!lua_istable(lua,1)) return handle;
	lua_getfield(lua,1,"id"); lua_getfield(lua,1,"generation");
	if (lua_isinteger(lua,-2) && lua_isinteger(lua,-1) && lua_tointeger(lua,-2)>0 && lua_tointeger(lua,-2)<=SANDBOX_EMITTERS &&
		lua_tointeger(lua,-1)>0 && (unsigned long long)lua_tointeger(lua,-1)<=UINT32_MAX)
		handle=(SandboxEmitterHandle){(unsigned int)lua_tointeger(lua,-2),(unsigned int)lua_tointeger(lua,-1)};
	lua_pop(lua,2); return handle;
}

static int burst(lua_State* lua)
{
	bool valid=Sandbox_MutationAllowed(lua) && lua_isinteger(lua,2) && lua_tointeger(lua,2)>=0 && lua_tointeger(lua,2)<=SANDBOX_PARTICLES;
	bool ok=valid && Sandbox_EmitterBurst(read_handle(lua),(unsigned int)lua_tointeger(lua,2));
	return Sandbox_Result(lua,ok,ok ? "" : "Burst requires a live emitter, callback, integer count and particle capacity");
}

static int stop(lua_State* lua)
{
	bool ok=Sandbox_MutationAllowed(lua) && Sandbox_EmitterStop(read_handle(lua));
	return Sandbox_Result(lua,ok,ok ? "" : "Stop requires a live emitter and callback context");
}

static int info(lua_State* lua)
{
	SandboxEmitterInfo value;
	if (!Sandbox_EmitterInfo(read_handle(lua),&value)) { lua_pushnil(lua); return 1; }
	lua_createtable(lua,0,3);
	lua_pushinteger(lua,value.alive); lua_setfield(lua,-2,"alive");
	lua_pushinteger(lua,value.spawned); lua_setfield(lua,-2,"spawned");
	lua_pushboolean(lua,value.emitting); lua_setfield(lua,-2,"emitting"); return 1;
}

static int material(lua_State* lua)
{
	SandboxActor* actor=Sandbox_LuaActor(lua,1);
	bool valid=actor && Sandbox_MutationAllowed(lua) && lua_istable(lua,2);
	PEColor tint=actor ? actor->color : (PEColor){1,1,1,1}; bool unlit=actor && actor->unlit;
	if (valid)
	{
		lua_getfield(lua,2,"tint"); valid=lua_isnil(lua,-1) || read_color(lua,lua_absindex(lua,-1),&tint); lua_pop(lua,1);
		lua_getfield(lua,2,"unlit"); valid=valid && (lua_isnil(lua,-1) || lua_isboolean(lua,-1));
		if (lua_isboolean(lua,-1)) unlit=lua_toboolean(lua,-1); lua_pop(lua,1);
	}
	if (valid) { actor->color=tint; actor->unlit=unlit; }
	return Sandbox_Result(lua,valid,valid ? "" : "Material requires live actor, callback, tint RGBA 0..1 and boolean unlit");
}

void Sandbox_AddEffectsModule(lua_State* lua)
{
	lua_pushcfunction(lua,create); lua_setfield(lua,-2,"emitter");
	lua_pushcfunction(lua,burst); lua_setfield(lua,-2,"burst");
	lua_pushcfunction(lua,stop); lua_setfield(lua,-2,"stopEmitter");
	lua_pushcfunction(lua,info); lua_setfield(lua,-2,"emitterInfo");
	lua_pushcfunction(lua,material); lua_setfield(lua,-2,"material");
}
