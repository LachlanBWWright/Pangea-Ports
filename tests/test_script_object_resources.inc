static int owned_resource_count(const char* json, const char* category)
{
	const char* section = strstr(json, category);
	assert(section);
	const char* total = strstr(section, "\"total\":");
	assert(total);
	int count = -1;
	assert(sscanf(total, "\"total\":%d", &count) == 1);
	return count;
}

static void test_object_owned_resources(void)
{
	PangeaScriptGameInfo game = {.gameId = "OttoMatic-Android", .gameName = "Owned resources"};
	assert(PangeaScript_Init(&game) == PANGEA_SCRIPT_OK);
	FILE* source = fopen("inspector-resources.lua", "w");
	assert(source && fputs(
		"local once=false return {onFrame=function() if once then return end once=true "
		"pangea.time.after(1000,function() end) pangea.events.on('global',function() end) end,\n"
		"onObjectFrame=function(ctx) if ctx.event~='spawn' or ctx.objectType=='resource.replacement' then return end\n"
		"for i=1,32 do pangea.time.every(100,function() end) end\n"
		"pangea.time.after(200,function() end)\n"
		"pangea.task.start(function() pangea.task.wait(500) end)\n"
		"pangea.task.start(function() pangea.task.wait(0) end)\n"
		"pangea.events.once('single',function() end) pangea.events.on('recurring',function() end)\n"
		"end}", source) >= 0 && fclose(source) == 0);
	PangeaScriptObjectHandle first, second;
	assert(PangeaScript_RegisterScriptedObject("resource.first", 0, 0, 0, &first) == PANGEA_SCRIPT_OK);
	assert(PangeaScript_RegisterScriptedObject("resource.second", 0, 0, 0, &second) == PANGEA_SCRIPT_OK);
	assert(PangeaScript_SetStartupScript("inspector-resources.lua") == PANGEA_SCRIPT_OK);
	PangeaScriptFrameContext frame = {.frameNum = 1, .deltaSeconds = .1f, .levelTimeSeconds = 1};
	assert(PangeaScript_CallFrameHook(&frame) == PANGEA_SCRIPT_OK);
	assert(PangeaScript_CallObjectEvent(first, &frame, "spawn") == PANGEA_SCRIPT_OK);
	PangeaScriptStatus status = PangeaScript_CallObjectEvent(second, &frame, "spawn");
	if (status != PANGEA_SCRIPT_OK) fprintf(stderr, "Owned resource fixture: %s\n", PangeaScript_GetLastError());
	assert(status == PANGEA_SCRIPT_OK);
	int errors = PangeaScript_GetErrorCount();
	const char* json = PangeaScript_GetObjectInspectorJSON(first.id, first.generation);
	assert(owned_resource_count(json, "\"timers\":{") == 33);
	assert(owned_resource_count(json, "\"tasks\":{") == 2);
	assert(owned_resource_count(json, "\"subscriptions\":{") == 2);
	assert(strstr(json, "\"repeating\":true") && strstr(json, "\"repeating\":false"));
	assert(strstr(json, "\"status\":\"sleeping\"") && strstr(json, "\"status\":\"ready\""));
	assert(strstr(json, "\"once\":true") && strstr(json, "\"once\":false"));
	assert(strstr(json, "Data/Scripts/dist/main.lua") && strstr(json, "\"line\":3"));
	assert(!strstr(json, "\"event\":\"global\""));
	assert(!strstr(PangeaScript_GetStatusInspectorJSON(), "\"resources\":"));
	assert(!strstr(PangeaScript_GetObjectInspectorPageJSON(0, 64, 0), "\"resources\":"));
	assert(PangeaScript_SetObjectActive(first, false));
	json = PangeaScript_GetObjectInspectorJSON(first.id, first.generation);
	assert(owned_resource_count(json, "\"timers\":{") == 0);
	assert(owned_resource_count(json, "\"tasks\":{") == 0);
	assert(owned_resource_count(json, "\"subscriptions\":{") == 0);
	assert(owned_resource_count(PangeaScript_GetObjectInspectorJSON(second.id, second.generation), "\"timers\":{") == 33);
	assert(PangeaScript_DeleteObject(first));
	PangeaScriptObjectHandle replacement;
	assert(PangeaScript_RegisterScriptedObject("resource.replacement", 0, 0, 0, &replacement) == PANGEA_SCRIPT_OK);
	assert(first.id == replacement.id && first.generation != replacement.generation);
	assert(strstr(PangeaScript_GetObjectInspectorJSON(first.id, first.generation), "stale object handle"));
	json = PangeaScript_GetObjectInspectorJSON(replacement.id, replacement.generation);
	assert(owned_resource_count(json, "\"timers\":{") == 0);
	assert(owned_resource_count(json, "\"tasks\":{") == 0);
	assert(owned_resource_count(json, "\"subscriptions\":{") == 0);
	assert(PangeaScript_GetErrorCount() == errors);
	PangeaScript_Shutdown();
	assert(remove("inspector-resources.lua") == 0);
}
