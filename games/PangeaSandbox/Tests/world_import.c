#include "pangea_world.h"
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
#include <stdio.h>
#include <stdlib.h>

static int resources(lua_State* lua)
{
	PEWorldResources world={0}; char error[256]={0};
	bool ok=PEWorldResources_Load(luaL_checkstring(lua,1),&world,error,sizeof(error));
	lua_newtable(lua); lua_pushboolean(lua,ok); lua_setfield(lua,-2,"ok");
	lua_pushstring(lua,error); lua_setfield(lua,-2,"message");
	lua_newtable(lua);
	for (size_t i=0;i<world.count;i++)
	{
		PEWorldResource* resource=&world.resources[i];
		lua_newtable(lua);
		lua_pushlstring(lua,resource->type,4); lua_setfield(lua,-2,"type");
		lua_pushinteger(lua,resource->id); lua_setfield(lua,-2,"id");
		lua_pushinteger(lua,resource->attributes); lua_setfield(lua,-2,"attributes");
		lua_pushlstring(lua,(const char*)resource->bytes,resource->length); lua_setfield(lua,-2,"bytes");
		lua_rawseti(lua,-2,(lua_Integer)i+1);
	}
	lua_setfield(lua,-2,"resources"); PEWorldResources_Dispose(&world); return 1;
}

static int bytes(lua_State* lua)
{
	FILE* file=fopen(luaL_checkstring(lua,1),"rb");
	long length=file && !fseek(file,0,SEEK_END) ? ftell(file) : -1;
	if (file) rewind(file);
	char* data=length>0 && length<=64*1024*1024 ? malloc((size_t)length) : NULL;
	bool ok=data && fread(data,1,(size_t)length,file)==(size_t)length;
	if (file) fclose(file);
	lua_newtable(lua); lua_pushboolean(lua,ok); lua_setfield(lua,-2,"ok");
	if (ok) { lua_pushlstring(lua,data,(size_t)length); lua_setfield(lua,-2,"bytes"); }
	free(data); return 1;
}

int main(int argc,char** argv)
{
	if (argc<3) return 2;
	lua_State* lua=luaL_newstate(); if (!lua) return 2;
	luaL_openlibs(lua);
	lua_newtable(lua);
	lua_pushcfunction(lua,resources); lua_setfield(lua,-2,"worldResources");
	lua_pushcfunction(lua,bytes); lua_setfield(lua,-2,"worldBytes");
	lua_getglobal(lua,"package"); lua_getfield(lua,-1,"loaded");
	lua_pushvalue(lua,-3); lua_setfield(lua,-2,"engine"); lua_pop(lua,3);
	lua_pushstring(lua,argv[2]); lua_setglobal(lua,"REPOSITORY_ROOT");
	lua_newtable(lua);
	for (int i=3;i<argc;i++) { lua_pushstring(lua,argv[i]); lua_rawseti(lua,-2,i-2); }
	lua_setglobal(lua,"CORPUS");
	int status=luaL_dofile(lua,argv[1]);
	if (status) fprintf(stderr,"%s\n",lua_tostring(lua,-1));
	lua_close(lua); return status ? 1 : 0;
}
