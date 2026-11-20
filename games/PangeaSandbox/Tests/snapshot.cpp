#include "snapshot.h"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <cstring>
#include <cstdlib>
#include <cstdio>

namespace fs=std::filesystem;

int main(int argc,char** argv)
{
	assert(argc==4);
	std::error_code error;
	auto root=fs::absolute(argv[3],error); assert(!error);
	fs::create_directories(root,error); assert(!error);
	fs::copy(argv[1],root/"package",fs::copy_options::recursive|fs::copy_options::overwrite_existing,error); assert(!error);
	fs::copy_file(argv[2],root/"package"/"main.lua",fs::copy_options::overwrite_existing,error); assert(!error);
	char message[512]=""; assert(SDL_Init(0) && PEAssets_Init(message,sizeof(message)));
	snprintf(gSession.userDataRoot,sizeof(gSession.userDataRoot),"%s",(root/"saves").string().c_str());
	assert(Sandbox_OpenPackage((root/"package"/"package.json").string().c_str(),true));
	char entry[256],asset[1024]="";
	assert(PEAssets_PrepareEntry(gSession.package.entry,entry,sizeof(entry),asset,sizeof(asset),message,sizeof(message)));
	auto game=Sandbox_GameInfo();
	assert(PangeaScript_Init(&game)==PANGEA_SCRIPT_OK);
	assert(PangeaScript_SetStartupScript(entry)==PANGEA_SCRIPT_OK && Sandbox_Begin());
	for (int i=0;i<5;i++) assert(Sandbox_Step(1.f/60));
	char* checkpoint=nullptr;
	assert(Sandbox_CaptureSnapshot("{\"portable\":true}",&checkpoint,message,sizeof(message)));
	assert(Sandbox_End());
	PangeaScript_Shutdown(); Sandbox_Clear();
	assert(Sandbox_OpenPackage((root/"package"/"package.json").string().c_str(),true));
	assert(PangeaScript_Init(&game)==PANGEA_SCRIPT_OK);
	assert(PangeaScript_SetStartupScript(entry)==PANGEA_SCRIPT_OK && Sandbox_Begin());
	PangeaScriptObjectHandle old={};
	for (auto& actor:gWorld.actors) if (actor.active) { old=actor.handle; break; }
	PangeaScriptObjectHandle handles[SANDBOX_ACTORS]; int count=0; char* controller=nullptr;
	assert(Sandbox_RestoreSnapshot(checkpoint,strlen(checkpoint),&controller,handles,&count,message,sizeof(message)));
	assert(count>0 && !PangeaScript_ObjectExists(old) && PangeaScript_ObjectExists(handles[0]));
	assert(strstr(controller,"portable")); free(controller); free(checkpoint);
	PangeaScript_Shutdown(); Sandbox_Clear(); PEAssets_Shutdown(); SDL_Quit();
	fs::remove_all(root,error); assert(!error);
	puts("Checkpoint schema validation, portable restore, persistence and stale handles passed");
}
