typedef struct StateQuery
{
	PangeaScriptObjectHandle handle;
	const char* path;
	int offset, limit;
	PangeaInspectorJSON* json;
} StateQuery;

static int state_hex(char value)
{
	if (value >= '0' && value <= '9') return value - '0';
	if (value >= 'a' && value <= 'f') return value - 'a' + 10;
	if (value >= 'A' && value <= 'F') return value - 'A' + 10;
	return -1;
}

static bool state_push_key(lua_State* lua, const char* start, size_t length)
{
	if (!length) return false;
	if (*start == 's')
	{
		char bytes[256];
		if (length > 513 || length % 2 != 1) return false;
		for (size_t i = 1; i < length; i += 2)
		{
			int high = state_hex(start[i]), low = state_hex(start[i + 1]);
			if (high < 0 || low < 0) return false;
			bytes[(i - 1) / 2] = (char)(high * 16 + low);
		}
		lua_pushlstring(lua, bytes, (length - 1) / 2);
		return true;
	}
	if (*start != 'n' || length < 2 || length > 64) return false;
	char bytes[64];
	memcpy(bytes, start + 1, length - 1);
	bytes[length - 1] = 0;
	char* end;
	double number = strtod(bytes, &end);
	if (*end || !isfinite(number)) return false;
	lua_pushnumber(lua, number);
	return true;
}

static bool state_valid_utf8(const char* bytes, size_t length)
{
	for (size_t i = 0; i < length;)
	{
		unsigned char first = (unsigned char)bytes[i++];
		if (first < 128) continue;
		int extra = first >= 0xc2 && first <= 0xdf ? 1 : first >= 0xe0 && first <= 0xef ? 2 : first >= 0xf0 && first <= 0xf4 ? 3 : -1;
		if (extra < 0 || length - i < (size_t)extra) return false;
		unsigned char second = (unsigned char)bytes[i];
		if ((first == 0xe0 && second < 0xa0) || (first == 0xed && second >= 0xa0) || (first == 0xf0 && second < 0x90) || (first == 0xf4 && second >= 0x90)) return false;
		for (int j = 0; j < extra; j++) if (((unsigned char)bytes[i++] & 0xc0) != 0x80) return false;
	}
	return true;
}

static void state_write_text(PangeaInspectorJSON* json, const char* bytes, size_t length)
{
	bool utf8 = state_valid_utf8(bytes, length);
	InspectorJSON_Append(json, "\"");
	for (size_t i = 0; i < length; i++)
	{
		unsigned char byte = (unsigned char)bytes[i];
		if (byte == '"' || byte == '\\') InspectorJSON_Append(json, "\\%c", byte);
		else if (byte < 32 || (!utf8 && byte >= 128)) InspectorJSON_Append(json, "\\u%04x", byte);
		else InspectorJSON_Append(json, "%c", byte);
	}
	InspectorJSON_Append(json, "\"");
}

static bool state_write_key(lua_State* lua, PangeaInspectorJSON* json)
{
	int type = lua_type(lua, -2);
	if (type == LUA_TNUMBER && isfinite(lua_tonumber(lua, -2)) && (!lua_isinteger(lua, -2) || fabs((double)lua_tonumber(lua, -2)) <= 9007199254740991.0))
	{
		InspectorJSON_Append(json, "%.17g", (double)lua_tonumber(lua, -2));
		return true;
	}
	if (type == LUA_TSTRING)
	{
		size_t length;
		const char* value = lua_tolstring(lua, -2, &length);
		state_write_text(json, value, length > 256 ? 256 : length);
		return length <= 256 && state_valid_utf8(value, length);
	}
	InspectorJSON_Append(json, "null");
	return false;
}

