#include "sandbox.h"
#include "pangea_world.h"
#include <lua.h>
#include <lauxlib.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

static int dispose_world(lua_State* lua)
{
	PEWorldResources_Dispose(lua_touserdata(lua,1)); return 0;
}

static PEWorldResources* owner(lua_State* lua)
{
	PEWorldResources* world=lua_newuserdatauv(lua,sizeof(*world),0);
	memset(world,0,sizeof(*world));
	if (luaL_newmetatable(lua,"Pangea.WorldResourceOwner"))
	{ lua_pushcfunction(lua,dispose_world); lua_setfield(lua,-2,"__gc"); }
	lua_setmetatable(lua,-2);
	return world;
}

static int bytes(lua_State* lua)
{
	size_t length=0;
	const char* path=lua_type(lua,1)==LUA_TSTRING ? lua_tolstring(lua,1,&length) : NULL;
	char resolved[1024];
	bool allowed=path && length>0 && length<sizeof(resolved) && strlen(path)==length && Sandbox_ResolveAsset(path,resolved,sizeof(resolved));
	PEWorldResources* allocation=owner(lua);
	FILE* file=allowed ? fopen(resolved,"rb") : NULL;
	long size=file && fseek(file,0,SEEK_END)==0 ? ftell(file) : -1;
	if (file) rewind(file);
	unsigned char* data=size>=0 && size<=64*1024*1024 ? malloc(size ? (size_t)size : 1) : NULL;
	allocation->storage=data;
	bool ok=data && file && fread(data,1,(size_t)size,file)==(size_t)size;
	if (file) fclose(file);
	Sandbox_Result(lua,ok,ok ? "" : "World asset must be a readable file inside the package, at most 64 MiB");
	if (ok) { lua_pushlstring(lua,(const char*)data,(size_t)size); lua_setfield(lua,-2,"bytes"); }
	PEWorldResources_Dispose(allocation); return 1;
}

static int resources(lua_State* lua)
{
	size_t length=0;
	const char* path=lua_type(lua,1)==LUA_TSTRING ? lua_tolstring(lua,1,&length) : NULL;
	char resolved[1024],error[256]={0};
	bool allowed=path && length>0 && length<sizeof(resolved) && strlen(path)==length && Sandbox_ResolveAsset(path,resolved,sizeof(resolved));
	/* Unlike model loading, raw resource imports never infer an unapproved sibling path. */
	PEWorldResources* world=owner(lua);
	bool ok=allowed && PEWorldResources_Load(resolved,world,error,sizeof(error));
	Sandbox_Result(lua,ok,ok ? "" : error[0] ? error : "World resource requires a file inside the package");
	if (!ok) return 1;
	lua_createtable(lua,(int)world->count,0);
	for (size_t i=0;i<world->count;i++)
	{
		const PEWorldResource* resource=&world->resources[i];
		lua_createtable(lua,0,5);
		lua_pushlstring(lua,resource->type,4); lua_setfield(lua,-2,"type");
		lua_pushinteger(lua,resource->id); lua_setfield(lua,-2,"id");
		lua_pushstring(lua,resource->name); lua_setfield(lua,-2,"name");
		lua_pushinteger(lua,resource->attributes); lua_setfield(lua,-2,"attributes");
		lua_pushlstring(lua,(const char*)resource->bytes,resource->length); lua_setfield(lua,-2,"bytes");
		lua_rawseti(lua,-2,(lua_Integer)i+1);
	}
	lua_setfield(lua,-2,"resources");
	PEWorldResources_Dispose(world);
	return 1;
}

void Sandbox_AddWorldDataModule(lua_State* lua)
{
	lua_pushcfunction(lua,resources); lua_setfield(lua,-2,"worldResources");
	lua_pushcfunction(lua,bytes); lua_setfield(lua,-2,"worldBytes");
}
