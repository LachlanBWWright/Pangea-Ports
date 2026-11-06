#include "pangea_script_trace.h"

#include <stdio.h>
#include <string.h>

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#endif

static PangeaScriptCommandTrace gCommandTrace = {.hash = 0x811c9dc5u};
static PangeaScriptCommandTraceEntry gCommands[PANGEA_SCRIPT_COMMAND_TRACE_CAPACITY];
static PangeaScriptLifecycleTrace gLifecycleTrace;
static PangeaScriptLifecycleTraceEntry gEvents[PANGEA_SCRIPT_LIFECYCLE_TRACE_CAPACITY];

static void hash_byte(unsigned char byte)
{
	gCommandTrace.hash = (gCommandTrace.hash ^ byte) * 0x01000193u;
}

static void hash_u32(uint32_t value)
{
	for (int byte = 0; byte < 4; byte++)
	{
		hash_byte((unsigned char)(value & 0xffu));
		value >>= 8;
	}
}

void PangeaScriptTrace_RecordCommand(const char* id, const char* phase,
	PangeaScriptObjectHandle target, PangeaScriptStatus status)
{
	uint32_t order = gCommandTrace.commandCount;
	if (order == UINT32_MAX)
	{
		gCommandTrace.overflow = true;
		return;
	}
	gCommandTrace.commandCount++;
	if (gCommandTrace.entryCount < PANGEA_SCRIPT_COMMAND_TRACE_CAPACITY)
	{
		PangeaScriptCommandTraceEntry* entry = &gCommands[gCommandTrace.entryCount++];
		snprintf(entry->commandId, sizeof(entry->commandId), "%s", id ? id : "");
		snprintf(entry->applicationPhase, sizeof(entry->applicationPhase), "%s", phase);
		entry->order = order;
		entry->target = target;
		entry->status = status;
	}
	else
		gCommandTrace.overflow = true;
	hash_byte(0x01u);
	if (id)
		for (const unsigned char* cursor = (const unsigned char*)id; *cursor; cursor++)
			hash_byte(*cursor);
	hash_byte(0x00u);
	for (const unsigned char* cursor = (const unsigned char*)phase; *cursor; cursor++)
		hash_byte(*cursor);
	hash_byte(0x00u);
	hash_u32(order);
	hash_u32((uint32_t)target.id);
	hash_u32(target.generation);
	hash_u32((uint32_t)status);
}

void PangeaScriptTrace_RecordLifecycle(const char* id, const char* phase,
	PangeaScriptObjectHandle target, PangeaScriptStatus status)
{
	uint32_t order = gLifecycleTrace.eventCount;
	if (order == UINT32_MAX)
	{
		gLifecycleTrace.overflow = true;
		return;
	}
	gLifecycleTrace.eventCount++;
	if (gLifecycleTrace.entryCount < PANGEA_SCRIPT_LIFECYCLE_TRACE_CAPACITY)
	{
		PangeaScriptLifecycleTraceEntry* entry = &gEvents[gLifecycleTrace.entryCount++];
		snprintf(entry->eventId, sizeof(entry->eventId), "%s", id ? id : "");
		snprintf(entry->applicationPhase, sizeof(entry->applicationPhase), "%s", phase);
		entry->order = order;
		entry->target = target;
		entry->status = status;
	}
	else
		gLifecycleTrace.overflow = true;
}

void PangeaScript_ResetCommandTrace(void)
{
	gCommandTrace = (PangeaScriptCommandTrace){.hash = 0x811c9dc5u};
	memset(gCommands, 0, sizeof(gCommands));
}

void PangeaScriptTrace_ResetLifecycle(void)
{
	gLifecycleTrace = (PangeaScriptLifecycleTrace){0};
	memset(gEvents, 0, sizeof(gEvents));
}

void PangeaScript_GetCommandTrace(PangeaScriptCommandTrace* trace)
{
	if (trace)
		*trace = gCommandTrace;
}

bool PangeaScript_GetCommandTraceEntry(int index, PangeaScriptCommandTraceEntry* entry)
{
	if (!entry || index < 0 || (uint32_t)index >= gCommandTrace.entryCount)
		return false;
	*entry = gCommands[index];
	return true;
}