static int inspect_state_query(lua_State* lua)
{
	StateQuery* query = lua_touserdata(lua, 1);
	PangeaInspectorJSON* json = query->json;
	const void* ancestors[17];
	int depth = 0;
	char key[48];
	snprintf(key, sizeof(key), "%d:%u", query->handle.id, query->handle.generation);
	lua_getfield(lua, LUA_REGISTRYINDEX, "PangeaObjectStates");
	if (!lua_istable(lua, -1)) goto unavailable;
	lua_pushstring(lua, key);
	lua_rawget(lua, -2);
	if (!lua_istable(lua, -1)) goto unavailable;
	ancestors[0] = lua_topointer(lua, -1);
	for (const char* at = query->path; *at;)
	{
		const char* end = strchr(at, '/');
		size_t length = end ? (size_t)(end - at) : strlen(at);
		if (depth == 16 || !state_push_key(lua, at, length)) goto unavailable;
		lua_rawget(lua, -2);
		if (!lua_istable(lua, -1)) goto unavailable;
		ancestors[++depth] = lua_topointer(lua, -1);
		at += length;
		if (*at == '/') { at++; if (!*at) goto unavailable; }
	}
	InspectorJSON_Append(json, "{\"entries\":[");
	int total = 0, count = 0;
	lua_pushnil(lua);
	while (lua_next(lua, -2))
	{
		if (total++ < query->offset || count == query->limit) { lua_pop(lua, 1); continue; }
		InspectorJSON_Append(json, "%s{\"key\":", count++ ? "," : "");
		bool supported = state_write_key(lua, json), cycle = false;
		int type = lua_type(lua, -1);
		if (type == LUA_TTABLE)
			for (int i = 0; i <= depth; i++) if (ancestors[i] == lua_topointer(lua, -1)) cycle = true;
		InspectorJSON_Append(json, ",\"type\":");
		InspectorJSON_String(json, lua_typename(lua, type));
		InspectorJSON_Append(json, ",\"value\":");
		bool truncated = false;
		if (type == LUA_TSTRING)
		{
			size_t length;
			const char* value = lua_tolstring(lua, -1, &length);
			truncated = length > 256;
			state_write_text(json, value, truncated ? 256 : length);
		}
		else if (type == LUA_TBOOLEAN) InspectorJSON_String(json, lua_toboolean(lua, -1) ? "true" : "false");
		else if (type == LUA_TNUMBER)
		{
			char number[64];
			snprintf(number, sizeof(number), "%.17g", (double)lua_tonumber(lua, -1));
			InspectorJSON_String(json, number);
		}
		else InspectorJSON_String(json, lua_typename(lua, type));
		InspectorJSON_Append(json, ",\"expandable\":%s,\"cycle\":%s,\"truncated\":%s}",
			type == LUA_TTABLE && supported && !cycle && depth < 16 ? "true" : "false", cycle ? "true" : "false", truncated || !supported || (type == LUA_TTABLE && depth == 16) ? "true" : "false");
		lua_pop(lua, 1);
	}
	InspectorJSON_Append(json, "],\"offset\":%d,\"total\":%d,\"truncated\":%s,\"nextOffset\":", query->offset, total, query->offset + count < total ? "true" : "false");
	if (query->offset + count < total) InspectorJSON_Append(json, "%d", query->offset + count);
	else InspectorJSON_Append(json, "null");
	InspectorJSON_Append(json, ",\"error\":null}");
	return 0;
unavailable:
	InspectorJSON_Append(json, "{\"entries\":[],\"offset\":0,\"total\":0,\"truncated\":false,\"nextOffset\":null,\"error\":\"state path unavailable or invalid\"}");
	return 0;
}

void PangeaScriptBackend_WriteStateQuery(PangeaScriptBackend* backend, PangeaScriptObjectHandle handle, const char* path, int offset, int limit, PangeaInspectorJSON* json)
{
	if (!backend || !lua_checkstack(backend->lua, 32))
	{
		InspectorJSON_Append(json, "{\"entries\":[],\"offset\":0,\"total\":0,\"truncated\":false,\"nextOffset\":null,\"error\":\"Lua state unavailable\"}");
		return;
	}
	lua_State* lua = backend->lua;
	int top = lua_gettop(lua);
	StateQuery query = {handle, path, offset, limit, json};
	lua_pushcfunction(lua, inspect_state_query);
	lua_pushlightuserdata(lua, &query);
	if (lua_pcall(lua, 1, 0, 0) != LUA_OK)
	{
		json->length = 0;
		json->overflow = false;
		InspectorJSON_Append(json, "{\"entries\":[],\"offset\":0,\"total\":0,\"truncated\":false,\"nextOffset\":null,\"error\":\"Lua state inspection failed\"}");
	}
	lua_settop(lua, top);
}
