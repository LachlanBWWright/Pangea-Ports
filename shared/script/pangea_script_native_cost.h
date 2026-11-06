#pragma once
#include "pangea_script.h"
#include "pangea_inspector_json.h"

typedef enum PangeaNativeOperation
{
	PANGEA_NATIVE_SPAWN, PANGEA_NATIVE_SCRIPTED_SPAWN,
	PANGEA_NATIVE_OVERLAP, PANGEA_NATIVE_GEOMETRY,
	PANGEA_NATIVE_TERRAIN, PANGEA_NATIVE_TILE, PANGEA_NATIVE_OPERATION_COUNT
} PangeaNativeOperation;

typedef double (*PangeaNativeClock)(void);
typedef struct PangeaNativeMeasurement
{
	double start;
	PangeaNativeOperation operation;
	PangeaScriptObjectHandle object;
	char source[128];
	bool sourceTruncated;
} PangeaNativeMeasurement;

void PangeaNativeCosts_Reset(void);
void PangeaNativeCosts_SetClock(PangeaNativeClock clock);
void PangeaNativeCosts_Frame(int level, unsigned int frame);
PangeaNativeMeasurement PangeaNativeCosts_Begin(PangeaNativeOperation operation, const char* source, PangeaScriptObjectHandle object);
PangeaNativeMeasurement PangeaScript_BeginNativeCost(PangeaNativeOperation operation);
void PangeaNativeCosts_End(PangeaNativeMeasurement measurement);
void PangeaNativeCosts_Write(PangeaInspectorJSON* json);
