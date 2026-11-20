#pragma once
#include <stdbool.h>
#include <stddef.h>
#include "pangea_package.h"
#include "pangea_script.h"
struct lua_State;
#ifdef __cplusplus
extern "C" {
#endif
int Sandbox_LimitsActors(void);
int Sandbox_LimitsModels(void);
size_t Sandbox_LimitsModelBytes(void);
PEPackageLimits Sandbox_LimitsInfo(void);
PEPackageScriptBudgets Sandbox_ScriptBudgetsInfo(void);
PangeaScriptRuntimeLimits Sandbox_ScriptRuntimeLimits(void);
bool Sandbox_StageScriptBudgets(PEPackageScriptBudgets budgets,char* error,size_t capacity);
bool Sandbox_StageLimits(PEPackageLimits limits,char* error,size_t capacity);
bool Sandbox_ConfigureLimits(int actors,int models,size_t modelBytes,char* error,size_t capacity);
void Sandbox_AddLimitsModule(struct lua_State* lua);
#ifdef __cplusplus
}
#endif
