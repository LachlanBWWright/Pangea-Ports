#pragma once
#include "pangea_engine.h"
#include "pangea_script.h"

enum { SANDBOX_EMITTERS=32, SANDBOX_PARTICLES=2048 };
typedef struct { unsigned int id,generation; } SandboxEmitterHandle;
typedef struct
{
	PEVector position,velocity,spread,acceleration;
	PEColor color;
	float size,lifetime,rate;
	unsigned int seed;
	PangeaScriptObjectHandle owner;
} SandboxEmitterConfig;
typedef struct
{
	bool active;
	unsigned int emitter;
	PEVector position,velocity,acceleration;
	PEColor color;
	float size,age,lifetime;
} SandboxParticle;
typedef struct { unsigned int alive,spawned; bool emitting; } SandboxEmitterInfo;

#ifdef __cplusplus
extern "C" {
#endif
bool Sandbox_EmitterCreate(const SandboxEmitterConfig* config,SandboxEmitterHandle* handle);
bool Sandbox_EmitterBurst(SandboxEmitterHandle handle,unsigned int count);
bool Sandbox_EmitterStop(SandboxEmitterHandle handle);
bool Sandbox_EmitterInfo(SandboxEmitterHandle handle,SandboxEmitterInfo* info);
void Sandbox_EffectsStep(float delta);
void Sandbox_EffectsReset(void);
void Sandbox_EffectsDraw(void);
const SandboxParticle* Sandbox_EffectParticles(void);
void Sandbox_AddEffectsModule(struct lua_State* lua);
#ifdef __cplusplus
}
#endif
