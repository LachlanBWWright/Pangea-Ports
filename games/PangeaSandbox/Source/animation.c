#include "animation.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

enum { ANIMATION_MEMORY=64*1024*1024 };
typedef struct
{
	bool active;
	PangeaScriptObjectHandle handle;
	int model;
	uint32_t modelVersion;
	PEAnimation animation;
	PEAnimationPlayer player;
	PEMesh* meshes;
	size_t bytes;
	char source[1024];
} ActorAnimation;
static ActorAnimation animations[SANDBOX_ACTORS];
static size_t memory;
struct SandboxPreparedAnimation { ActorAnimation state; };

static int actor_index(const SandboxActor* actor)
{
	for (int i=0;i<SANDBOX_ACTORS;i++) if (actor==&gWorld.actors[i]) return i;
	return -1;
}

static bool current(const ActorAnimation* state,const SandboxActor* actor)
{
	return state->active && actor->active && actor->model==state->model && actor->handle.id==state->handle.id &&
		actor->handle.generation==state->handle.generation && actor->model>=0 && gWorld.modelVersions[actor->model]==state->modelVersion;
}

static void dispose(ActorAnimation* state)
{
	if (state->meshes) for (int m=0;m<PE_MAX_MESHES;m++) free(state->meshes[m].vertices);
	free(state->meshes); PEAnimation_Dispose(&state->animation);
	memory-=state->bytes; memset(state,0,sizeof(*state));
}

void Sandbox_AnimationDiscardPrepared(SandboxPreparedAnimation* prepared)
{
	if (!prepared) return;
	ActorAnimation* state=&prepared->state;
	if (state->meshes) for (int m=0;m<PE_MAX_MESHES;m++) free(state->meshes[m].vertices);
	free(state->meshes); PEAnimation_Dispose(&state->animation); free(prepared);
}

SandboxPreparedAnimation* Sandbox_AnimationPrepare(const PEModel* model,PEAnimation* owned,const PEAnimationPlayer* player,
	const char* source,char* error,size_t capacity)
{
	if (!model || model->meshCount<1 || model->meshCount>PE_MAX_MESHES || !model->meshes || !owned || !player || !PEAnimation_Validate(owned,error,capacity) || !PEAnimationPlayer_Validate(player,owned))
	{
		snprintf(error,capacity,"Prepared animation rig or player is invalid"); return NULL;
	}
	if (source && (strlen(source)>=1024 || (source[0] && gSession.packaged && !PEAssets_ResourcePathAllowedInRoot(source,gSession.package.root))))
	{
		snprintf(error,capacity,"Prepared animation source is outside the package or exceeds path limits"); return NULL;
	}
	uint32_t vertices=0;
	for (int m=0;m<model->meshCount;m++)
	{
		if (model->meshes[m].vertexCount>PE_ANIMATION_VERTICES-vertices) goto invalid;
		vertices+=model->meshes[m].vertexCount;
	}
	if (vertices!=owned->vertexCount || PEAnimation_Memory(owned)>ANIMATION_MEMORY) goto invalid;
	SandboxPreparedAnimation* prepared=calloc(1,sizeof(*prepared));
	if (!prepared) goto invalid;
	ActorAnimation* state=&prepared->state;
	state->meshes=calloc(PE_MAX_MESHES,sizeof(PEMesh));
	if (!state->meshes) goto allocation;
	for (int m=0;m<model->meshCount;m++)
	{
		state->meshes[m]=model->meshes[m]; state->meshes[m].vertices=malloc(sizeof(PEVertex)*model->meshes[m].vertexCount);
		if (!state->meshes[m].vertices) goto allocation;
		memcpy(state->meshes[m].vertices,model->meshes[m].vertices,sizeof(PEVertex)*model->meshes[m].vertexCount);
	}
	if (!PEAnimation_Skin(owned,player,model,state->meshes)) goto allocation;
	state->active=true; state->player=*player; state->bytes=PEAnimation_Memory(owned); state->animation=*owned;
	memset(owned,0,sizeof(*owned));
	if (source) memcpy(state->source,source,strlen(source)+1);
	return prepared;
allocation:
	Sandbox_AnimationDiscardPrepared(prepared);
invalid:
	snprintf(error,capacity,"Prepared animation geometry mismatches the model or exceeds numeric/allocation limits"); return NULL;
}

void Sandbox_AnimationCommitPrepared(SandboxActor* actor,SandboxPreparedAnimation* prepared)
{
	if (!prepared) return;
	int index=actor_index(actor);
	if (index<0 || !actor->active || actor->model<0 || actor->model>=SANDBOX_MODELS)
	{
		Sandbox_AnimationDiscardPrepared(prepared); return;
	}
	ActorAnimation* state=&prepared->state;
	state->handle=actor->handle; state->model=actor->model; state->modelVersion=gWorld.modelVersions[actor->model];
	dispose(&animations[index]); animations[index]=*state; memory+=state->bytes; free(prepared);
}

