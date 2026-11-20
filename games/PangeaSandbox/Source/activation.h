#pragma once
#include "pangea_engine.h"
#include "pangea_script.h"
struct lua_State;
typedef struct
{
	PangeaScriptObjectHandle activated[PANGEA_SCRIPT_OBJECT_CAPACITY];
	PangeaScriptObjectHandle deactivated[PANGEA_SCRIPT_OBJECT_CAPACITY];
	int activatedCount,deactivatedCount;
} SandboxActivationChanges;
#ifdef __cplusplus
extern "C" {
#endif
bool Sandbox_ActivateRadius(PEVector center,float radius,float hysteresis,const char* tag,SandboxActivationChanges* changes);
void Sandbox_AddActivationModule(struct lua_State* lua);
#ifdef __cplusplus
}
#endif
