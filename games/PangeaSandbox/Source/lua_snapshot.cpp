#include "snapshot_codec.h"
#include "snapshot_store.h"
extern "C" {
#include <lua.h>
#include <lauxlib.h>
}
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <memory>
#include <cstdio>

static bool plainData(lua_State* lua,int index,SnapshotJSON* output,int depth,int* nodes)
{
	if (depth>16 || ++*nodes>4096) return false;
	index=lua_absindex(lua,index);
	switch (lua_type(lua,index))
	{
		case LUA_TNONE:
		case LUA_TNIL: *output=nullptr; return true;
		case LUA_TBOOLEAN: *output=lua_toboolean(lua,index)!=0; return true;
		case LUA_TNUMBER:
			if (!std::isfinite(lua_tonumber(lua,index))) return false;
			if (lua_isinteger(lua,index)) *output=lua_tointeger(lua,index); else *output=lua_tonumber(lua,index);
			return true;
		case LUA_TSTRING:
		{
			size_t length; const char* text=lua_tolstring(lua,index,&length);
			if (length>8192) return false;
			*output=std::string(text,length); return true;
		}
		case LUA_TTABLE: break;
		default: return false;
	}
	if (lua_getmetatable(lua,index)) { lua_pop(lua,1); return false; }
	size_t length=lua_rawlen(lua,index),entries=0;
	bool array=length>0;
	*output=array ? SnapshotJSON::array() : SnapshotJSON::object();
	lua_pushnil(lua);
	while (lua_next(lua,index))
	{
		if (array)
		{
			if (!lua_isinteger(lua,-2) || lua_tointeger(lua,-2)<1 || static_cast<uint64_t>(lua_tointeger(lua,-2))>length)
			{ lua_pop(lua,2); return false; }
		}
		else
		{
			SnapshotJSON child;
			if (!plainData(lua,-1,&child,depth+1,nodes)) { lua_pop(lua,2); return false; }
			size_t keyLength; const char* key=lua_type(lua,-2)==LUA_TSTRING ? lua_tolstring(lua,-2,&keyLength) : nullptr;
			if (!key || !keyLength || keyLength>128) { lua_pop(lua,2); return false; }
			(*output)[std::string(key,keyLength)]=std::move(child);
		}
		entries++; lua_pop(lua,1);
	}
	if (!array) return true;
	if (entries!=length) return false;
	for (size_t i=1;i<=length;i++)
	{
		lua_rawgeti(lua,index,static_cast<lua_Integer>(i)); SnapshotJSON child;
		bool ok=plainData(lua,-1,&child,depth+1,nodes); lua_pop(lua,1);
		if (!ok) return false;
		output->push_back(std::move(child));
	}
	return true;
}

static void pushData(lua_State* lua,const SnapshotJSON& value)
{
	if (value.is_null()) lua_pushnil(lua);
	else if (value.is_boolean()) lua_pushboolean(lua,value.get<bool>());
	else if (value.is_number_integer()) lua_pushinteger(lua,value.get<lua_Integer>());
	else if (value.is_number()) lua_pushnumber(lua,value.get<lua_Number>());
	else if (value.is_string())
	{
		const auto& text=value.get_ref<const std::string&>(); lua_pushlstring(lua,text.data(),text.size());
	}
	else
	{
		lua_newtable(lua);
		for (auto item=value.begin();item!=value.end();++item)
		{
			if (value.is_array()) lua_pushinteger(lua,item-value.begin()+1);
			else lua_pushlstring(lua,item.key().data(),item.key().size());
			pushData(lua,item.value()); lua_rawset(lua,-3);
		}
	}
}

static bool capture(lua_State* lua,int state,char** text,char* error,size_t capacity)
{
	SnapshotJSON controller; int nodes=0;
	if (!Sandbox_MutationAllowed(lua) || !plainData(lua,state,&controller,0,&nodes))
	{ snprintf(error,capacity,"Checkpoint requires callback context and plain controller data (depth 16, 4096 nodes)"); return false; }
	std::string source=controller.dump(-1,' ',false,SnapshotJSON::error_handler_t::replace);
	return Sandbox_CaptureSnapshot(source.c_str(),text,error,capacity);
}