void PangeaScript_GetLifecycleTrace(PangeaScriptLifecycleTrace* trace)
{
	if (trace)
		*trace = gLifecycleTrace;
}

bool PangeaScript_GetLifecycleTraceEntry(int index, PangeaScriptLifecycleTraceEntry* entry)
{
	if (!entry || index < 0 || (uint32_t)index >= gLifecycleTrace.entryCount)
		return false;
	*entry = gEvents[index];
	return true;
}

#ifdef __EMSCRIPTEN__
EMSCRIPTEN_KEEPALIVE
#endif
const char* PangeaScript_GetStatusLifecycleTraceJSON(void)
{
	static char json[PANGEA_SCRIPT_LIFECYCLE_TRACE_CAPACITY * 256];
	int written = snprintf(json, sizeof(json), "{\"eventCount\":%u,\"entryCount\":%u,\"overflow\":%s,\"entries\":[",
		gLifecycleTrace.eventCount, gLifecycleTrace.entryCount, gLifecycleTrace.overflow ? "true" : "false");
	const char* overflow = "{\"eventCount\":0,\"entryCount\":0,\"overflow\":true,\"entries\":[]}";
	if (written < 0 || (size_t)written >= sizeof(json))
		return overflow;
	size_t offset = (size_t)written;
	for (uint32_t index = 0; index < gLifecycleTrace.entryCount; index++)
	{
		const PangeaScriptLifecycleTraceEntry* entry = &gEvents[index];
		written = snprintf(json + offset, sizeof(json) - offset,
			"%s{\"eventId\":\"%s\",\"applicationPhase\":\"%s\",\"order\":%u,\"targetId\":%d,\"targetGeneration\":%u,\"status\":%d}",
			index == 0 ? "" : ",", entry->eventId, entry->applicationPhase, entry->order,
			entry->target.id, entry->target.generation, entry->status);
		if (written < 0 || (size_t)written >= sizeof(json) - offset)
		{
			json[0] = '\0';
			return overflow;
		}
		offset += (size_t)written;
	}
	(void)snprintf(json + offset, sizeof(json) - offset, "]}");
	return json;
}

static uint32_t normalized_target(PangeaScriptObjectHandle target,
	PangeaScriptObjectHandle* targets, uint32_t* count)
{
	if (target.id <= 0 || target.generation == 0)
		return 0;
	for (uint32_t index = 0; index < *count; index++)
		if (targets[index].id == target.id && targets[index].generation == target.generation)
			return index + 1;
	if (*count >= PANGEA_SCRIPT_LIFECYCLE_TRACE_CAPACITY)
		return UINT32_MAX;
	targets[*count] = target;
	return ++(*count);
}

