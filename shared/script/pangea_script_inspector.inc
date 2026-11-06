static bool inspector_object_scripted(const RegisteredObject* object)
{
	return object->scriptCreated || object->scriptControlled || (object->definitionId && object->definitionId[0]);
}

static void inspector_write_object(PangeaInspectorJSON* json, int index, bool resources)
{
	RegisteredObject* object = &gRegisteredObjects[index];
	PangeaScriptObjectHandle handle = {index + 1, object->generation};
	InspectorJSON_Append(json, "{\"id\":%d,\"generation\":%u,\"type\":", handle.id, handle.generation);
	InspectorJSON_String(json, object->objectType);
	InspectorJSON_Append(json, ",\"definition\":");
	InspectorJSON_String(json, object->definitionId);
	InspectorJSON_Append(json, ",\"controlled\":%s,\"enabled\":%s,\"owner\":", object->scriptControlled ? "true" : "false", object->enabled ? "true" : "false");
	if (object->hasOwner) InspectorJSON_Append(json, "{\"id\":%d,\"generation\":%u}", object->owner.id, object->owner.generation);
	else InspectorJSON_Append(json, "null");
	PangeaScriptVector3 position;
	if (object->capabilityLevel >= PANGEA_SCRIPT_CAPABILITY_READ_ONLY && PangeaScript_GetObjectPosition(handle, &position) && is_finite_vector(&position))
		InspectorJSON_Append(json, ",\"position\":{\"x\":%.9g,\"y\":%.9g,\"z\":%.9g}", position.x, position.y, position.z);
	else InspectorJSON_Append(json, ",\"position\":null");
	InspectorJSON_Append(json, ",\"state\":");
	PangeaScriptBackend_WriteInspectorState(gBackend, handle, json);
	if (resources)
	{
		InspectorJSON_Append(json, ",\"resources\":");
		PangeaScriptBackend_WriteObjectResources(gBackend, handle, json);
	}
	InspectorJSON_Append(json, "}");
}

static bool inspector_append_object(PangeaInspectorJSON* json, int index, bool comma)
{
	static char objectBytes[131072];
	PangeaInspectorJSON object = {objectBytes, sizeof(objectBytes), 0, false};
	inspector_write_object(&object, index, false);
	if (object.overflow || object.length + 256 >= json->capacity - json->length) return false;
	if (comma) InspectorJSON_Append(json, ",");
	InspectorJSON_Append(json, "%s", objectBytes);
	return !json->overflow;
}

#ifdef __EMSCRIPTEN__
EMSCRIPTEN_KEEPALIVE
#endif
const char* PangeaScript_GetObjectInspectorPageJSON(int offset, int limit, int scriptedOnly)
{
	static char bytes[262144];
	PangeaInspectorJSON json = {bytes, sizeof(bytes), 0, false};
	if (offset < 0 || limit < 1 || limit > 64 || (scriptedOnly != 0 && scriptedOnly != 1))
		return "{\"objects\":[],\"offset\":0,\"nextOffset\":null,\"total\":0,\"truncated\":false,\"error\":\"invalid inspector page\"}";
	int total = 0;
	for (int i = 0; i < PANGEA_SCRIPT_MAX_OBJECTS; i++)
		if (gRegisteredObjects[i].active && (!scriptedOnly || inspector_object_scripted(&gRegisteredObjects[i]))) total++;
	if (offset > total)
		return "{\"objects\":[],\"offset\":0,\"nextOffset\":null,\"total\":0,\"truncated\":false,\"error\":\"inspector offset exceeds object count\"}";
	InspectorJSON_Append(&json, "{\"objects\":[");
	int ordinal = 0, count = 0;
	for (int pass = 0; pass < 2; pass++)
	for (int i = 0; i < PANGEA_SCRIPT_MAX_OBJECTS; i++)
	{
		RegisteredObject* object = &gRegisteredObjects[i];
		if (!object->active || inspector_object_scripted(object) != (pass == 0) || (scriptedOnly && pass == 1)) continue;
		if (ordinal++ < offset) continue;
		if (count == limit || !inspector_append_object(&json, i, count > 0)) goto complete;
		count++;
	}
complete:
	InspectorJSON_Append(&json, "],\"offset\":%d,\"total\":%d,\"truncated\":%s,\"error\":null,\"nextOffset\":", offset, total, offset + count < total ? "true" : "false");
	if (offset + count < total) InspectorJSON_Append(&json, "%d}", offset + count);
	else InspectorJSON_Append(&json, "null}");
	return json.overflow ? "null" : bytes;
}

#ifdef __EMSCRIPTEN__
EMSCRIPTEN_KEEPALIVE
#endif
const char* PangeaScript_GetObjectInspectorJSON(int id, unsigned int generation)
{
	static char bytes[1048576];
	PangeaInspectorJSON json = {bytes, sizeof(bytes), 0, false};
	if (id < 1 || id > PANGEA_SCRIPT_MAX_OBJECTS || !gRegisteredObjects[id - 1].active || gRegisteredObjects[id - 1].generation != generation)
		return "{\"objects\":[],\"error\":\"invalid or stale object handle\"}";
	InspectorJSON_Append(&json, "{\"objects\":[");
	inspector_write_object(&json, id - 1, true);
	InspectorJSON_Append(&json, "],\"error\":null}");
	return json.overflow ? "null" : bytes;
}

