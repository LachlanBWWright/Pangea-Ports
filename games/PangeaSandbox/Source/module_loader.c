#include "sandbox.h"
#include "engine_modules.h"
#include <lua.h>
#include <lauxlib.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>

static int builtin(lua_State* lua,const char* name,const char* relative)
{
	for (const SandboxBuiltinModule* module=sandboxBuiltinModules;module->name;module++)
	{
		if (strcmp(module->name,name)) continue;
		char source[160]; snprintf(source,sizeof(source),"@engine/%s",relative);
		if (luaL_loadbufferx(lua,module->source,module->length,source,"t")!=LUA_OK) return 1;
		lua_pushstring(lua,source); return 2;
	}
	lua_pushfstring(lua,"Module file missing: %s",relative); return 1;
}

bool Sandbox_ResolveAsset(const char* path,char* output,size_t capacity)
{
	if (gSession.packaged) return PEPackage_Resolve(&gSession.package,path,output,capacity);
	if (!PEAssets_PathAllowed(path,gWorld.assetPath) || strlen(path)>=capacity) return false;
	memcpy(output,path,strlen(path)+1); return true;
}

static int search(lua_State* lua)
{
	size_t length=0;
	const char* name=lua_type(lua,1)==LUA_TSTRING ? lua_tolstring(lua,1,&length) : NULL;
	if (!name || !length || length>128 || strlen(name)!=length || name[0]=='.' || name[length-1]=='.' || strstr(name,".."))
	{ lua_pushliteral(lua,"Invalid package module name"); return 1; }
	char relative[256],resolved[1024];
	for (size_t i=0;i<length;i++)
	{
		char c=name[i];
		if (!((c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') || c=='_' || c=='-' || c=='.'))
		{ lua_pushliteral(lua,"Package module names must be dotted identifiers"); return 1; }
		relative[i]=c=='.' ? '/' : c;
	}
	memcpy(relative+length,".lua",5);
	if (!Sandbox_ResolveAsset(relative,resolved,sizeof(resolved))) { lua_pushliteral(lua,"Module is outside the package"); return 1; }
	FILE* file=fopen(resolved,"rb");
	if (!file)
	{
		if (errno==ENOENT || errno==ENOTDIR) return builtin(lua,name,relative);
		lua_pushfstring(lua,"Module file is unreadable: %s",relative); return 1;
	}
	long size=fseek(file,0,SEEK_END)==0 ? ftell(file) : -1;
	fclose(file);
	if (size<=0 || size>1024*1024) { lua_pushliteral(lua,"Module must contain 1..1048576 bytes"); return 1; }
	char* source=lua_newuserdatauv(lua,(size_t)size,0);
	file=fopen(resolved,"rb");
	bool read=file && fread(source,1,size,file)==(size_t)size;
	if (file) fclose(file);
	if (!read) { lua_pushliteral(lua,"Package module read failed"); return 1; }
	int result=luaL_loadbufferx(lua,source,(size_t)size,resolved,"t");
	lua_remove(lua,-2);
	if (result!=LUA_OK) return 1;
	lua_pushstring(lua,resolved); return 2;
}

void Sandbox_InstallPackageLoader(lua_State* lua)
{
	lua_getglobal(lua,"package"); lua_getfield(lua,-1,"searchers");
	lua_pushcfunction(lua,search); lua_rawseti(lua,-2,2);
	lua_pushnil(lua); lua_rawseti(lua,-2,3);
	lua_pushnil(lua); lua_rawseti(lua,-2,4);
	lua_pop(lua,2);
}
