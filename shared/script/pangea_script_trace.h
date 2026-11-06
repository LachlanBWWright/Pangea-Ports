#ifndef PANGEA_SCRIPT_TRACE_H
#define PANGEA_SCRIPT_TRACE_H

#include "pangea_script.h"

void PangeaScriptTrace_RecordCommand(const char* id, const char* phase,
	PangeaScriptObjectHandle target, PangeaScriptStatus status);
void PangeaScriptTrace_RecordLifecycle(const char* id, const char* phase,
	PangeaScriptObjectHandle target, PangeaScriptStatus status);
void PangeaScriptTrace_ResetLifecycle(void);
PangeaScriptStatus PangeaScriptTrace_CompareLifecycle(
	const PangeaScriptLifecycleTrace* expected, const PangeaScriptLifecycleTraceEntry* entries,
	uint32_t count, bool normalized, PangeaScriptLifecycleTraceComparison* comparison);
PangeaScriptStatus PangeaScriptTrace_CompareCommand(
	const PangeaScriptCommandTrace* expected, const PangeaScriptCommandTraceEntry* entries,
	uint32_t count, PangeaScriptCommandTraceComparison* comparison);

#endif
