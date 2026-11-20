#include "sandbox.h"
#include "terrain_visibility.h"
#include <lua.h>
#include <lauxlib.h>
#include <stdlib.h>
#include <math.h>

static bool integer_field(lua_State* lua,const char* key,unsigned int* out,unsigned int min,unsigned int max)
{
	float value=0;
	if (!Sandbox_Number(lua,1,key,&value) || value<min || value>max || floorf(value)!=value) return false;
	*out=(unsigned int)value;
	return true;
}

static int terrain(lua_State* lua)
{
	PETerrainConfig c={.color={.35f,.55f,.3f,1}};
	bool valid=Sandbox_MutationAllowed(lua) && lua_istable(lua,1) &&
		integer_field(lua,"samplesX",&c.samplesX,2,1025) && integer_field(lua,"samplesZ",&c.samplesZ,2,1025) &&
		integer_field(lua,"cellsPerChunk",&c.cellsPerChunk,1,256) && Sandbox_Number(lua,1,"sizeX",&c.sizeX) &&
		Sandbox_Number(lua,1,"sizeZ",&c.sizeZ) && Sandbox_Number(lua,1,"chunkSize",&c.chunkSize);
	if (!valid) return Sandbox_Result(lua,false,"Terrain requires callback context and valid sample, world and chunk dimensions");
	size_t count=(size_t)c.samplesX*c.samplesZ;
	lua_getfield(lua,1,"heights");
	if (!lua_istable(lua,-1) || lua_rawlen(lua,-1)!=count) return Sandbox_Result(lua,false,"Terrain height count does not match sample dimensions");
	float* heights=malloc(count*sizeof(float));
	if (!heights) return Sandbox_Result(lua,false,"Cannot allocate height samples");
	for (size_t i=0;i<count && valid;i++)
	{
		lua_rawgeti(lua,-1,i+1);
		valid=lua_type(lua,-1)==LUA_TNUMBER && isfinite(lua_tonumber(lua,-1));
		heights[i]=valid ? lua_tonumber(lua,-1) : 0;
		lua_pop(lua,1);
	}
	lua_pop(lua,1);
	size_t splitCount=(size_t)(c.samplesX-1)*(c.samplesZ-1);
	uint8_t* splits=NULL;
	lua_getfield(lua,1,"splits");
	if (!lua_isnil(lua,-1))
	{
		valid=valid && lua_istable(lua,-1) && lua_rawlen(lua,-1)==splitCount;
		splits=valid ? malloc(splitCount) : NULL;
		valid=valid && splits;
		for (size_t i=0;i<splitCount && valid;i++)
		{
			lua_rawgeti(lua,-1,(lua_Integer)i+1);
			valid=lua_isinteger(lua,-1) && (lua_tointeger(lua,-1)==0 || lua_tointeger(lua,-1)==1);
			splits[i]=valid ? (uint8_t)lua_tointeger(lua,-1) : 0;
			lua_pop(lua,1);
		}
	}
	lua_pop(lua,1);
	char error[256]={0};
	PETerrain next={0};
	if (valid)
	{
		valid=PETerrain_Create(&c,heights,&next,error,sizeof(error));
		if (valid && splits) valid=PETerrain_SetSplits(&next,splits,splitCount,error,sizeof(error));
	}
	if (valid)
	{
		Sandbox_InvalidateTerrain();
		PETerrain_Dispose(&gWorld.terrain); gWorld.terrain=next;
	}
	else PETerrain_Dispose(&next);
	free(heights); free(splits);
	return Sandbox_Result(lua,valid,valid ? "" : error[0] ? error : "Heights must be finite; splits require one 0 or 1 per source cell");
}

static int density(lua_State* lua)
{
	lua_Integer cells=lua_isinteger(lua,1) ? lua_tointeger(lua,1) : 0;
	if (!Sandbox_MutationAllowed(lua) || cells<1 || cells>256) return Sandbox_Result(lua,false,"Density requires a callback and 1..256 cells per chunk");
	char error[256]={0};
	Sandbox_InvalidateTerrain();
	bool ok=PETerrain_Retessellate(&gWorld.terrain,(unsigned int)cells,error,sizeof(error));
	return Sandbox_Result(lua,ok,error);
}

static int height(lua_State* lua)
{
	float y=0;
	PEVector normal;
	bool valid=lua_type(lua,1)==LUA_TNUMBER && lua_type(lua,2)==LUA_TNUMBER &&
		PETerrain_Sample(&gWorld.terrain,lua_tonumber(lua,1),lua_tonumber(lua,2),&y,&normal);
	if (valid) lua_pushnumber(lua,y); else lua_pushnil(lua);
	return 1;
}

static int info(lua_State* lua)
{
	const PETerrainConfig* c=&gWorld.terrain.config;
	lua_createtable(lua,0,7);
	lua_pushinteger(lua,c->cellsPerChunk); lua_setfield(lua,-2,"cellsPerChunk");
	lua_pushinteger(lua,c->samplesX); lua_setfield(lua,-2,"samplesX");
	lua_pushinteger(lua,c->samplesZ); lua_setfield(lua,-2,"samplesZ");
	lua_pushnumber(lua,c->sizeX); lua_setfield(lua,-2,"sizeX");
	lua_pushnumber(lua,c->sizeZ); lua_setfield(lua,-2,"sizeZ");
	lua_pushnumber(lua,c->chunkSize); lua_setfield(lua,-2,"chunkSize");
	int chunks; size_t vertices,triangles;
	Sandbox_TerrainStats(&gWorld.terrain,&chunks,&vertices,&triangles);
	lua_pushinteger(lua,chunks); lua_setfield(lua,-2,"chunks");
	lua_pushboolean(lua,gWorld.terrain.streamed); lua_setfield(lua,-2,"streamed");
	return 1;
}

void Sandbox_AddTerrainModule(lua_State* lua)
{
	lua_pushcfunction(lua,terrain); lua_setfield(lua,-2,"terrain");
	lua_pushcfunction(lua,density); lua_setfield(lua,-2,"density");
	lua_pushcfunction(lua,height); lua_setfield(lua,-2,"height");
	lua_pushcfunction(lua,info); lua_setfield(lua,-2,"terrainInfo");
}
