#pragma once
#include "sandbox.h"

enum { SANDBOX_COLLISION_TRIANGLES=131072 };

#ifdef __cplusplus
extern "C" {
#endif
bool Sandbox_MeshColliderConfigure(SandboxActor* actor,bool enabled);
bool Sandbox_UsesMeshGeometry(PangeaScriptObjectHandle handle);
PangeaScriptStatus Sandbox_MeshTriangles(PangeaScriptObjectHandle handle,const PangeaScriptBounds* bounds,
 PangeaScriptGeometryVisitor visitor,void* context);
PangeaScriptStatus Sandbox_MeshQuery(PangeaScriptObjectHandle handle,const PangeaScriptBounds* broadphase,
 const PangeaScriptVector3* origin,const PangeaScriptVector3* delta,const PangeaScriptVector3* halfSize,
 PangeaScriptCollisionHit* output);
void Sandbox_AddMeshCollisionModule(struct lua_State* lua);
#ifdef __cplusplus
}
#endif
