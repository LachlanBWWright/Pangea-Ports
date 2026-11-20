#include "pangea_script_backend_state_inspector.inc"
#include "pangea_script_backend_resources_inspector.inc"

static void write_diagnostic_location(PangeaInspectorJSON* json, const ScriptDiagnosticLocation* location)
{
	InspectorJSON_Append(json, "\"callback\":");
	InspectorJSON_String(json, location->callback);
	InspectorJSON_Append(json, ",\"source\":");
	InspectorJSON_String(json, location->source);
	InspectorJSON_Append(json, ",\"line\":%d,\"object\":", location->line);
	if (location->hasObject) InspectorJSON_Append(json, "{\"id\":%d,\"generation\":%u}", location->object.id, location->object.generation);
	else InspectorJSON_Append(json, "null");
}

static void write_diagnostic_frame(PangeaInspectorJSON* json, const ScriptFrameDiagnostics* frame,int limit)
{
	InspectorJSON_Append(json, "{\"level\":%d,\"frame\":%u,\"instructions\":%u,\"limit\":%d,\"unattributedInstructions\":%u,\"truncated\":%s,\"entries\":[",
		frame->level, frame->frame, frame->instructions, limit, frame->unattributedInstructions, frame->truncated ? "true" : "false");
	for (int i = 0; i < frame->count; i++)
	{
		InspectorJSON_Append(json, "%s{", i ? "," : "");
		write_diagnostic_location(json, &frame->entries[i].location);
		InspectorJSON_Append(json, ",\"instructions\":%u}", frame->entries[i].instructions);
	}
	InspectorJSON_Append(json, "]}");
}

void PangeaScriptBackend_WriteInspector(PangeaScriptBackend* backend, PangeaInspectorJSON* json)
{
	int timers = 0, tasks = 0, subscriptions = 0;
	if (backend)
	{
		timers = PangeaScriptTimers_Count(&backend->timers);
		for (int i = 0; i < 64; i++) if (backend->tasks[i].active) tasks++;
		subscriptions = PangeaScriptEvents_Count(&backend->events);
	}
	InspectorJSON_Append(json, "{\"memoryUsedBytes\":%zu,\"memoryLimitBytes\":%d,\"timers\":%d,\"timerLimit\":128,\"tasks\":%d,\"taskLimit\":64,\"subscriptions\":%d,\"subscriptionLimit\":128,\"frame\":%u,\"loadBudget\":%d,\"eventBudget\":%d,\"frameBudget\":%d",
		backend ? backend->allocatedBytes : 0, backend ? (int)backend->limits.memoryBytes : PANGEA_LUA_MEMORY_LIMIT, timers, tasks, subscriptions,
		backend ? backend->currentFrameNum : 0, instruction_limit(backend,PANGEA_LUA_LOAD_BUDGET), instruction_limit(backend,PANGEA_LUA_EVENT_BUDGET), instruction_limit(backend,PANGEA_LUA_FRAME_BUDGET));
	if (backend)
	{
		InspectorJSON_Append(json, ",\"levelState\":");
		PangeaScriptBackend_WriteInspectorState(backend, (PangeaScriptObjectHandle){0}, json);
		InspectorJSON_Append(json, ",\"levelResources\":");
		PangeaScriptBackend_WriteObjectResources(backend, (PangeaScriptObjectHandle){0}, json);
		InspectorJSON_Append(json, ",\"diagnostics\":{\"lastFailure\":{");
		write_diagnostic_location(json, &backend->failureLocation);
		InspectorJSON_Append(json, ",\"kind\":");
		InspectorJSON_String(json, backend->failureKind[0] ? backend->failureKind : "none");
		InspectorJSON_Append(json, ",\"message\":");
		InspectorJSON_String(json, backend->failureMessage);
		InspectorJSON_Append(json, "},\"commandRejections\":{\"count\":%u,\"last\":{",backend->rejectionCount);
		write_diagnostic_location(json,&backend->rejectionLocation);
		InspectorJSON_Append(json, ",\"message\":");
		InspectorJSON_String(json,backend->rejectionMessage);
		InspectorJSON_Append(json, "}},\"frame\":");
		write_diagnostic_frame(json, &backend->frameDiagnostics,backend->limits.aggregateFrameInstructions);
		InspectorJSON_Append(json, ",\"previousFrame\":");
		if (backend->hasPreviousFrameDiagnostics) write_diagnostic_frame(json, &backend->previousFrameDiagnostics,backend->limits.aggregateFrameInstructions);
		else InspectorJSON_Append(json, "null");
		InspectorJSON_Append(json, "}");
	}
	InspectorJSON_Append(json, "}");
}

typedef struct InspectorStateRequest
{
	PangeaScriptObjectHandle handle;
	PangeaInspectorJSON* json;
} InspectorStateRequest;

static int write_inspector_state(lua_State* lua)
{
	InspectorStateRequest* request = lua_touserdata(lua, 1);
	char key[48];
	snprintf(key, sizeof(key), "%d:%u", request->handle.id, request->handle.generation);
	lua_getfield(lua, LUA_REGISTRYINDEX, "PangeaObjectStates");
	if (!lua_istable(lua, -1)) return 0;
	lua_getfield(lua, -1, key);
	if (!lua_istable(lua, -1)) return 0;
	int count = 0;
	lua_pushnil(lua);
	while (lua_next(lua, -2) != 0)
	{
		if (lua_type(lua, -2) != LUA_TSTRING) { lua_pop(lua, 1); continue; }
		if (count == 32) { lua_pop(lua, 2); break; }
		char name[97], value[257];
		snprintf(name, sizeof(name), "%s", lua_tostring(lua, -2));
		int type = lua_type(lua, -1);
		if (type == LUA_TSTRING) snprintf(value, sizeof(value), "%s", lua_tostring(lua, -1));
		else if (type == LUA_TBOOLEAN) snprintf(value, sizeof(value), "%s", lua_toboolean(lua, -1) ? "true" : "false");
		else if (type == LUA_TNUMBER) snprintf(value, sizeof(value), "%.17g", (double)lua_tonumber(lua, -1));
		else snprintf(value, sizeof(value), "[%s]", lua_typename(lua, type));
		InspectorJSON_Append(request->json, "%s", count++ ? "," : "");
		InspectorJSON_String(request->json, name);
		InspectorJSON_Append(request->json, ":");
		InspectorJSON_String(request->json, value);
		lua_pop(lua, 1);
	}
	return 0;
}

void PangeaScriptBackend_WriteInspectorState(PangeaScriptBackend* backend, PangeaScriptObjectHandle handle, PangeaInspectorJSON* json)
{
	static char state[73728];
	PangeaInspectorJSON fields = {state, sizeof(state), 0, false};
	InspectorJSON_Append(&fields, "{");
	if (backend && lua_checkstack(backend->lua, 8))
	{
		lua_State* lua = backend->lua;
		int top = lua_gettop(lua);
		InspectorStateRequest request = {handle, &fields};
		lua_pushcfunction(lua, write_inspector_state);
		lua_pushlightuserdata(lua, &request);
		if (lua_pcall(lua, 1, 0, 0) != LUA_OK) { fields.length = 1; fields.overflow = false; }
		lua_settop(lua, top);
	}
	InspectorJSON_Append(&fields, "}");
	InspectorJSON_Append(json, "%s", fields.overflow ? "{}" : state);
}
