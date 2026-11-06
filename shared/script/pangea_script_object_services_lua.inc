static int spawn_result(lua_State* lua, lua_CFunction spawn)
{
	int count = lua_gettop(lua);
	PangeaScriptVector3 position;
	if (!read_vector(lua, 2, &position) || (!lua_isnoneornil(lua, 3) && !lua_istable(lua, 3)))
		return push_object_argument_error(lua, "Spawn requires a position and optional options table");
	const char* placement = "native";
	if (lua_istable(lua, 3))
	{
		lua_getfield(lua, 3, "placement");
		if (!lua_isnil(lua, -1))
		{
			if (lua_type(lua, -1) != LUA_TSTRING) return push_object_argument_error(lua, "placement must be native, world or ground");
			placement = lua_tostring(lua, -1);
		}
		if (strcmp(placement, "native") && strcmp(placement, "world") && strcmp(placement, "ground"))
			return push_object_argument_error(lua, "placement must be native, world or ground");
		lua_pop(lua, 1);
	}
	PangeaScriptTerrainSample terrain;
	if (!strcmp(placement, "ground") && !PangeaScript_SampleTerrain(position.x, position.z, &terrain))
		return push_object_command_result(lua, PANGEA_SCRIPT_INCOMPATIBLE_ITEM, "Ground placement requires terrain sampling", false, (PangeaScriptObjectHandle){0});
	lua_pushcfunction(lua, spawn);
	for (int i = 1; i <= count; i++) lua_pushvalue(lua, i);
	if (lua_pcall(lua, count, 1, 0) != LUA_OK)
		return push_object_argument_error(lua, lua_tostring(lua, -1));
	PangeaScriptObjectHandle handle = {0};
	bool hasHandle = read_handle(lua, -1, &handle);
	PangeaScriptStatus status = PangeaScript_GetLastStatus();
	char message[1024];
	snprintf(message, sizeof(message), "%s", PangeaScript_GetLastError());
	if (status == PANGEA_SCRIPT_OK && !hasHandle)
	{
		status = PANGEA_SCRIPT_INCOMPATIBLE_ITEM;
		snprintf(message, sizeof(message), "Spawn did not produce a controllable object");
	}
	if (status == PANGEA_SCRIPT_OK && strcmp(placement, "native"))
	{
		PangeaScriptBounds bounds; PangeaScriptVector3 offset;
		bool placed = true;
		if (!strcmp(placement, "ground"))
		{
			placed = PangeaScript_GetObjectGeometry(handle, &bounds, &offset);
			if (placed) position.y = terrain.height + offset.y;
		}
		placed = placed && PangeaScript_SetObjectPosition(handle, &position);
		if (!placed)
		{
			status = PANGEA_SCRIPT_INCOMPATIBLE_ITEM;
			snprintf(message, sizeof(message), "Spawned object cannot provide the requested placement");
			(void) PangeaScript_DeleteObject(handle);
			hasHandle = false;
		}
	}
	return push_object_command_result(lua, status, message, hasHandle && status == PANGEA_SCRIPT_OK, handle);
}

static int lua_spawn_native_result(lua_State* lua) { return spawn_result(lua, lua_spawn_native_legacy); }
static int lua_spawn_scripted_result(lua_State* lua) { return spawn_result(lua, lua_spawn_scripted_legacy); }

static int spawn_with_optional_placement(lua_State* lua, lua_CFunction legacy)
{
	bool placement = false;
	if (lua_istable(lua, 3)) { lua_getfield(lua, 3, "placement"); placement = !lua_isnil(lua, -1); lua_pop(lua, 1); }
	if (!placement) return legacy(lua);
	spawn_result(lua, legacy);
	lua_getfield(lua, -1, "primary");
	return 1;
}

static int lua_spawn_native(lua_State* lua) { return spawn_with_optional_placement(lua, lua_spawn_native_legacy); }
static int lua_spawn_scripted(lua_State* lua) { return spawn_with_optional_placement(lua, lua_spawn_scripted_legacy); }

static int lua_object_acquire_control(lua_State* lua)
{
	PangeaScriptObjectHandle handle;
	if (!read_handle(lua, 1, &handle)) return push_object_argument_error(lua, "A live object handle is required");
	uint32_t token = PangeaScript_AcquireObjectControl(handle);
	push_object_command_result(lua, PangeaScript_GetLastStatus(), PangeaScript_GetLastError(), token != 0, handle);
	if (token) { lua_pushinteger(lua, token); lua_setfield(lua, -2, "token"); }
	return 1;
}

static int lua_object_release_control(lua_State* lua)
{
	PangeaScriptObjectHandle handle;
	if (!read_handle(lua, 1, &handle) || !lua_isinteger(lua, 2) || lua_tointeger(lua, 2) <= 0 || (lua_Unsigned)lua_tointeger(lua, 2) > UINT32_MAX)
		return push_object_argument_error(lua, "A live handle and positive control token are required");
	(void) PangeaScript_ReleaseObjectControl(handle, (uint32_t)lua_tointeger(lua, 2));
	return push_object_command_result(lua, PangeaScript_GetLastStatus(), PangeaScript_GetLastError(), true, handle);
}

static int lua_object_opacity(lua_State* lua)
{
	PangeaScriptObjectHandle handle; float opacity;
	if (read_handle(lua, 1, &handle) && PangeaScript_GetObjectOpacity(handle, &opacity)) lua_pushnumber(lua, opacity);
	else lua_pushnil(lua);
	return 1;
}

