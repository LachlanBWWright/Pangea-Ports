#include "snapshot.h"
#include "animation.h"
#include "mesh_collision.h"
#include "scene_entities.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace fs=std::filesystem;

#ifdef PANGEA_CHECKPOINT_ALLOCATION_TEST
static bool failPreparation;
static int rejectedAllocations;
static int allocationIndex,failAt=1;
extern "C" void* __real_calloc(size_t,size_t);
extern "C" void* __real_malloc(size_t);
extern "C" void* __wrap_calloc(size_t count,size_t bytes)
{
	if (failPreparation && ++allocationIndex==failAt) { rejectedAllocations++; return nullptr; }
	return __real_calloc(count,bytes);
}
extern "C" void* __wrap_malloc(size_t bytes)
{
	if (failPreparation && ++allocationIndex==failAt) { rejectedAllocations++; return nullptr; }
	return __real_malloc(bytes);
}
extern "C" SandboxPreparedAnimation* __real_Sandbox_AnimationPrepare(const PEModel*,PEAnimation*,const PEAnimationPlayer*,const char*,char*,size_t);
extern "C" SandboxPreparedAnimation* __wrap_Sandbox_AnimationPrepare(const PEModel* model,PEAnimation* rig,
	const PEAnimationPlayer* player,const char* source,char* error,size_t capacity)
{
	failPreparation=true; allocationIndex=0;
	auto* prepared=__real_Sandbox_AnimationPrepare(model,rig,player,source,error,capacity);
	failPreparation=false; return prepared;
}
#endif

static void initialize(const fs::path& package)
{
	assert(Sandbox_OpenPackage((package/"package.json").string().c_str(),true));
	char entry[256],asset[1024]="",error[512]="";
	assert(PEAssets_PrepareEntry(gSession.package.entry,entry,sizeof(entry),asset,sizeof(asset),error,sizeof(error)));
	auto game=Sandbox_GameInfo();
	assert(PangeaScript_Init(&game)==PANGEA_SCRIPT_OK && PangeaScript_SetStartupScript(entry)==PANGEA_SCRIPT_OK);
	assert(Sandbox_Begin());
}