PangeaScriptStatus PangeaScriptTrace_CompareLifecycle(
	const PangeaScriptLifecycleTrace* expected, const PangeaScriptLifecycleTraceEntry* entries,
	uint32_t count, bool normalized, PangeaScriptLifecycleTraceComparison* comparison)
{
	if (!expected || !comparison || count > PANGEA_SCRIPT_LIFECYCLE_TRACE_CAPACITY ||
		expected->entryCount != count || (count > 0 && !entries))
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	PangeaScriptObjectHandle expectedTargets[PANGEA_SCRIPT_LIFECYCLE_TRACE_CAPACITY];
	PangeaScriptObjectHandle actualTargets[PANGEA_SCRIPT_LIFECYCLE_TRACE_CAPACITY];
	uint32_t expectedCount = 0, actualCount = 0;
	uint32_t shared = count < gLifecycleTrace.entryCount ? count : gLifecycleTrace.entryCount;
	memset(comparison, 0, sizeof(*comparison));
	comparison->matches = expected->eventCount == gLifecycleTrace.eventCount &&
		expected->entryCount == gLifecycleTrace.entryCount && expected->overflow == gLifecycleTrace.overflow;
	comparison->firstMismatchIndex = UINT32_MAX;
	comparison->expectedEventCount = expected->eventCount;
	comparison->actualEventCount = gLifecycleTrace.eventCount;
	for (uint32_t index = 0; index < shared; index++)
	{
		const PangeaScriptLifecycleTraceEntry* wanted = &entries[index];
		const PangeaScriptLifecycleTraceEntry* actual = &gEvents[index];
		bool sameTarget = normalized
			? normalized_target(wanted->target, expectedTargets, &expectedCount) ==
				normalized_target(actual->target, actualTargets, &actualCount)
			: wanted->target.id == actual->target.id && wanted->target.generation == actual->target.generation;
		if (strcmp(wanted->eventId, actual->eventId) == 0 &&
			strcmp(wanted->applicationPhase, actual->applicationPhase) == 0 &&
			(normalized || wanted->order == actual->order) && sameTarget && wanted->status == actual->status)
			continue;
		if (comparison->firstMismatchIndex == UINT32_MAX)
		{
			comparison->firstMismatchIndex = index;
			snprintf(comparison->expectedEventId, sizeof(comparison->expectedEventId), "%s", wanted->eventId);
			snprintf(comparison->actualEventId, sizeof(comparison->actualEventId), "%s", actual->eventId);
			comparison->expectedTarget = wanted->target;
			comparison->actualTarget = actual->target;
			comparison->expectedStatus = wanted->status;
			comparison->actualStatus = actual->status;
		}
		comparison->matches = false;
	}
	if (!comparison->matches && comparison->firstMismatchIndex == UINT32_MAX)
		comparison->firstMismatchIndex = shared;
	return PANGEA_SCRIPT_OK;
}

PangeaScriptStatus PangeaScriptTrace_CompareCommand(
	const PangeaScriptCommandTrace* expected, const PangeaScriptCommandTraceEntry* entries,
	uint32_t count, PangeaScriptCommandTraceComparison* comparison)
{
	if (!expected || !comparison || count > PANGEA_SCRIPT_COMMAND_TRACE_CAPACITY ||
		expected->entryCount != count || (count > 0 && !entries))
		return PANGEA_SCRIPT_BAD_ARGUMENT;
	uint32_t shared = count < gCommandTrace.entryCount ? count : gCommandTrace.entryCount;
	memset(comparison, 0, sizeof(*comparison));
	comparison->matches = expected->commandCount == gCommandTrace.commandCount &&
		expected->hash == gCommandTrace.hash && expected->entryCount == gCommandTrace.entryCount &&
		expected->overflow == gCommandTrace.overflow;
	comparison->firstMismatchIndex = UINT32_MAX;
	comparison->expectedCommandCount = expected->commandCount;
	comparison->actualCommandCount = gCommandTrace.commandCount;
	comparison->expectedHash = expected->hash;
	comparison->actualHash = gCommandTrace.hash;
	for (uint32_t index = 0; index < shared; index++)
	{
		const PangeaScriptCommandTraceEntry* wanted = &entries[index];
		const PangeaScriptCommandTraceEntry* actual = &gCommands[index];
		if (strcmp(wanted->commandId, actual->commandId) == 0 &&
			strcmp(wanted->applicationPhase, actual->applicationPhase) == 0 && wanted->order == actual->order &&
			wanted->target.id == actual->target.id && wanted->target.generation == actual->target.generation &&
			wanted->status == actual->status)
			continue;
		if (comparison->firstMismatchIndex == UINT32_MAX)
		{
			comparison->firstMismatchIndex = index;
			snprintf(comparison->expectedCommandId, sizeof(comparison->expectedCommandId), "%s", wanted->commandId);
			snprintf(comparison->actualCommandId, sizeof(comparison->actualCommandId), "%s", actual->commandId);
			comparison->expectedTarget = wanted->target;
			comparison->actualTarget = actual->target;
			comparison->expectedStatus = wanted->status;
			comparison->actualStatus = actual->status;
		}
		comparison->matches = false;
	}
	if (!comparison->matches && comparison->firstMismatchIndex == UINT32_MAX && count != gCommandTrace.entryCount)
		comparison->firstMismatchIndex = shared;
	return PANGEA_SCRIPT_OK;
}
