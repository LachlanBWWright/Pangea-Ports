#include "sandbox.h"
#include "terrain_visibility.h"
#include <lua.h>
#include <lauxlib.h>
#include <math.h>

static int rendering(lua_State* lua)
{
	SandboxTerrainRendering next=gTerrainCache.config;
	float chunks=0,bytes=0;
	bool valid=Sandbox_MutationAllowed(lua) && lua_istable(lua,1) &&
		Sandbox_Number(lua,1,"viewDistance",&next.viewDistance) && Sandbox_Number(lua,1,"lodDistance",&next.lodDistance) &&
		Sandbox_Number(lua,1,"maxCachedChunks",&chunks) && Sandbox_Number(lua,1,"maxCacheBytes",&bytes) &&
		chunks>=1 && chunks<=SANDBOX_TERRAIN_CACHE && floorf(chunks)==chunks &&
		bytes>=1024*1024 && bytes<=64*1024*1024 && floorf(bytes)==bytes;
	if (!valid) return Sandbox_Result(lua,false,"Terrain rendering requires distances, 1..128 cached chunks and a 1..64 MiB combined CPU/GPU mesh budget");
	next.maxCachedChunks=(unsigned int)chunks; next.maxCacheBytes=(size_t)bytes;
	if (!Sandbox_TerrainRenderingValid(next)) return Sandbox_Result(lua,false,"Terrain rendering distances require finite values in 1..20000000");
	Sandbox_InvalidateTerrain(); gTerrainCache.config=next;
	return Sandbox_Result(lua,true,"");
}

static int info(lua_State* lua)
{
	lua_createtable(lua,0,7);
	lua_pushnumber(lua,gTerrainCache.config.viewDistance); lua_setfield(lua,-2,"viewDistance");
	lua_pushnumber(lua,gTerrainCache.config.lodDistance); lua_setfield(lua,-2,"lodDistance");
	lua_pushinteger(lua,gTerrainCache.config.maxCachedChunks); lua_setfield(lua,-2,"maxCachedChunks");
	lua_pushinteger(lua,gTerrainCache.config.maxCacheBytes); lua_setfield(lua,-2,"maxCacheBytes");
	lua_pushinteger(lua,gTerrainCache.bytes); lua_setfield(lua,-2,"cacheBytes");
	lua_pushinteger(lua,gTerrainCache.drawn); lua_setfield(lua,-2,"drawnChunks");
	lua_pushinteger(lua,gTerrainCache.culled); lua_setfield(lua,-2,"culledChunks");
	return 1;
}

void Sandbox_AddTerrainRenderModule(lua_State* lua)
{
	lua_pushcfunction(lua,rendering); lua_setfield(lua,-2,"terrainRendering");
	lua_pushcfunction(lua,info); lua_setfield(lua,-2,"terrainRenderInfo");
}
