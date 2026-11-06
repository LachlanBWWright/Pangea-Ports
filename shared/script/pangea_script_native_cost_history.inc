static void write_window(PangeaInspectorJSON* json)
{
	CallerCost callers[WINDOW_CALLERS] = {0};
	unsigned int callerCount = 0, calls = 0, slowCalls = 0, unattributedCalls = 0;
	double milliseconds = 0, maximum = 0, unattributedMilliseconds = 0;
	bool sourceTruncated = false;
	InspectorJSON_Append(json, "{\"capacity\":%d,\"frames\":%u,\"level\":%d,\"history\":[", HISTORY_FRAMES, historyCount, current.level);
	for (unsigned int i = 0; i < historyCount; i++)
	{
		const HistoryFrame* frame = &history[(historyHead + HISTORY_FRAMES + 1 - historyCount + i) % HISTORY_FRAMES];
		calls += frame->calls; slowCalls += frame->slowCalls; milliseconds += frame->milliseconds;
		if (frame->maximum > maximum) maximum = frame->maximum;
		unattributedCalls += frame->unattributedCalls; unattributedMilliseconds += frame->unattributedMilliseconds;
		sourceTruncated |= frame->sourceTruncated;
		InspectorJSON_Append(json, "%s{\"frame\":%u,\"calls\":%u,\"milliseconds\":%.9g,\"maxMilliseconds\":%.9g,\"slowCalls\":%u}", i ? "," : "", frame->frame, frame->calls, frame->milliseconds, frame->maximum, frame->slowCalls);
		for (unsigned int j = 0; j < frame->callerCount; j++)
		{
			const CallerCost* caller = &frame->callers[j];
			CallerCost* target = find_caller(callers, callerCount, caller);
			if (target) merge_caller(target, caller);
			else if (callerCount < WINDOW_CALLERS) callers[callerCount++] = *caller;
			else { unattributedCalls += caller->calls; unattributedMilliseconds += caller->milliseconds; }
		}
	}
	InspectorJSON_Append(json, "],\"calls\":%u,\"milliseconds\":%.9g,\"maxMilliseconds\":%.9g,\"slowCalls\":%u,\"truncated\":%s,\"sourceTruncated\":%s,\"unattributedCalls\":%u,\"unattributedMilliseconds\":%.9g,\"entries\":[", calls, milliseconds, maximum, slowCalls, unattributedCalls ? "true" : "false", sourceTruncated ? "true" : "false", unattributedCalls, unattributedMilliseconds);
	for (unsigned int i = 0; i < callerCount; i++)
	{
		const CallerCost* caller = &callers[i];
		InspectorJSON_Append(json, "%s{\"source\":", i ? "," : "");
		InspectorJSON_String(json, caller->source);
		InspectorJSON_Append(json, ",\"object\":");
		if (caller->object.id > 0) InspectorJSON_Append(json, "{\"id\":%d,\"generation\":%u}", caller->object.id, caller->object.generation);
		else InspectorJSON_Append(json, "null");
		InspectorJSON_Append(json, ",\"calls\":%u,\"milliseconds\":%.9g,\"maxMilliseconds\":%.9g,\"slowCalls\":%u}", caller->calls, caller->milliseconds, caller->maximum, caller->slowCalls);
	}
	InspectorJSON_Append(json, "]}");
}
