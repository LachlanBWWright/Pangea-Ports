#pragma once
#include "pangea_engine.h"

#ifdef __cplusplus
extern "C" {
#endif
enum { PE_ANIMATION_BONES=64, PE_ANIMATION_CLIPS=64, PE_ANIMATION_KEYS=256, PE_ANIMATION_VERTICES=65536 };
typedef struct { PEVector translation,rotation,scale; } PEJointPose;
typedef struct { float time; int easing; PEJointPose pose; } PEAnimationKey;
typedef struct { int count; PEAnimationKey* keys; } PEAnimationTrack;
enum { PE_ANIMATION_EVENTS=256, PE_ANIMATION_EVENT_QUEUE=256 };
typedef enum { PE_ANIM_STOP,PE_ANIM_LOOP,PE_ANIM_ZIGZAG,PE_ANIM_GOTO_MARKER,PE_ANIM_SET_MARKER,
	PE_ANIM_SOUND,PE_ANIM_SET_FLAG,PE_ANIM_CLEAR_FLAG,PE_ANIM_PAUSE } PEAnimationEventType;
typedef struct { float time; uint8_t type,value; } PEAnimationEvent;
typedef struct { char name[64]; float duration; PEAnimationTrack* tracks; int eventCount; PEAnimationEvent* events; } PEAnimationClip;
typedef struct { int parent; PEJointPose bind; } PEAnimationBone;
typedef struct
{
	int boneCount,clipCount;
	PEAnimationBone bones[PE_ANIMATION_BONES];
	PEAnimationClip clips[PE_ANIMATION_CLIPS];
	uint32_t vertexCount;
	uint16_t* joints;
	uint16_t* normalJoints;
	PEVector* relativePositions;
} PEAnimation;
typedef struct
{
	int clip;
	float time,speed,blendDuration,blendTime;
	bool loop,playing,morph;
	int eventCursor,direction,eventCount;
	float marker,pause;
	uint32_t droppedEvents;
	PEAnimationEvent events[PE_ANIMATION_EVENT_QUEUE];
	PEJointPose pose[PE_ANIMATION_BONES],blendFrom[PE_ANIMATION_BONES];
} PEAnimationPlayer;

void PEAnimation_Dispose(PEAnimation* animation);
bool PEAnimation_Validate(const PEAnimation* animation,char* error,size_t capacity);
size_t PEAnimation_Memory(const PEAnimation* animation);
bool PEAnimation_LoadSkeleton(const char* path,const PEModel* model,PEAnimation* output,char* error,size_t capacity);
void PEAnimationPlayer_Init(PEAnimationPlayer* player,const PEAnimation* animation);
bool PEAnimationPlayer_Validate(const PEAnimationPlayer* player,const PEAnimation* animation);
bool PEAnimationPlayer_Play(PEAnimationPlayer* player,const PEAnimation* animation,int clip,bool loop,float speed,float blend);
void PEAnimationPlayer_SetMorph(PEAnimationPlayer* player,bool morph);
void PEAnimationPlayer_Step(PEAnimationPlayer* player,const PEAnimation* animation,float delta);
void PEAnimationPlayer_AdvanceEvents(PEAnimationPlayer* player,const PEAnimationClip* clip,float delta);
int PEAnimationPlayer_DrainEvents(PEAnimationPlayer* player,PEAnimationEvent* output,int capacity);
bool PEAnimation_JointMatrix(const PEAnimation* animation,const PEAnimationPlayer* player,int bone,float output[16]);
bool PEAnimation_JointMatrixAt(const PEAnimation* animation,int clip,float time,int bone,float output[16]);
bool PEAnimation_Skin(const PEAnimation* animation,const PEAnimationPlayer* player,const PEModel* model,PEMesh* meshes);
#ifdef __cplusplus
}
#endif