int main(int argc,char** argv)
{
	assert(argc==5);
	std::error_code code;
	auto root=fs::absolute(argv[4],code); assert(!code);
	fs::create_directories(root,code); assert(!code);
	fs::copy(argv[1],root/"package",fs::copy_options::recursive|fs::copy_options::overwrite_existing,code); assert(!code);
	auto package=root/"package",assets=package/"checkpoint-assets";
	fs::create_directories(assets,code); assert(!code);
	fs::copy_file(argv[2],assets/"actor.bg3d",fs::copy_options::overwrite_existing,code); assert(!code);
	fs::copy_file(argv[3],assets/"actor.skeleton.rsrc",fs::copy_options::overwrite_existing,code); assert(!code);
	{ std::ofstream source(package/"main.lua"); source<<"return {}"; assert(source.good()); }
	char error[512]=""; assert(SDL_Init(0) && PEAssets_Init(error,sizeof(error)));
	initialize(package);
	int slot=-1;
	assert(Sandbox_LoadModel((assets/"actor.bg3d").string().c_str(),&slot,error,sizeof(error)));
	int group=0; while (group<PE_MAX_MESHES && !gWorld.models[slot].groups[group].present) group++;
	assert(group<PE_MAX_MESHES);
	char model[64]; Sandbox_ModelID(slot,group,model,sizeof(model));
	PangeaScriptObjectHandle animated,solid;
	assert(Sandbox_Spawn(model,80,120,90,&animated)==PANGEA_SCRIPT_OK);
	auto* actor=Sandbox_Actor(animated); assert(actor);
	actor->color={.2f,.3f,.4f,.5f}; actor->unlit=true; actor->velocity={1,2,3};
	snprintf(actor->sceneEntityID,sizeof(actor->sceneEntityID),"checkpoint.actor");
	assert(Sandbox_AnimationLoad(actor,(assets/"actor.skeleton.rsrc").string().c_str(),error,sizeof(error)));
	assert(Sandbox_AnimationPlay(actor,0,true,.75f,.25f));
	Sandbox_AnimationStep(.125f);
	const PEAnimation* rig=nullptr;
	const auto* playback=Sandbox_AnimationInfo(actor,&rig); assert(playback && rig);
	float clipTime=playback->time,blendTime=playback->blendTime;
	PEVector vertex=Sandbox_AnimationMesh(actor,0)->vertices[0].position;
	assert(Sandbox_Spawn(model,220,0,300,&solid)==PANGEA_SCRIPT_OK);
	auto* solidActor=Sandbox_Actor(solid); assert(solidActor && Sandbox_MeshColliderConfigure(solidActor,true));
	char* checkpoint=nullptr;
	bool captured=Sandbox_CaptureSnapshot("{\"score\":42}",&checkpoint,error,sizeof(error));
	if (!captured) fprintf(stderr,"Real model checkpoint failed: %s\n",error);
	assert(captured);
#ifdef PANGEA_CHECKPOINT_ALLOCATION_TEST
	char* failedState=nullptr; int failedCount=0; PangeaScriptObjectHandle failedHandles[SANDBOX_ACTORS];
	for (failAt=1;failAt<=3;failAt++)
	{
		assert(!Sandbox_RestoreSnapshot(checkpoint,strlen(checkpoint),&failedState,failedHandles,&failedCount,error,sizeof(error)));
		assert(rejectedAllocations==failAt && !failedState && failedCount==0);
		assert(PangeaScript_ObjectExists(animated) && PangeaScript_ObjectExists(solid));
		assert(Sandbox_AnimationInfo(actor,&rig) && Sandbox_AnimationInfo(actor,&rig)->time==clipTime);
		assert(Sandbox_AnimationMesh(actor,0)->vertices[0].position.x==vertex.x);
	}
	free(checkpoint); assert(Sandbox_End()); PangeaScript_Shutdown(); Sandbox_Clear(); PEAssets_Shutdown(); SDL_Quit();
	fs::remove_all(root,code); assert(!code);
	puts("Prepared animation allocation failure retains live actors, animation playback and skinned geometry");
	return 0;
#endif
	assert(Sandbox_End()); PangeaScript_Shutdown(); Sandbox_Clear();
	initialize(package);
	PangeaScriptObjectHandle handles[SANDBOX_ACTORS]; int count=0; char* state=nullptr;
	bool restored=Sandbox_RestoreSnapshot(checkpoint,strlen(checkpoint),&state,handles,&count,error,sizeof(error));
	if (!restored) fprintf(stderr,"Real model restore failed: %s\n",error);
	assert(restored && count==2 && strstr(state,"42"));
	assert(!PangeaScript_ObjectExists(animated) && !PangeaScript_ObjectExists(solid));
	actor=Sandbox_Actor(handles[0]); assert(actor && actor->unlit && fabsf(actor->color.a-.5f)<.0001f);
	assert(actor->position.x==80 && actor->velocity.z==3);
	PangeaScriptObjectHandle authored={};
	assert(Sandbox_FindSceneEntity("checkpoint.actor",&authored) && authored.id==actor->handle.id && authored.generation==actor->handle.generation);
	playback=Sandbox_AnimationInfo(actor,&rig);
	assert(playback && rig && playback->clip==0 && playback->loop && playback->speed==.75f);
	assert(fabsf(playback->time-clipTime)<.00001f && fabsf(playback->blendTime-blendTime)<.00001f);
	PEVector recovered=Sandbox_AnimationMesh(actor,0)->vertices[0].position;
	assert(fabsf(vertex.x-recovered.x)<.0001f && fabsf(vertex.y-recovered.y)<.0001f && fabsf(vertex.z-recovered.z)<.0001f);
	assert(Sandbox_UsesMeshGeometry(handles[1]));
	solidActor=Sandbox_Actor(handles[1]);
	assert(solidActor && solidActor->meshCollision && solidActor->collisionModelVersion==gWorld.modelVersions[solidActor->model]);
	free(checkpoint); free(state);
	assert(Sandbox_End()); PangeaScript_Shutdown(); Sandbox_Clear(); PEAssets_Shutdown(); SDL_Quit();
	fs::remove_all(root,code); assert(!code);
	puts("Real model and skeleton checkpoint preserves playback, mesh collision, authored identity, color and stale handles");
}
