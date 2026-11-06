#include "pangea_script_trace.h"

#include <assert.h>
#include <string.h>

static void command_overflow_keeps_hashing(void)
{
	PangeaScript_ResetCommandTrace();
	PangeaScriptCommandTrace trace;
	PangeaScriptCommandTraceEntry entry;
	PangeaScriptObjectHandle target = {7, 3};
	for (uint32_t index = 0; index < PANGEA_SCRIPT_COMMAND_TRACE_CAPACITY; index++)
		PangeaScriptTrace_RecordCommand("move", "frame", target, PANGEA_SCRIPT_OK);
	PangeaScript_GetCommandTrace(&trace);
	uint32_t boundedHash = trace.hash;
	assert(!trace.overflow);
	assert(trace.entryCount == PANGEA_SCRIPT_COMMAND_TRACE_CAPACITY);
	PangeaScriptTrace_RecordCommand("move", "frame", target, PANGEA_SCRIPT_BAD_ARGUMENT);
	PangeaScript_GetCommandTrace(&trace);
	assert(trace.overflow && trace.hash != boundedHash);
	assert(trace.commandCount == PANGEA_SCRIPT_COMMAND_TRACE_CAPACITY + 1);
	assert(trace.entryCount == PANGEA_SCRIPT_COMMAND_TRACE_CAPACITY);
	assert(!PangeaScript_GetCommandTraceEntry(-1, &entry));
	assert(!PangeaScript_GetCommandTraceEntry(PANGEA_SCRIPT_COMMAND_TRACE_CAPACITY, &entry));
	assert(PangeaScript_GetCommandTraceEntry(0, &entry));
	assert(entry.target.id == 7 && entry.target.generation == 3 && entry.order == 0);
	PangeaScript_ResetCommandTrace();
	PangeaScript_GetCommandTrace(&trace);
	assert(trace.hash == 0x811c9dc5u && trace.commandCount == 0 && !trace.overflow);
	assert(!PangeaScript_GetCommandTraceEntry(0, &entry));
}

static void normalization_preserves_identity_relationships(void)
{
	PangeaScriptTrace_ResetLifecycle();
	PangeaScriptTrace_RecordLifecycle("spawn", "constructor", (PangeaScriptObjectHandle){8, 1}, PANGEA_SCRIPT_OK);
	PangeaScriptTrace_RecordLifecycle("destroy", "callback", (PangeaScriptObjectHandle){8, 1}, PANGEA_SCRIPT_OK);
	PangeaScriptLifecycleTrace trace;
	PangeaScriptLifecycleTraceEntry entries[2];
	PangeaScriptLifecycleTraceComparison comparison;
	PangeaScript_GetLifecycleTrace(&trace);
	assert(PangeaScript_GetLifecycleTraceEntry(0, &entries[0]));
	assert(PangeaScript_GetLifecycleTraceEntry(1, &entries[1]));
	entries[0].target = entries[1].target = (PangeaScriptObjectHandle){55, 9};
	assert(PangeaScriptTrace_CompareLifecycle(&trace, entries, 2, true, &comparison) == PANGEA_SCRIPT_OK);
	assert(comparison.matches);
	assert(PangeaScriptTrace_CompareLifecycle(&trace, entries, 2, false, &comparison) == PANGEA_SCRIPT_OK);
	assert(!comparison.matches && comparison.firstMismatchIndex == 0);
	entries[1].target.generation++;
	assert(PangeaScriptTrace_CompareLifecycle(&trace, entries, 2, true, &comparison) == PANGEA_SCRIPT_OK);
	assert(!comparison.matches && comparison.firstMismatchIndex == 1);
	assert(strcmp(comparison.expectedEventId, "destroy") == 0);
	assert(PangeaScriptTrace_CompareLifecycle(&trace, NULL, 2, true, &comparison) == PANGEA_SCRIPT_BAD_ARGUMENT);
	PangeaScriptTrace_ResetLifecycle();
	assert(!PangeaScript_GetLifecycleTraceEntry(0, &entries[0]));
}

int main(void)
{
	command_overflow_keeps_hashing();
	normalization_preserves_identity_relationships();
	return 0;
}
