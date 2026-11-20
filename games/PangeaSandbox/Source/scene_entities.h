#pragma once
#include "pangea_package.h"
#include "pangea_script.h"

struct lua_State;
#ifdef __cplusplus
extern "C" {
#endif
bool Sandbox_SpawnSceneEntities(const PESceneData* scene,char* error,size_t capacity);
bool Sandbox_FindSceneEntity(const char* id,PangeaScriptObjectHandle* handle);
void Sandbox_AddSceneEntitiesModule(struct lua_State* lua);
#ifdef __cplusplus
}
#endif