static int snapshot(lua_State* lua)
{
	char* text=nullptr,error[512]="";
	if (!capture(lua,1,&text,error,sizeof(error))) { lua_pushnil(lua); lua_pushstring(lua,error); return 2; }
	lua_pushstring(lua,text); free(text); return 1;
}

static int restore(lua_State* lua)
{
	size_t length=0; const char* text=lua_type(lua,1)==LUA_TSTRING ? lua_tolstring(lua,1,&length) : nullptr;
	char* controller=nullptr,error[512]=""; PangeaScriptObjectHandle handles[SANDBOX_ACTORS]; int count=0;
	bool ok=text && Sandbox_MutationAllowed(lua) && Sandbox_RestoreSnapshot(text,length,&controller,handles,&count,error,sizeof(error));
	Sandbox_Result(lua,ok,ok ? "" : error[0] ? error : "Checkpoint requires a callback and snapshot JSON string");
	if (!ok) return 1;
	SnapshotJSON data=SnapshotJSON::parse(controller,nullptr,false); free(controller);
	pushData(lua,data); lua_setfield(lua,-2,"controllerState");
	lua_newtable(lua);
	for (int i=0;i<count;i++)
	{
		lua_createtable(lua,0,2); lua_pushinteger(lua,handles[i].id); lua_setfield(lua,-2,"id");
		lua_pushinteger(lua,handles[i].generation); lua_setfield(lua,-2,"generation"); lua_rawseti(lua,-2,i+1);
	}
	lua_setfield(lua,-2,"handles");
	SnapshotJSON original=SnapshotJSON::parse(text,text+length,nullptr,false);
	lua_newtable(lua);
	for (int i=0;i<count;i++)
	{
		const auto& previous=original["actors"][i]["previous"];
		std::string name=std::to_string(previous["id"].get<int>())+":"+std::to_string(previous["generation"].get<uint32_t>());
		lua_createtable(lua,0,2); lua_pushinteger(lua,handles[i].id); lua_setfield(lua,-2,"id");
		lua_pushinteger(lua,handles[i].generation); lua_setfield(lua,-2,"generation"); lua_setfield(lua,-2,name.c_str());
	}
	lua_setfield(lua,-2,"handleMap"); return 1;
}

static bool key(lua_State* lua,const char** output)
{
	size_t length=0; *output=lua_type(lua,1)==LUA_TSTRING ? lua_tolstring(lua,1,&length) : nullptr;
	if (!*output || !length || length>40 || strlen(*output)!=length) return false;
	for (size_t i=0;i<length;i++) if (!(SDL_isalnum((*output)[i]) || (*output)[i]=='_' || (*output)[i]=='-' || (*output)[i]=='.')) return false;
	return true;
}

static int save(lua_State* lua)
{
	const char* name; char* text=nullptr,error[512]="";
	bool ok=key(lua,&name) && capture(lua,2,&text,error,sizeof(error));
	if (ok) ok=Sandbox_SaveCheckpoint(name,text,strlen(text),error,sizeof(error));
	free(text);
	return Sandbox_Result(lua,ok,ok ? "" : error[0] ? error : "Checkpoint save failed: invalid key or storage budget");
}

static int load(lua_State* lua)
{
	const char* name; size_t length=0; char* text=nullptr,error[512]="";
	if (!Sandbox_MutationAllowed(lua) || !key(lua,&name)) return Sandbox_Result(lua,false,"Checkpoint load requires callback context and a valid key");
	if (!Sandbox_LoadCheckpoint(name,&text,&length,error,sizeof(error))) return Sandbox_Result(lua,false,error);
	lua_settop(lua,0); lua_pushlstring(lua,text,length); free(text);
	return restore(lua);
}

void Sandbox_AddSnapshotModule(lua_State* lua)
{
	lua_pushcfunction(lua,snapshot); lua_setfield(lua,-2,"snapshot");
	lua_pushcfunction(lua,restore); lua_setfield(lua,-2,"restore");
	lua_pushcfunction(lua,save); lua_setfield(lua,-2,"saveSnapshot");
	lua_pushcfunction(lua,load); lua_setfield(lua,-2,"loadSnapshot");
}
