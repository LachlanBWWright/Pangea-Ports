#pragma once
#include "sandbox.h"
#include "pangea_animation.h"

#ifdef __cplusplus
extern "C" {
#endif
typedef struct SandboxPreparedAnimation SandboxPreparedAnimation;
SandboxPreparedAnimation* Sandbox_AnimationPrepare(const PEModel* model,PEAnimation* owned,const PEAnimationPlayer* player,
	const char* source,char* error,size_t capacity);
void Sandbox_AnimationCommitPrepared(SandboxActor* actor,SandboxPreparedAnimation* prepared);
void Sandbox_AnimationDiscardPrepared(SandboxPreparedAnimation* prepared);
bool Sandbox_AnimationAttach(SandboxActor* actor,PEAnimation* animation,char* error,size_t capacity);
bool Sandbox_AnimationLoad(SandboxActor* actor,const char* path,char* error,size_t capacity);
bool Sandbox_AnimationPlay(SandboxActor* actor,int clip,bool loop,float speed,float blend);
bool Sandbox_AnimationMorph(SandboxActor* actor,bool morph);
bool Sandbox_AnimationRestore(SandboxActor* actor,PEAnimation* animation,const PEAnimationPlayer* player,char* error,size_t capacity);
bool Sandbox_AnimationValidateRestore(const PEModel* model,const PEAnimation* animation,const PEAnimationPlayer* player,char* error,size_t capacity);
const PEAnimationPlayer* Sandbox_AnimationInfo(const SandboxActor* actor,const PEAnimation** animation);
const char* Sandbox_AnimationSource(const SandboxActor* actor);
bool Sandbox_AnimationSetSource(SandboxActor* actor,const char* path);
void Sandbox_AnimationStop(SandboxActor* actor);
void Sandbox_AnimationStep(float delta);
void Sandbox_AnimationReset(void);
void Sandbox_AnimationForget(SandboxActor* actor);
const PEMesh* Sandbox_AnimationMesh(const SandboxActor* actor,int mesh);
bool Sandbox_AnimationJointMatrix(const SandboxActor* actor,int bone,float output[16]);
int Sandbox_AnimationEvents(SandboxActor* actor,PEAnimationEvent* output,int capacity,uint32_t* dropped);
void Sandbox_AddAnimationEventModule(struct lua_State* lua);
void Sandbox_AddAnimationModule(struct lua_State* lua);
#ifdef __cplusplus
}
#endif
