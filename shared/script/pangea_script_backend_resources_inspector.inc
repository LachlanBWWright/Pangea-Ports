static bool resource_owner_matches(bool hasOwner, PangeaScriptObjectHandle owner, PangeaScriptObjectHandle selected)
{
	return selected.id == 0 ? !hasOwner : hasOwner && owner.id == selected.id && owner.generation == selected.generation;
}

static void write_resource_location(PangeaInspectorJSON* json, lua_State* lua, int reference, bool task)
{
	lua_Debug info;
	const char* source = "";
	const char* callback = "";
	int line = 0;
	int top = lua_gettop(lua);
	bool found = false;
	if (task)
	{
		for (int depth = 0; depth < 64 && lua_getstack(lua, depth, &info); depth++)
		{
			if (!lua_getinfo(lua, "Sln", &info) || !strcmp(info.what, "C")) continue;
			found = true;
			break;
		}
	}
	else if (lua_checkstack(lua, 1))
	{
		lua_rawgeti(lua, LUA_REGISTRYINDEX, reference);
		if (lua_isfunction(lua, -1)) found = lua_getinfo(lua, ">Sn", &info) != 0;
	}
	if (found)
	{
		source = info.source ? info.source : "";
		if (source[0] == '@' || source[0] == '=') source++;
		callback = info.name ? info.name : "";
		line = task ? info.currentline : info.linedefined;
	}
	char sourceText[129], callbackText[65];
	snprintf(sourceText, sizeof(sourceText), "%s", source);
	snprintf(callbackText, sizeof(callbackText), "%s", callback);
	lua_settop(lua, top);
	InspectorJSON_Append(json, ",\"source\":");
	InspectorJSON_String(json, sourceText);
	InspectorJSON_Append(json, ",\"callback\":");
	InspectorJSON_String(json, callbackText);
	InspectorJSON_Append(json, ",\"line\":%d", line > 0 ? line : 0);
}

void PangeaScriptBackend_WriteObjectResources(PangeaScriptBackend* backend, PangeaScriptObjectHandle handle, PangeaInspectorJSON* json)
{
	float now = backend ? backend->currentLevelTimeSeconds : 0;
	InspectorJSON_Append(json, "{\"timeSeconds\":%.9g,\"timers\":{\"entries\":[", now);
	int count = 0;
	if (backend) for (int i = 0; i < PANGEA_SCRIPT_TIMER_CAPACITY; i++)
	{
		const PangeaScriptTimer* timer = &backend->timers.entries[i];
		if (!timer->active || !resource_owner_matches(timer->hasOwner, timer->owner, handle)) continue;
		InspectorJSON_Append(json, "%s{\"id\":%d,\"dueTimeSeconds\":%.9g,\"repeating\":%s,\"intervalSeconds\":%.9g",
			count++ ? "," : "", timer->id, timer->dueTimeSeconds, timer->repeating ? "true" : "false", timer->intervalSeconds);
		write_resource_location(json, backend->lua, timer->callbackReference, false);
		InspectorJSON_Append(json, "}");
	}
	InspectorJSON_Append(json, "],\"total\":%d,\"truncated\":false},\"tasks\":{\"entries\":[", count);
	count = 0;
	if (backend) for (int i = 0; i < 64; i++)
	{
		if (!backend->tasks[i].active || !resource_owner_matches(backend->tasks[i].hasOwner, backend->tasks[i].owner, handle)) continue;
		const char* status = backend->tasks[i].running ? "running" : backend->tasks[i].dueTimeSeconds > now ? "sleeping" : "ready";
		InspectorJSON_Append(json, "%s{\"id\":%d,\"status\":\"%s\",\"dueTimeSeconds\":%.9g", count++ ? "," : "", backend->tasks[i].id, status, backend->tasks[i].dueTimeSeconds);
		write_resource_location(json, backend->tasks[i].thread, 0, true);
		InspectorJSON_Append(json, "}");
	}
	InspectorJSON_Append(json, "],\"total\":%d,\"truncated\":false},\"subscriptions\":{\"entries\":[", count);
	count = 0;
	if (backend) for (int i = 0; i < 128; i++)
	{
		const PangeaScriptSubscription* subscription = PangeaScriptEvents_Get(&backend->events, i);
		if (!subscription || !subscription->active || !resource_owner_matches(subscription->hasOwner, subscription->owner, handle)) continue;
		InspectorJSON_Append(json, "%s{\"id\":%d,\"once\":%s,\"event\":", count++ ? "," : "", subscription->id, subscription->once ? "true" : "false");
		InspectorJSON_String(json, subscription->eventName);
		write_resource_location(json, backend->lua, subscription->callbackReference, false);
		InspectorJSON_Append(json, "}");
	}
	InspectorJSON_Append(json, "],\"total\":%d,\"truncated\":false}}", count);
}
