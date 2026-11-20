#include "sandbox.h"
#include <lua.h>
#include <lauxlib.h>
#include <stdlib.h>
#include <string.h>

static bool string(lua_State* lua,int table,const char* field,char* out,size_t size,bool optional)
{
	lua_getfield(lua,table,field);
	if (optional && lua_isnil(lua,-1)) { lua_pop(lua,1); return true; }
	size_t length=0; const char* value=lua_type(lua,-1)==LUA_TSTRING ? lua_tolstring(lua,-1,&length) : NULL;
	bool valid=value && length<size && strlen(value)==length;
	if (valid) memcpy(out,value,length+1);
	lua_pop(lua,1); return valid;
}

static bool boolean(lua_State* lua,int table,const char* field,bool* out)
{
	lua_getfield(lua,table,field);
	bool valid=lua_isnil(lua,-1) || lua_isboolean(lua,-1);
	if (lua_isboolean(lua,-1)) *out=lua_toboolean(lua,-1);
	lua_pop(lua,1); return valid;
}

static bool widget(lua_State* lua,int index,SandboxWidget* out)
{
	index=lua_absindex(lua,index); char type[16];
	if (!lua_istable(lua,index) || !string(lua,index,"id",out->id,sizeof(out->id),false) || !out->id[0] ||
		!string(lua,index,"type",type,sizeof(type),false) || !string(lua,index,"text",out->text,sizeof(out->text),false) ||
		!string(lua,index,"shortcut",out->shortcut,sizeof(out->shortcut),true) || !boolean(lua,index,"disabled",&out->disabled)) return false;
	out->type=!strcmp(type,"text") ? 0 : !strcmp(type,"button") ? 1 : !strcmp(type,"meter") ? 2 : -1;
	if (out->type<0) return false;
	if (out->shortcut[0] && SDL_GetScancodeFromName(out->shortcut)==SDL_SCANCODE_UNKNOWN) return false;
	return out->type!=2 || (Sandbox_Number(lua,index,"value",&out->value) && Sandbox_Number(lua,index,"max",&out->max) &&
		out->max>0 && out->value>=0 && out->value<=out->max);
}

static int set_ui(lua_State* lua)
{
	if (!Sandbox_MutationAllowed(lua) || !lua_istable(lua,1)) return Sandbox_Result(lua,false,"UI requires a callback and a bounded widget declaration");
	SandboxUI* next=lua_newuserdatauv(lua,sizeof(*next),0);
	memset(next,0,sizeof(*next));
	next->focus=-1;
	bool valid=string(lua,1,"title",next->title,sizeof(next->title),true) && boolean(lua,1,"modal",&next->modal);
	lua_getfield(lua,1,"widgets");
	valid=valid && lua_istable(lua,-1) && lua_rawlen(lua,-1)<=SANDBOX_UI_NODES;
	if (valid) next->count=(int)lua_rawlen(lua,-1);
	for (int i=0;valid && i<next->count;i++)
	{
		lua_rawgeti(lua,-1,i+1); valid=widget(lua,-1,&next->nodes[i]); lua_pop(lua,1);
		for (int j=0;valid && j<i;j++) if (!strcmp(next->nodes[j].id,next->nodes[i].id)) valid=false;
		if (next->focus<0 && next->nodes[i].type==1 && !next->nodes[i].disabled) next->focus=i;
	}
	lua_pop(lua,1);
	if (valid)
	{
		if (next->modal && !gSession.ui.modal) memset(gWorld.keys,0,sizeof(gWorld.keys));
		next->revision=gSession.ui.revision;
		next->scroll=gSession.ui.scroll; next->keyboardFocus=gSession.ui.keyboardFocus;
		next->focus=gSession.ui.focus>=0 && gSession.ui.focus<next->count && next->nodes[gSession.ui.focus].type==1 && !next->nodes[gSession.ui.focus].disabled ? gSession.ui.focus : next->focus;
		if (memcmp(next,&gSession.ui,sizeof(*next))) { next->revision++; gSession.ui=*next; }
	}
	return Sandbox_Result(lua,valid,valid ? "" : "UI has invalid, duplicate or over-budget widgets");
}

static int events(lua_State* lua)
{
	lua_newtable(lua);
	if (!Sandbox_MutationAllowed(lua)) return 1;
	int count=0;
	for (int i=0;i<gSession.actionCount;i++)
	{
		if (gSession.actions[i].generation!=gSession.generation || gSession.actions[i].revision!=gSession.ui.revision) continue;
		lua_createtable(lua,0,2);
		lua_pushstring(lua,gSession.actions[i].id); lua_setfield(lua,-2,"id");
		lua_pushinteger(lua,gSession.actions[i].generation); lua_setfield(lua,-2,"generation");
		lua_rawseti(lua,-2,++count);
	}
	gSession.actionCount=0; return 1;
}

void Sandbox_AddUIModule(lua_State* lua)
{
	lua_pushcfunction(lua,set_ui); lua_setfield(lua,-2,"ui");
	lua_pushcfunction(lua,events); lua_setfield(lua,-2,"uiEvents");
}
