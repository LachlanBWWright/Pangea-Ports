typedef struct DiagnosticScope
{
	ScriptDiagnosticLocation location;
	bool active;
	int usageIndex;
	unsigned int failureSerial;
} DiagnosticScope;

static DiagnosticScope begin_diagnostic_scope(PangeaScriptBackend* backend, lua_State* lua, int functionIndex, const char* callback)
{
	DiagnosticScope previous = {backend->activeLocation, backend->hasActiveLocation, backend->activeUsageIndex, backend->activeFailureSerial};
	backend->activeFailureSerial = backend->failureSerial;
	ScriptDiagnosticLocation location = {0};
	snprintf(location.callback, sizeof(location.callback), "%s", callback && callback[0] ? callback : "module");
	location.hasObject = backend->hasCurrentObject;
	location.object = backend->currentObject;
	lua_Debug info = {0};
	if (lua_isfunction(lua, functionIndex))
	{
		lua_pushvalue(lua, functionIndex);
		if (lua_getinfo(lua, ">S", &info))
		{
			snprintf(location.source, sizeof(location.source), "%s", info.source ? info.source : "");
			location.line = info.linedefined > 0 ? info.linedefined : 0;
		}
	}
	else if (lua_getstack(lua, 0, &info) && lua_getinfo(lua, "S", &info))
	{
		snprintf(location.source, sizeof(location.source), "%s", info.source ? info.source : "");
		location.line = info.linedefined > 0 ? info.linedefined : 0;
	}
	backend->activeLocation = location;
	backend->hasActiveLocation = true;
	backend->activeUsageIndex = -1;
	ScriptFrameDiagnostics* frame = &backend->frameDiagnostics;
	for (int i = 0; i < frame->count; i++)
	{
		ScriptDiagnosticLocation* entry = &frame->entries[i].location;
		if (strcmp(entry->callback, location.callback) || strcmp(entry->source, location.source) ||
			entry->line != location.line || entry->hasObject != location.hasObject ||
			(location.hasObject && (entry->object.id != location.object.id || entry->object.generation != location.object.generation))) continue;
		backend->activeUsageIndex = i;
		return previous;
	}
	if (frame->count == PANGEA_LUA_DIAGNOSTIC_ENTRIES) frame->truncated = true;
	else
	{
		backend->activeUsageIndex = frame->count++;
		frame->entries[backend->activeUsageIndex].location = location;
	}
	return previous;
}

static void end_diagnostic_scope(PangeaScriptBackend* backend, DiagnosticScope previous)
{
	backend->activeLocation = previous.location;
	backend->hasActiveLocation = previous.active;
	backend->activeUsageIndex = previous.usageIndex;
	backend->activeFailureSerial = previous.failureSerial;
}

static void record_instruction_usage(PangeaScriptBackend* backend, unsigned int instructions)
{
	if (!backend->hasFrameBudget) return;
	backend->frameDiagnostics.instructions += instructions;
	if (backend->hasActiveLocation && backend->activeUsageIndex >= 0)
		backend->frameDiagnostics.entries[backend->activeUsageIndex].instructions += instructions;
	else backend->frameDiagnostics.unattributedInstructions += instructions;
}

static void record_diagnostic_failure(PangeaScriptBackend* backend, const char* kind, const char* message)
{
	backend->failureSerial++;
	backend->failureLocation = backend->activeLocation;
	snprintf(backend->failureKind, sizeof(backend->failureKind), "%s", kind);
	snprintf(backend->failureMessage, sizeof(backend->failureMessage), "%s", message ? message : "Lua error");
}

void PangeaScriptBackend_RecordCommandFailure(PangeaScriptBackend* backend, const char* command, PangeaScriptStatus status, const char* message)
{
	if (!backend || status == PANGEA_SCRIPT_OK) return;
	backend->rejectionCount++;
	backend->rejectionLocation=backend->activeLocation;
	snprintf(backend->rejectionMessage, sizeof(backend->rejectionMessage), "%s: %s", command ? command : "command", message && message[0] ? message : "operation rejected");
	if (!backend->hasActiveLocation)
		snprintf(backend->rejectionLocation.callback, sizeof(backend->rejectionLocation.callback), "%s", command ? command : "command");
}
