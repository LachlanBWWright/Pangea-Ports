static int lua_spatial_call(lua_State* lua, const char* name)
{
	int arguments=lua_gettop(lua);
	lua_getfield(lua,LUA_REGISTRYINDEX,"PangeaSpatialLibrary");
	if (!lua_istable(lua,-1))
	{
		lua_pop(lua,1);
		if (luaL_loadbuffer(lua,kPangeaSpatialSource,sizeof(kPangeaSpatialSource)-1,"@pangea/spatial.lua")!=LUA_OK) return lua_error(lua);
		lua_call(lua,0,1);
		lua_pushvalue(lua,-1); lua_setfield(lua,LUA_REGISTRYINDEX,"PangeaSpatialLibrary");
	}
	lua_getfield(lua,-1,name);
	for (int i=1;i<=arguments;i++) lua_pushvalue(lua,i);
	lua_call(lua,arguments,1);
	return 1;
}

static int lua_spatial_find_ground(lua_State* lua) { return lua_spatial_call(lua,"findGround"); }
static int lua_spatial_crossing(lua_State* lua) { return lua_spatial_call(lua,"crossing"); }
