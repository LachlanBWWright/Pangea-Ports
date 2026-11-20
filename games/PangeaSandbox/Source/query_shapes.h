#pragma once
#include "sandbox.h"

PangeaScriptStatus Sandbox_QueryCapsule(PangeaScriptVector3 a,PangeaScriptVector3 b,float radius,
 PangeaScriptVector3 delta,unsigned mask,PangeaScriptObjectHandle ignore,PangeaScriptCollisionHit* hit);
void Sandbox_AddShapeQueryModule(struct lua_State* lua);
