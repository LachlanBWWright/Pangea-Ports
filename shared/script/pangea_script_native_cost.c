#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "pangea_script_native_cost.h"
#include <math.h>
#include <string.h>
#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#elif defined(_WIN32)
#include <windows.h>
#else
#include <time.h>
#endif

typedef struct OperationCost
{
	unsigned int calls, slowCalls;
	double milliseconds, maximum;
	char source[128];
	PangeaScriptObjectHandle object;
} OperationCost;
typedef struct FrameCost
{
	int level;
	unsigned int frame, calls;
	double milliseconds;
	OperationCost operations[PANGEA_NATIVE_OPERATION_COUNT];
} FrameCost;
#define HISTORY_FRAMES 60
#define FRAME_CALLERS 32
#define WINDOW_CALLERS 64
typedef struct CallerCost
{
	char source[128];
	PangeaScriptObjectHandle object;
	unsigned int calls, slowCalls;
	double milliseconds, maximum;
} CallerCost;
typedef struct HistoryFrame
{
	unsigned int frame, calls, slowCalls, callerCount, unattributedCalls;
	double milliseconds, maximum, unattributedMilliseconds;
	bool sourceTruncated;
	CallerCost callers[FRAME_CALLERS];
} HistoryFrame;
static HistoryFrame history[HISTORY_FRAMES];
static unsigned int historyCount, historyHead;
static FrameCost current, previous;
static bool hasFrame;
static double monotonic_milliseconds(void)
{
#ifdef __EMSCRIPTEN__
	return emscripten_get_now();
#elif defined(_WIN32)
	LARGE_INTEGER counter, frequency;
	QueryPerformanceFrequency(&frequency);
	QueryPerformanceCounter(&counter);
	return 1000.0 * (double)counter.QuadPart / (double)frequency.QuadPart;
#else
	struct timespec now = {0};
	clock_gettime(CLOCK_MONOTONIC, &now);
	return now.tv_sec * 1000.0 + now.tv_nsec / 1000000.0;
#endif
}
static PangeaNativeClock clockFunction = monotonic_milliseconds;
void PangeaNativeCosts_SetClock(PangeaNativeClock clock) { clockFunction = clock ? clock : monotonic_milliseconds; }
void PangeaNativeCosts_Reset(void)
{
	current = (FrameCost){0}; previous = (FrameCost){0}; hasFrame = false;
	memset(history, 0, sizeof(history)); historyCount = 0; historyHead = 0;
}
void PangeaNativeCosts_Frame(int level, unsigned int frame)
{
	if (hasFrame && current.level == level && current.frame == frame) return;
	if (hasFrame && (current.level != level || frame < current.frame)) PangeaNativeCosts_Reset();
	if (!hasFrame) historyCount = 0;
	previous = current;
	current = (FrameCost){.level = level, .frame = frame};
	if (hasFrame) historyHead = (historyHead + 1) % HISTORY_FRAMES;
	history[historyHead] = (HistoryFrame){.frame = frame};
	if (historyCount < HISTORY_FRAMES) historyCount++;
	hasFrame = true;
}
PangeaNativeMeasurement PangeaNativeCosts_Begin(PangeaNativeOperation operation, const char* source, PangeaScriptObjectHandle object)
{
	PangeaNativeMeasurement measurement = {.operation = operation, .object = object};
	measurement.sourceTruncated = snprintf(measurement.source, sizeof(measurement.source), "%s", source ? source : "") >= (int)sizeof(measurement.source);
	measurement.start = clockFunction();
	return measurement;
}
static CallerCost* find_caller(CallerCost* callers, unsigned int count, const CallerCost* caller)
{
	for (unsigned int i = 0; i < count; i++)
		if (callers[i].object.id == caller->object.id && callers[i].object.generation == caller->object.generation && !strcmp(callers[i].source, caller->source)) return &callers[i];
	return NULL;
}
static void merge_caller(CallerCost* target, const CallerCost* caller)
{
	target->calls += caller->calls; target->slowCalls += caller->slowCalls;
	target->milliseconds += caller->milliseconds;
	if (caller->maximum > target->maximum) target->maximum = caller->maximum;
}
static void record_history(PangeaNativeMeasurement measurement, double elapsed)
{
	if (!historyCount) { historyCount = 1; history[historyHead].frame = current.frame; }
	HistoryFrame* frame = &history[historyHead];
	frame->calls++; frame->milliseconds += elapsed; frame->slowCalls += elapsed >= 2;
	if (elapsed > frame->maximum) frame->maximum = elapsed;
	frame->sourceTruncated |= measurement.sourceTruncated;
	CallerCost caller = {.object = measurement.object, .calls = 1, .slowCalls = elapsed >= 2, .milliseconds = elapsed, .maximum = elapsed};
	memcpy(caller.source, measurement.source, sizeof(caller.source));
	CallerCost* target = measurement.sourceTruncated ? NULL : find_caller(frame->callers, frame->callerCount, &caller);
	if (!measurement.sourceTruncated && !target && frame->callerCount < FRAME_CALLERS)
	{
		target = &frame->callers[frame->callerCount++];
		*target = caller; return;
	}
	if (target) merge_caller(target, &caller);
	else { frame->unattributedCalls++; frame->unattributedMilliseconds += elapsed; }
}
void PangeaNativeCosts_End(PangeaNativeMeasurement measurement)
{
	if (measurement.operation < 0 || measurement.operation >= PANGEA_NATIVE_OPERATION_COUNT) return;
	double elapsed = clockFunction() - measurement.start;
	if (!isfinite(elapsed) || elapsed < 0) elapsed = 0;
	OperationCost* operation = &current.operations[measurement.operation];
	if (!operation->calls || elapsed > operation->maximum)
	{
		operation->maximum = elapsed;
		operation->object = measurement.object;
		memcpy(operation->source, measurement.source, sizeof(operation->source));
	}
	operation->calls++;
	operation->slowCalls += elapsed >= 2.0;
	operation->milliseconds += elapsed;
	current.calls++; current.milliseconds += elapsed;
	record_history(measurement, elapsed);
}
static void write_frame(PangeaInspectorJSON* json, const FrameCost* frame)
{
	static const char* names[] = {"spawn.native", "spawn.scripted", "world.overlapBox", "world.geometry", "world.sampleTerrain", "world.sampleTile"};
	InspectorJSON_Append(json, "{\"level\":%d,\"frame\":%u,\"calls\":%u,\"milliseconds\":%.9g,\"operations\":[", frame->level, frame->frame, frame->calls, frame->milliseconds);
	bool comma = false;
	for (int i = 0; i < PANGEA_NATIVE_OPERATION_COUNT; i++)
	{
		const OperationCost* operation = &frame->operations[i];
		if (!operation->calls) continue;
		InspectorJSON_Append(json, "%s{\"operation\":\"%s\",\"calls\":%u,\"milliseconds\":%.9g,\"maxMilliseconds\":%.9g,\"slowCalls\":%u,\"source\":", comma ? "," : "", names[i], operation->calls, operation->milliseconds, operation->maximum, operation->slowCalls);
		InspectorJSON_String(json, operation->source);
		InspectorJSON_Append(json, ",\"object\":");
		if (operation->object.id > 0) InspectorJSON_Append(json, "{\"id\":%d,\"generation\":%u}", operation->object.id, operation->object.generation);
		else InspectorJSON_Append(json, "null");
		InspectorJSON_Append(json, "}"); comma = true;
	}
	InspectorJSON_Append(json, "]}");
}
#include "pangea_script_native_cost_history.inc"
void PangeaNativeCosts_Write(PangeaInspectorJSON* json)
{
	InspectorJSON_Append(json, "{\"current\":"); write_frame(json, &current);
	InspectorJSON_Append(json, ",\"previous\":"); write_frame(json, &previous);
	InspectorJSON_Append(json, ",\"window\":"); write_window(json);
	InspectorJSON_Append(json, "}");
}