#ifdef __EMSCRIPTEN__
EMSCRIPTEN_KEEPALIVE
#endif
const char* PangeaScript_GetStatusInspectorJSON(void)
{
	static char bytes[262144];
	PangeaInspectorJSON json = {bytes, sizeof(bytes), 0, false};
	InspectorJSON_Append(&json, "{\"version\":1,\"enabled\":%s,\"disabled\":%s,\"rulesControlled\":%s,\"errors\":%d,\"budgetOverruns\":%d,\"hooks\":%d,\"lastError\":",
		gInitialized ? "true" : "false", gScriptsDisabled ? "true" : "false",
		PangeaScript_RulesAreScriptControlled() ? "true" : "false", gErrorCount, gBudgetExceededCount, gHooksCalledCount);
	InspectorJSON_String(&json, gLastError[0] ? gLastError : gLastRuntimeError);
	InspectorJSON_Append(&json, ",\"commandRejections\":%d,\"callbackFailures\":%d", gCommandRejectionCount, gCallbackFailureCount);
	InspectorJSON_Append(&json, ",\"runtime\":");
	PangeaScriptBackend_WriteInspector(gBackend, &json);
	InspectorJSON_Append(&json, ",\"nativeCosts\":");
	PangeaNativeCosts_Write(&json);
	InspectorJSON_Append(&json, ",\"registeredObjects\":%d,\"objects\":[", PangeaScript_GetRegisteredObjectCount());
	int count = 0;
	for (int pass = 0; pass < 2; pass++)
	for (int i = 0; i < PANGEA_SCRIPT_MAX_OBJECTS; i++)
	{
		RegisteredObject* object = &gRegisteredObjects[i];
		if (!object->active) continue;
		bool scripted = inspector_object_scripted(object);
		if (scripted != (pass == 0)) continue;
		if (count == 64 || !inspector_append_object(&json, i, count > 0)) break;
		count++;
	}
	InspectorJSON_Append(&json, "],\"truncated\":%s}", count < PangeaScript_GetRegisteredObjectCount() ? "true" : "false");
	return json.overflow ? "null" : bytes;
}

#ifdef __EMSCRIPTEN__
EMSCRIPTEN_KEEPALIVE
#endif
const char* PangeaScript_GetObjectStateInspectorJSON(int id, unsigned int generation, const char* path, int offset, int limit)
{
	static char bytes[262144];
	const char* error = NULL;
	if (id < 1 || id > PANGEA_SCRIPT_MAX_OBJECTS || !gRegisteredObjects[id - 1].active || gRegisteredObjects[id - 1].generation != generation)
		error = "invalid or stale object handle";
	else if (!path || strlen(path) > 8448 || offset < 0 || limit < 1 || limit > 64) error = "invalid state query";
	PangeaInspectorJSON json = {bytes, sizeof(bytes), 0, false};
	if (error)
	{
		InspectorJSON_Append(&json, "{\"entries\":[],\"offset\":0,\"total\":0,\"truncated\":false,\"nextOffset\":null,\"error\":");
		InspectorJSON_String(&json, error);
		InspectorJSON_Append(&json, "}");
	}
	else PangeaScriptBackend_WriteStateQuery(gBackend, (PangeaScriptObjectHandle){id, generation}, path, offset, limit, &json);
	return json.overflow ? "{\"entries\":[],\"offset\":0,\"total\":0,\"truncated\":true,\"nextOffset\":null,\"error\":\"state response too large\"}" : bytes;
}

static void emit_native_inspector(const PangeaScriptFrameContext* context)
{
#ifndef __EMSCRIPTEN__
	const char* enabled = getenv("PANGEA_SCRIPT_INSPECTOR");
	const char* requestPath = getenv("PANGEA_SCRIPT_INSPECTOR_REQUEST");
	if (enabled && !strcmp(enabled, "1") && requestPath && requestPath[0])
	{
		FILE* request = fopen(requestPath, "r");
		if (request)
		{
			unsigned int sequence = 0, generation = 0;
			int offset = 0, scriptedOnly = 0, id = 0;
			int fields = fscanf(request, "%u %d %d %d %u", &sequence, &offset, &scriptedOnly, &id, &generation);
			char operation[16] = "", path[8449] = "";
			int stateLimit = 0;
			int extension = fscanf(request, "%15s %d %8448s", operation, &stateLimit, path);
			fclose(request);
			remove(requestPath);
			if (fields == 5)
			{
				if (extension == 3 && !strcmp(operation, "state"))
				{
					const char* page = PangeaScript_GetObjectStateInspectorJSON(id, generation, !strcmp(path, "-") ? "" : path, offset, stateLimit);
					printf("\n[PangeaInspectorState] {\"sequence\":%u,\"page\":%s}\n", sequence, page);
					fflush(stdout);
					return;
				}
				const char* page = id ? PangeaScript_GetObjectInspectorJSON(id, generation) : PangeaScript_GetObjectInspectorPageJSON(offset, 64, scriptedOnly);
				printf("\n[PangeaInspectorPage] {\"sequence\":%u,\"page\":%s}\n", sequence, page);
				fflush(stdout);
			}
		}
	}
	if (context && context->frameNum % 30 == 0 && enabled && !strcmp(enabled, "1"))
	{
		printf("\n[PangeaInspector] %s\n", PangeaScript_GetStatusInspectorJSON());
		fflush(stdout);
	}
#else
	(void)context;
#endif
}
