#pragma once
#include "sandbox.h"
void Sandbox_DrawMesh(const PEMesh* mesh,PEColor tint,bool immediate);
void Sandbox_DrawModel(const PEModel* model,int index,int group,const SandboxActor* actor);
void Sandbox_RenderModelsReset(int index);
size_t Sandbox_RenderCacheGPUBytes(void);
bool Sandbox_BindModelTexture(int index,int material);
struct lua_State;
void Sandbox_AddRenderingModule(struct lua_State* lua);
