#pragma once

#include "pangea_script.h"
#include "pangea_inspector_json.h"

typedef struct PangeaScriptBackend PangeaScriptBackend;
bool PangeaScriptBackend_CanMutate(struct lua_State* lua);

void PangeaScriptBackend_WriteInspector(PangeaScriptBackend* backend, PangeaInspectorJSON* json);
void PangeaScriptBackend_WriteInspectorState(PangeaScriptBackend* backend, PangeaScriptObjectHandle handle, PangeaInspectorJSON* json);
void PangeaScriptBackend_WriteObjectResources(PangeaScriptBackend* backend, PangeaScriptObjectHandle handle, PangeaInspectorJSON* json);
void PangeaScriptBackend_WriteStateQuery(PangeaScriptBackend* backend, PangeaScriptObjectHandle handle, const char* path, int offset, int limit, PangeaInspectorJSON* json);
void PangeaScriptBackend_RecordCommandFailure(PangeaScriptBackend* backend, const char* command, PangeaScriptStatus status, const char* message);

PangeaScriptBackend* PangeaScriptBackend_Create(const PangeaScriptGameInfo* gameInfo);
void PangeaScriptBackend_Destroy(PangeaScriptBackend* backend);
PangeaScriptStatus PangeaScriptBackend_Load(PangeaScriptBackend* backend, const char* source, char* error, int errorCapacity);
PangeaScriptStatus PangeaScriptBackend_Reload(PangeaScriptBackend* backend, const char* source, char* error, int errorCapacity);
PangeaScriptStatus PangeaScriptBackend_Stage(const PangeaScriptBackend* backend, const char* source, PangeaScriptBackend** candidate, char* error, int errorCapacity);
void PangeaScriptBackend_Activate(PangeaScriptBackend* backend, const PangeaScriptBackend* previous);
bool PangeaScriptBackend_LastHookExecuted(const PangeaScriptBackend* backend);
/* An executing unowned callback returns true with a zero handle, overriding outer native scopes. */
bool PangeaScriptBackend_GetCallbackOwner(const PangeaScriptBackend* backend, PangeaScriptObjectHandle* outOwner);
const char* PangeaScriptBackend_GetCallbackSource(const PangeaScriptBackend* backend);
PangeaScriptStatus PangeaScriptBackend_CallLevelHook(PangeaScriptBackend* backend, PangeaScriptHook hook, const PangeaScriptLevelContext* context, char* error, int errorCapacity);
PangeaScriptStatus PangeaScriptBackend_CallFrameHook(PangeaScriptBackend* backend, const PangeaScriptFrameContext* context, char* error, int errorCapacity);
PangeaScriptStatus PangeaScriptBackend_CallTerrainItemHook(PangeaScriptBackend* backend, PangeaScriptTerrainItemContext* context, char* error, int errorCapacity);
PangeaScriptStatus PangeaScriptBackend_CallSplineItemHook(PangeaScriptBackend* backend, PangeaScriptSplineItemContext* context, char* error, int errorCapacity);
PangeaScriptStatus PangeaScriptBackend_CallMapItemHook(PangeaScriptBackend* backend, PangeaScriptMapItemContext* context, char* error, int errorCapacity);
PangeaScriptStatus PangeaScriptBackend_CallObjectFrameHook(PangeaScriptBackend* backend, const PangeaScriptObjectFrameContext* context, PangeaScriptObjectFrameResult* result, char* error, int errorCapacity);
PangeaScriptStatus PangeaScriptBackend_CallTriggerHook(PangeaScriptBackend* backend, const PangeaScriptTriggerContext* context, PangeaScriptTriggerResult* result, char* error, int errorCapacity);
PangeaScriptStatus PangeaScriptBackend_CallPickupHook(PangeaScriptBackend* backend, const PangeaScriptPickupContext* context, PangeaScriptPickupResult* result, char* error, int errorCapacity);
PangeaScriptStatus PangeaScriptBackend_CallWeaponHitHook(PangeaScriptBackend* backend, const PangeaScriptWeaponHitContext* context, PangeaScriptWeaponHitResult* result, char* error, int errorCapacity);
PangeaScriptStatus PangeaScriptBackend_CallDamageHook(PangeaScriptBackend* backend, const PangeaScriptDamageContext* context, PangeaScriptDamageResult* result, char* error, int errorCapacity);
PangeaScriptStatus PangeaScriptBackend_CallDamageAppliedHook(PangeaScriptBackend* backend, const PangeaScriptDamageContext* context, char* error, int errorCapacity);
PangeaScriptStatus PangeaScriptBackend_CallPlayerEvent(PangeaScriptBackend* backend, const PangeaScriptPlayerEventContext* context, const char* event, char* error, int errorCapacity);
void PangeaScriptBackend_ClearObjectState(PangeaScriptBackend* backend, PangeaScriptObjectHandle handle);
void PangeaScriptBackend_ClearObjectResources(PangeaScriptBackend* backend, PangeaScriptObjectHandle handle);
void PangeaScriptBackend_ClearResourceGroups(PangeaScriptBackend* backend, PangeaScriptObjectHandle owner, const char* reason);
bool PangeaScriptBackend_CaptureObjectCheckpointState(PangeaScriptBackend* backend, PangeaScriptObjectHandle handle);
bool PangeaScriptBackend_RestoreObjectCheckpointState(PangeaScriptBackend* backend, PangeaScriptObjectHandle handle);
void PangeaScriptBackend_ResetObjectStates(PangeaScriptBackend* backend);