void Sandbox_AnimationForget(SandboxActor* actor)
{
	int index=actor_index(actor); if (index>=0) dispose(&animations[index]);
}

void Sandbox_AnimationReset(void)
{
	for (int i=0;i<SANDBOX_ACTORS;i++) dispose(&animations[i]);
}

bool Sandbox_AnimationAttach(SandboxActor* actor,PEAnimation* animation,char* error,size_t capacity)
{
	int index=actor_index(actor);
	if (index<0 || !actor->active || actor->model<0 || !PEAnimation_Validate(animation,error,capacity)) return false;
	const PEModel* model=&gWorld.models[actor->model]; uint32_t vertices=0;
	for (int m=0;m<model->meshCount;m++) vertices+=model->meshes[m].vertexCount;
	if (vertices!=animation->vertexCount) { snprintf(error,capacity,"Animation binding count must match every reference model vertex"); return false; }
	size_t bytes=PEAnimation_Memory(animation);
	if (bytes>ANIMATION_MEMORY || bytes>ANIMATION_MEMORY-memory+animations[index].bytes)
	{
		snprintf(error,capacity,"Animation CPU memory budget exceeded (64 MiB across actors)"); return false;
	}
	ActorAnimation next={.active=true,.handle=actor->handle,.model=actor->model,.modelVersion=gWorld.modelVersions[actor->model],.bytes=bytes};
	next.meshes=calloc(PE_MAX_MESHES,sizeof(PEMesh));
	if (!next.meshes) goto allocation;
	for (int m=0;m<model->meshCount;m++)
	{
		next.meshes[m]=model->meshes[m]; next.meshes[m].vertices=malloc(sizeof(PEVertex)*model->meshes[m].vertexCount);
		if (!next.meshes[m].vertices) goto allocation;
		memcpy(next.meshes[m].vertices,model->meshes[m].vertices,sizeof(PEVertex)*model->meshes[m].vertexCount);
	}
	PEAnimationPlayer_Init(&next.player,animation);
	if (!PEAnimation_Skin(animation,&next.player,model,next.meshes)) goto allocation;
	next.animation=*animation; memset(animation,0,sizeof(*animation));
	dispose(&animations[index]); animations[index]=next; memory+=bytes;
	return true;
allocation:
	if (next.meshes) for (int m=0;m<PE_MAX_MESHES;m++) free(next.meshes[m].vertices);
	free(next.meshes); snprintf(error,capacity,"Animation vertex allocation failed"); return false;
}

bool Sandbox_AnimationRestore(SandboxActor* actor,PEAnimation* animation,const PEAnimationPlayer* player,char* error,size_t capacity)
{
	if (!PEAnimationPlayer_Validate(player,animation)) { snprintf(error,capacity,"Animation playback snapshot is invalid"); return false; }
	if (!Sandbox_AnimationAttach(actor,animation,error,capacity)) return false;
	ActorAnimation* state=&animations[actor_index(actor)]; state->player=*player;
	if (PEAnimation_Skin(&state->animation,&state->player,&gWorld.models[state->model],state->meshes)) return true;
	snprintf(error,capacity,"Animation playback transforms exceed numeric limits"); return false;
}

bool Sandbox_AnimationValidateRestore(const PEModel* model,const PEAnimation* animation,const PEAnimationPlayer* player,char* error,size_t capacity)
{
	if (!PEAnimation_Validate(animation,error,capacity) || !PEAnimationPlayer_Validate(player,animation))
	{
		snprintf(error,capacity,"Animation snapshot rig or playback state is invalid"); return false;
	}
	PEMesh meshes[PE_MAX_MESHES]={0}; bool ok=true; uint32_t count=0;
	for (int m=0;m<model->meshCount;m++)
	{
		count+=model->meshes[m].vertexCount;
		if (count>PE_ANIMATION_VERTICES) { ok=false; break; }
		meshes[m]=model->meshes[m]; meshes[m].vertices=calloc(meshes[m].vertexCount,sizeof(PEVertex));
		if (!meshes[m].vertices) { ok=false; break; }
	}
	if (ok) ok=PEAnimation_Skin(animation,player,model,meshes);
	for (int m=0;m<model->meshCount;m++) free(meshes[m].vertices);
	if (!ok) snprintf(error,capacity,"Animation snapshot geometry mismatches the model or exceeds numeric/allocation limits");
	return ok;
}