static int lua_object_has_control(lua_State* lua)
{
	PangeaScriptObjectHandle handle;
	lua_pushboolean(lua, read_handle(lua, 1, &handle) && lua_isinteger(lua, 2) && lua_tointeger(lua, 2) > 0 &&
		(lua_Unsigned)lua_tointeger(lua, 2) <= UINT32_MAX && PangeaScript_HasObjectControl(handle, (uint32_t)lua_tointeger(lua, 2)));
	return 1;
}

static int lua_object_release_ownership(lua_State* lua)
{
	PangeaScriptObjectHandle handle;
	if (!read_handle(lua, 1, &handle)) return push_object_argument_error(lua, "A script-created object handle is required");
	(void) PangeaScript_ReleaseObjectOwnership(handle);
	return push_object_command_result(lua, PangeaScript_GetLastStatus(), PangeaScript_GetLastError(), true, handle);
}

static int lua_object_animations(lua_State* lua)
{
	PangeaScriptObjectHandle handle; int count = 0;
	const PangeaScriptObjectOps* ops = read_handle(lua, 1, &handle) ? PangeaScript_GetObjectOps(handle) : NULL;
	void* native = NULL;
	if (!ops || !ops->getAnimationCount || !PangeaScript_GetObjectNativeObject(handle, &native) ||
		!ops->getAnimationCount(native, &count) || count < 0 || count > 256) { lua_pushnil(lua); return 1; }
	const PangeaScriptCustomObjectDefinition* definition = PangeaScript_GetObjectDefinition(handle);
	lua_createtable(lua, count, 0);
	for (int i = 0; i < count; i++)
	{
		lua_createtable(lua, 0, 2); lua_pushinteger(lua, i); lua_setfield(lua, -2, "index");
		for (int j = 0; definition && j < definition->animationCount; j++)
			if (definition->animationIndices[j] == i) { lua_pushstring(lua, definition->animationNames[j]); lua_setfield(lua, -2, "name"); break; }
		lua_rawseti(lua, -2, i + 1);
	}
	return 1;
}

static int lua_object_geometry(lua_State* lua)
{
	PangeaScriptObjectHandle handle; PangeaScriptBounds bounds; PangeaScriptVector3 offset;
	if (!read_handle(lua, 1, &handle) || !PangeaScript_GetObjectGeometry(handle, &bounds, &offset)) { lua_pushnil(lua); return 1; }
	lua_createtable(lua, 0, 3);
	push_vector(lua, bounds.min.x, bounds.min.y, bounds.min.z); lua_setfield(lua, -2, "min");
	push_vector(lua, bounds.max.x, bounds.max.y, bounds.max.z); lua_setfield(lua, -2, "max");
	push_vector(lua, offset.x, offset.y, offset.z); lua_setfield(lua, -2, "groundOffset");
	return 1;
}

static int lua_object_life_state(lua_State* lua)
{
	PangeaScriptObjectHandle handle;
	if (!read_handle(lua, 1, &handle)) { lua_pushnil(lua); return 1; }
	lua_pushstring(lua, PangeaScript_GetObjectLifeState(handle));
	return 1;
}

static int lua_object_capabilities(lua_State* lua)
{
	PangeaScriptObjectHandle handle;
	const PangeaScriptObjectOps* ops = read_handle(lua, 1, &handle) ? PangeaScript_GetObjectOps(handle) : NULL;
	if (!ops) { lua_pushnil(lua); return 1; }
	lua_createtable(lua, 0, 7);
	float opacity;
	lua_pushboolean(lua, ops->setOpacity && PangeaScript_GetObjectOpacity(handle, &opacity)); lua_setfield(lua, -2, "opacity");
	PangeaScriptBounds bounds; PangeaScriptVector3 offset; int animation;
	lua_pushboolean(lua, PangeaScript_GetObjectGeometry(handle, &bounds, &offset)); lua_setfield(lua, -2, "geometry");
	lua_pushboolean(lua, ops->setPosition != NULL); lua_setfield(lua, -2, "position");
	lua_pushboolean(lua, ops->getHealth != NULL); lua_setfield(lua, -2, "health");
	lua_pushboolean(lua, ops->setAnimation && PangeaScript_GetObjectAnimation(handle, &animation)); lua_setfield(lua, -2, "animation");
	const PangeaScriptCustomObjectDefinition* definition = PangeaScript_GetObjectDefinition(handle);
	lua_pushboolean(lua, ops->setAnimationNamed && definition && definition->animationCount > 0 && PangeaScript_GetObjectAnimation(handle, &animation)); lua_setfield(lua, -2, "namedAnimation");
	lua_pushboolean(lua, ops->deleteObject != NULL); lua_setfield(lua, -2, "deletion");
	return 1;
}

static void install_object_services(lua_State* lua)
{
	lua_getfield(lua, -1, "object"); set_function(lua, "acquireControl", lua_object_acquire_control); set_function(lua, "releaseControl", lua_object_release_control); set_function(lua, "hasControl", lua_object_has_control); set_function(lua, "releaseOwnership", lua_object_release_ownership); set_function(lua, "animations", lua_object_animations); set_function(lua, "opacity", lua_object_opacity); set_function(lua, "geometry", lua_object_geometry); set_function(lua, "lifeState", lua_object_life_state); set_function(lua, "capabilities", lua_object_capabilities); lua_setfield(lua, -2, "object");
	lua_getfield(lua, -1, "spawn"); set_function(lua, "scriptedResult", lua_spawn_scripted_result); lua_setfield(lua, -2, "spawn");
}
