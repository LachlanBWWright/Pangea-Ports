#include "sandbox.h"
#include <lua.h>
#include <lauxlib.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static const char* asset_path(lua_State* lua)
{
	static char resolved[1024];
	size_t length=0;
	const char* path=lua_type(lua,1)==LUA_TSTRING ? lua_tolstring(lua,1,&length) : NULL;
	return path && length>0 && length<1024 && strlen(path)==length && Sandbox_ResolveAsset(path,resolved,sizeof(resolved)) ? resolved : NULL;
}

static void push_vector(lua_State* lua,PEVector vector)
{
	lua_createtable(lua,0,3);
	lua_pushnumber(lua,vector.x); lua_setfield(lua,-2,"x");
	lua_pushnumber(lua,vector.y); lua_setfield(lua,-2,"y");
	lua_pushnumber(lua,vector.z); lua_setfield(lua,-2,"z");
}

static void push_groups(lua_State* lua,int index)
{
	lua_newtable(lua);
	int count=0;
	for (int group=0;group<PE_MAX_MESHES;group++)
	{
		PEVector min,max;
		if (!PEModel_GroupBounds(&gWorld.models[index],group,&min,&max)) continue;
		lua_createtable(lua,0,4);
		char id[64]; Sandbox_ModelID(index,group,id,sizeof(id));
		lua_pushstring(lua,id); lua_setfield(lua,-2,"id");
		lua_pushinteger(lua,group); lua_setfield(lua,-2,"index");
		push_vector(lua,min); lua_setfield(lua,-2,"min");
		push_vector(lua,max); lua_setfield(lua,-2,"max");
		lua_rawseti(lua,-2,++count);
	}
}

static int model(lua_State* lua)
{
	const char* path=asset_path(lua);
	char error[256]={0};
	int index=0;
	bool ok=Sandbox_MutationAllowed(lua) && path && Sandbox_LoadModel(path,&index,error,sizeof(error));
	Sandbox_Result(lua,ok,ok ? "" : error[0] ? error : "Model loading requires a callback and file path");
	if (ok)
	{
		int first=0;
		while (first<PE_MAX_MESHES && !gWorld.models[index].groups[first].present) first++;
		char id[64]; Sandbox_ModelID(index,first,id,sizeof(id));
		lua_pushstring(lua,id); lua_setfield(lua,-2,"id");
		lua_pushinteger(lua,gWorld.models[index].meshCount); lua_setfield(lua,-2,"meshes");
		push_groups(lua,index); lua_setfield(lua,-2,"groups");
	}
	return 1;
}

static int resources(lua_State* lua)
{
	const char* path=asset_path(lua);
	char error[256]={0};
	int types=0,resources=0;
	bool allowed=path && (gSession.packaged ? PEAssets_ResourcePathAllowedInRoot(path,gSession.package.root) : PEAssets_ResourcePathAllowed(path,gWorld.assetPath));
	bool ok=allowed && PEResource_Inspect(path,&types,&resources,error,sizeof(error));
	Sandbox_Result(lua,ok,ok ? "" : error[0] ? error : "Resource path is outside the package or explicit model permission");
	lua_pushinteger(lua,types); lua_setfield(lua,-2,"types");
	lua_pushinteger(lua,resources); lua_setfield(lua,-2,"resources");
	return 1;
}

static int resource(lua_State* lua)
{
	const char* path=asset_path(lua);
	size_t typeLength=0;
	const char* type=lua_type(lua,2)==LUA_TSTRING ? lua_tolstring(lua,2,&typeLength) : NULL;
	lua_Integer id=lua_isinteger(lua,3) ? lua_tointeger(lua,3) : 32768;
	unsigned char* bytes=NULL; size_t length=0; char error[256]={0};
	bool allowed=path && (gSession.packaged ? PEAssets_ResourcePathAllowedInRoot(path,gSession.package.root) : PEAssets_ResourcePathAllowed(path,gWorld.assetPath));
	bool ok=allowed && type && typeLength==4 && id>=-32768 && id<=32767 && PEResource_Read(path,type,id,&bytes,&length,error,sizeof(error));
	if (ok) lua_pushlstring(lua,(const char*)bytes,length); else lua_pushnil(lua);
	free(bytes);
	Sandbox_Result(lua,ok,ok ? "" : error[0] ? error : "Resource requires an allowed path, four-byte type and signed 16-bit ID");
	return 2;
}

static int release(lua_State* lua)
{
	int index,group; char error[256]={0};
	const char* id=lua_type(lua,1)==LUA_TSTRING ? lua_tostring(lua,1) : NULL;
	bool ok=Sandbox_MutationAllowed(lua) && id && Sandbox_ModelFromID(id,&index,&group) && Sandbox_ReleaseModel(index,error,sizeof(error));
	return Sandbox_Result(lua,ok,ok ? "" : error[0] ? error : "Release requires a current model ID and callback context");
}

void Sandbox_AddAssetModule(lua_State* lua)
{
	lua_pushcfunction(lua,model); lua_setfield(lua,-2,"model");
	lua_pushcfunction(lua,resources); lua_setfield(lua,-2,"resources");
	lua_pushcfunction(lua,resource); lua_setfield(lua,-2,"resource");
	lua_pushcfunction(lua,release); lua_setfield(lua,-2,"releaseModel");
}