bool Sandbox_AnimationLoad(SandboxActor* actor,const char* path,char* error,size_t capacity)
{
	if (!actor || actor->model<0) { snprintf(error,capacity,"Skeleton requires a live model actor"); return false; }
	if (!path || !path[0] || strlen(path)>=1024 || (gSession.packaged && !PEAssets_ResourcePathAllowedInRoot(path,gSession.package.root)))
	{
		snprintf(error,capacity,"Skeleton source path is invalid or outside the package"); return false;
	}
	PEAnimation animation={0};
	bool ok=PEAnimation_LoadSkeleton(path,&gWorld.models[actor->model],&animation,error,capacity) && Sandbox_AnimationAttach(actor,&animation,error,capacity);
	if (ok) ok=Sandbox_AnimationSetSource(actor,path);
	PEAnimation_Dispose(&animation); return ok;
}

const char* Sandbox_AnimationSource(const SandboxActor* actor)
{
	int index=actor_index(actor);
	if (index<0 || !current(&animations[index],actor) || !animations[index].source[0]) return NULL;
	return animations[index].source;
}

bool Sandbox_AnimationSetSource(SandboxActor* actor,const char* path)
{
	int index=actor_index(actor);
	if (index<0 || !current(&animations[index],actor) || !path || strlen(path)>=sizeof(animations[index].source)) return false;
	if (path[0] && gSession.packaged && !PEAssets_ResourcePathAllowedInRoot(path,gSession.package.root)) return false;
	memcpy(animations[index].source,path,strlen(path)+1); return true;
}

const PEAnimationPlayer* Sandbox_AnimationInfo(const SandboxActor* actor,const PEAnimation** animation)
{
	int index=actor_index(actor);
	if (index<0 || !current(&animations[index],actor)) return NULL;
	if (animation) *animation=&animations[index].animation;
	return &animations[index].player;
}

bool Sandbox_AnimationPlay(SandboxActor* actor,int clip,bool loop,float speed,float blend)
{
	int index=actor_index(actor);
	if (index<0 || !current(&animations[index],actor)) return false;
	ActorAnimation* state=&animations[index];
	PEAnimationPlayer next=state->player;
	bool ok=PEAnimationPlayer_Play(&next,&state->animation,clip,loop,speed,blend) &&
		PEAnimation_Skin(&state->animation,&next,&gWorld.models[state->model],state->meshes);
	if (ok) state->player=next;
	return ok;
}

void Sandbox_AnimationStop(SandboxActor* actor)
{
	int index=actor_index(actor);
	if (index>=0 && current(&animations[index],actor)) animations[index].player.playing=false;
}

bool Sandbox_AnimationMorph(SandboxActor* actor,bool morph)
{
	int index=actor_index(actor);
	if (index<0 || !current(&animations[index],actor)) return false;
	PEAnimationPlayer_SetMorph(&animations[index].player,morph);
	return true;
}

void Sandbox_AnimationStep(float delta)
{
	for (int i=0;i<SANDBOX_ACTORS;i++)
	{
		ActorAnimation* state=&animations[i];
		if (!state->active) continue;
		if (!current(state,&gWorld.actors[i])) { dispose(state); continue; }
		if (!gWorld.actors[i].enabled) continue;
		PEAnimationPlayer next=state->player;
		PEAnimationPlayer_Step(&next,&state->animation,delta);
		if (PEAnimation_Skin(&state->animation,&next,&gWorld.models[state->model],state->meshes)) state->player=next;
		else
		{
			state->player.playing=false; gSession.paused=true;
			snprintf(gSession.error,sizeof(gSession.error),"Actor %d animation transforms exceed numeric limits",state->handle.id);
		}
	}
}

const PEMesh* Sandbox_AnimationMesh(const SandboxActor* actor,int mesh)
{
	int index=actor_index(actor);
	if (index<0 || !current(&animations[index],actor) || mesh<0 || mesh>=gWorld.models[actor->model].meshCount) return NULL;
	return &animations[index].meshes[mesh];
}

bool Sandbox_AnimationJointMatrix(const SandboxActor* actor,int bone,float output[16])
{
	const PEAnimation* animation=NULL;
	const PEAnimationPlayer* player=Sandbox_AnimationInfo(actor,&animation);
	return player && PEAnimation_JointMatrix(animation,player,bone,output);
}

int Sandbox_AnimationEvents(SandboxActor* actor,PEAnimationEvent* output,int capacity,uint32_t* dropped)
{
	int index=actor_index(actor);
	if (index<0 || !current(&animations[index],actor)) return -1;
	PEAnimationPlayer* player=&animations[index].player;
	if (dropped) { *dropped=player->droppedEvents; player->droppedEvents=0; }
	return PEAnimationPlayer_DrainEvents(player,output,capacity);
}
