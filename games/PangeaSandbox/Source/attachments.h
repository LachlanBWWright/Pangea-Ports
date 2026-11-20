#pragma once
#include "sandbox.h"

typedef struct
{
 bool attached,worldOverride;
 int joint;
 PangeaScriptObjectHandle parent;
 PEVector position,rotation,scale;
 float matrix[16];
} SandboxTransformState;
#ifdef __cplusplus
extern "C" {
#endif
bool Sandbox_CaptureTransform(const SandboxActor* actor,SandboxTransformState* output);
bool Sandbox_RestoreTransform(SandboxActor* actor,const SandboxTransformState* input);
bool Sandbox_ActorWorldMatrix(const SandboxActor* actor,float output[16]);
bool Sandbox_SetTransform(SandboxActor* actor,PEVector position,PEVector rotation,PEVector scale);
bool Sandbox_Attach(SandboxActor* child,SandboxActor* parent,int joint,PEVector position,PEVector rotation,PEVector scale);
bool Sandbox_Detach(SandboxActor* actor);
bool Sandbox_IsAttached(const SandboxActor* actor);
void Sandbox_UpdateAttachments(void);
void Sandbox_ForgetAttachments(SandboxActor* actor);
void Sandbox_ClearAttachments(void);
void Sandbox_AddAttachmentModule(struct lua_State* lua);
#ifdef __cplusplus
}
#endif
