static int lua_resource_owner(lua_State* lua)
{
	PangeaScriptObjectHandle owner = {0};
	if (PangeaScriptBackend_GetCallbackOwner(current_backend(lua), &owner) && owner.id>0) push_handle(lua, owner);
	else lua_pushnil(lua);
	return 1;
}

static int lua_resource_notices(lua_State* lua)
{
	PangeaScriptObjectNotice notice;
	lua_newtable(lua);
	int count = 0;
	while (PangeaScript_PollObjectNotice(&notice))
	{
		lua_createtable(lua, 0, 3);
		push_handle(lua, notice.object); lua_setfield(lua, -2, "object");
		lua_pushboolean(lua, notice.death); lua_setfield(lua, -2, "death");
		lua_pushstring(lua, notice.reason); lua_setfield(lua, -2, "reason");
		if (notice.event)
		{
			lua_pushstring(lua, notice.event); lua_setfield(lua, -2, "event");
			lua_pushinteger(lua, notice.playerNum); lua_setfield(lua, -2, "playerNum");
		}
		freeze_table(lua,-1,0);
		lua_rawseti(lua, -2, ++count);
	}
	return 1;
}

static int lua_resource_with_owner(lua_State* lua)
{
	PangeaScriptBackend* backend=current_backend(lua);
	PangeaScriptObjectHandle owner={0};
	bool hasOwner=!lua_isnil(lua,1);
	if ((hasOwner && !read_handle(lua,1,&owner)) || !lua_isfunction(lua,2)) return luaL_error(lua,"Invalid resource callback owner");
	bool previousHasOwner=backend->hasCurrentObject;
	PangeaScriptObjectHandle previous=backend->currentObject;
	int arguments=lua_gettop(lua);
	backend->hasCurrentObject=hasOwner;
	backend->currentObject=owner;
	lua_pushvalue(lua,2);
	for (int i=3;i<=arguments;i++) lua_pushvalue(lua,i);
	char error[1024]={0};
	PangeaScriptStatus status=protected_call(lua,arguments-2,LUA_MULTRET,PANGEA_LUA_EVENT_BUDGET,error,sizeof(error));
	backend->hasCurrentObject=previousHasOwner;
	backend->currentObject=previous;
	if (status!=PANGEA_SCRIPT_OK) { lua_pushstring(lua,error); return lua_error(lua); }
	return lua_gettop(lua)-arguments;
}

static int lua_resource_library(lua_State* lua)
{
	PangeaScriptBackend* backend = current_backend(lua);
	if (luaL_loadbuffer(lua, kPangeaResourcesSource, sizeof(kPangeaResourcesSource) - 1, "@pangea/resources.lua") != LUA_OK)
		return lua_error(lua);
	lua_pushlightuserdata(lua, backend);
	lua_pushcclosure(lua, lua_resource_owner, 1);
	lua_pushcfunction(lua, lua_resource_notices);
	lua_pushlightuserdata(lua, backend); lua_pushcclosure(lua, lua_resource_with_owner, 1);
	lua_call(lua, 3, 1);
	lua_pushvalue(lua, -1);
	lua_setfield(lua, LUA_REGISTRYINDEX, "PangeaResourceLibrary");
	return 1;
}

static int lua_resource_create(lua_State* lua)
{
	lua_getfield(lua, LUA_REGISTRYINDEX, "PangeaResourceLibrary");
	if (!lua_istable(lua, -1))
	{
		lua_pop(lua, 1);
		lua_pushlightuserdata(lua, current_backend(lua));
		lua_pushcclosure(lua, lua_resource_library, 1);
		lua_call(lua, 0, 1);
	}
	lua_getfield(lua, -1, "create");
	if (lua_istable(lua, 1)) lua_pushvalue(lua, 1); else lua_pushnil(lua);
	lua_call(lua, 1, 2);
	return 2;
}

void PangeaScriptBackend_ClearResourceGroups(PangeaScriptBackend* backend, PangeaScriptObjectHandle owner, const char* reason)
{
	if (!backend || !backend->lua) return;
	lua_State* lua = backend->lua;
	int top = lua_gettop(lua);
	lua_getfield(lua, LUA_REGISTRYINDEX, "PangeaResourceLibrary");
	if (lua_istable(lua, -1))
	{
		lua_getfield(lua, -1, "_cleanup");
		if (lua_isfunction(lua, -1))
		{
			push_optional_handle(lua, owner);
			lua_pushstring(lua, reason);
			char error[1024];
			(void) protected_call(lua, 2, 0, PANGEA_LUA_EVENT_BUDGET, error, sizeof(error));
		}
	}
	lua_settop(lua, top);
}
