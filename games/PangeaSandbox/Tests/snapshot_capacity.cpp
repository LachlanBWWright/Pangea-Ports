#include "snapshot.h"
#include "snapshot_store.h"
#include "engine_limits.h"
#include "activation.h"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <cstring>
#include <cstdlib>
#include <cstdio>

namespace fs=std::filesystem;

int main(int argc,char** argv)
{
	assert(argc==3);
	std::error_code code;
	auto root=fs::absolute(argv[2],code); assert(!code);
	fs::create_directories(root,code); assert(!code);
	fs::copy(argv[1],root/"package",fs::copy_options::recursive|fs::copy_options::overwrite_existing,code); assert(!code);
	{ std::ofstream source(root/"package"/"main.lua"); source<<"return {}"; assert(source.good()); }
	char error[512]=""; assert(SDL_Init(0) && PEAssets_Init(error,sizeof(error)));
	snprintf(gSession.userDataRoot,sizeof(gSession.userDataRoot),"%s",(root/"saves").string().c_str());
	assert(Sandbox_OpenPackage((root/"package"/"package.json").string().c_str(),true));
	char entry[256],asset[1024]="";
	assert(PEAssets_PrepareEntry(gSession.package.entry,entry,sizeof(entry),asset,sizeof(asset),error,sizeof(error)));
	auto game=Sandbox_GameInfo();
	assert(PangeaScript_Init(&game)==PANGEA_SCRIPT_OK && PangeaScript_SetStartupScript(entry)==PANGEA_SCRIPT_OK && Sandbox_Begin());
	assert(Sandbox_LimitsActors()==256 && Sandbox_LimitsModels()==16);
	assert(!Sandbox_ConfigureLimits(0,16,128u*1024u*1024u,error,sizeof(error)));
	assert(Sandbox_ConfigureLimits(512,32,256u*1024u*1024u,error,sizeof(error)));
	assert(PEModel_Init(&gWorld.models[31]));
	assert(PEModel_AddMesh(&gWorld.models[31],3,1));
	assert(!Sandbox_ConfigureLimits(512,16,256u*1024u*1024u,error,sizeof(error)));
	assert(Sandbox_LimitsModels()==32);
	PEModel_Dispose(&gWorld.models[31]);
	const int actorCount=Sandbox_LimitsActors();
	PangeaScriptObjectHandle previous[SANDBOX_ACTORS];
	for (int i=0;i<actorCount;i++)
	{
		assert(Sandbox_Spawn("box",i,20,i*2,&previous[i])==PANGEA_SCRIPT_OK);
		auto* actor=Sandbox_Actor(previous[i]); assert(actor);
		actor->health=100+i; actor->velocity={1,2,3}; actor->color={.2f,.4f,.6f,.8f};
	}
	PangeaScriptObjectHandle overflow={0};
	assert(Sandbox_Spawn("box",0,0,0,&overflow)==PANGEA_SCRIPT_BUDGET_EXCEEDED);
	assert(!Sandbox_ConfigureLimits(256,32,256u*1024u*1024u,error,sizeof(error)));
	assert(Sandbox_LimitsActors()==512);
	SandboxActivationChanges changes;
	assert(Sandbox_ActivateRadius({0,20,0},10,0,nullptr,&changes));
	assert(changes.deactivatedCount==507 && changes.activatedCount==0);
	assert(PangeaScript_ObjectExists(previous[511]) && !Sandbox_Actor(previous[511])->enabled);
	assert(Sandbox_ActivateRadius({0,20,0},10,2,nullptr,&changes) && changes.deactivatedCount==0);
	assert(!Sandbox_ActivateRadius({0,20,0},-1,0,nullptr,&changes));
	assert(Sandbox_ActivateRadius({0,20,0},10000,0,nullptr,&changes) && changes.activatedCount==507);
	char* snapshot=nullptr;
	assert(Sandbox_CaptureSnapshot("{\"score\":256}",&snapshot,error,sizeof(error)));
	size_t length=strlen(snapshot); assert(length>65536 && length<SANDBOX_SNAPSHOT_BYTES);
	assert(Sandbox_SaveCheckpoint("capacity",snapshot,length,error,sizeof(error)));
	char* stored=nullptr; size_t storedLength=0;
	assert(Sandbox_LoadCheckpoint("capacity",&stored,&storedLength,error,sizeof(error)));
	assert(storedLength==length && !memcmp(stored,snapshot,length));
	PangeaScriptObjectHandle restored[SANDBOX_ACTORS]; int count=0; char* state=nullptr;
	assert(Sandbox_RestoreSnapshot(stored,storedLength,&state,restored,&count,error,sizeof(error)) && count==actorCount);
	for (int i=0;i<count;i++)
	{
		assert(!PangeaScript_ObjectExists(previous[i]));
		auto* actor=Sandbox_Actor(restored[i]);
		assert(actor && actor->position.x==i && actor->position.z==i*2 && actor->health==100+i && actor->velocity.y==2);
	}
	free(snapshot); free(stored); free(state);
	assert(Sandbox_End()); PangeaScript_Shutdown(); Sandbox_Clear(); PEAssets_Shutdown(); SDL_Quit();
	fs::remove_all(root,code); assert(!code);
	puts("512 actors, runtime budgets, activation, chunk persistence and fresh handles passed");
}
