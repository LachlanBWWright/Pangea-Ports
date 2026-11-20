#include "sandbox.h"
#include "engine_limits.h"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <iterator>

namespace fs=std::filesystem;

static void ticks(int count)
{
	for (int i=0;i<count;i++) assert(Sandbox_Step(1.f/60));
}

static void action(const char* id)
{
	assert(Sandbox_UIAction(id,gSession.generation,gSession.ui.revision)); ticks(1);
}

static void write(const fs::path& path,const char* content)
{
	std::ofstream file(path); file<<content; assert(file.good());
}

static void lifecycle_retry(const fs::path& root)
{
	write(root/"retry.lua",R"(
local unload,shutdown=0,0
return {
  onLevelUnload=function()
    unload=unload+1
    assert(unload~=1,'unload fails once')
  end,
  onGameShutdown=function()
    shutdown=shutdown+1
    assert(unload==1,'failed teardown was called twice')
    assert(shutdown~=1,'shutdown fails once')
  end,
}
)");
	assert(PangeaScript_SetStartupScript("retry.lua")==PANGEA_SCRIPT_OK);
	assert(Sandbox_Begin());
	assert(!Sandbox_End() && gSession.paused && strstr(gSession.error,"unload fails once"));
	for (const auto& actor:gWorld.actors) assert(!actor.active);
	assert(Sandbox_End());
	assert(Sandbox_End());
	assert(Sandbox_Transition(1) && Sandbox_Step(1.f/60) && !gSession.paused);
	assert(Sandbox_End());
}

static void startup_recovery(const fs::path& root)
{
	write(root/"partial.lua",R"(
local p=require('pangea')
return {
  onGameStart=function()
    assert(p.spawn.scriptedResult('box',{x=0,y=0,z=0},{placement='world'}).ok)
    error('partial initialization failed')
  end,
}
)");
	assert(PangeaScript_SetStartupScript("partial.lua")==PANGEA_SCRIPT_OK);
	assert(!Sandbox_Begin() && gSession.paused);
	assert(PangeaScript_GetRegisteredObjectCount()>0);
	assert(Sandbox_End());
	assert(PangeaScript_GetRegisteredObjectCount()==0);
	for (const auto& actor:gWorld.actors) assert(!actor.active);
	write(root/"recovered.lua","return {}");
	assert(PangeaScript_SetStartupScript("recovered.lua")==PANGEA_SCRIPT_OK);
	assert(Sandbox_Begin() && Sandbox_End());
}

static void model_slots(const fs::path& root)
{
	unsigned char bytes[160]={}; size_t size=20;
	memcpy(bytes,"BG3D",4);
	auto word=[&](uint32_t value) {
		bytes[size++]=value>>24; bytes[size++]=value>>16; bytes[size++]=value>>8; bytes[size++]=value;
	};
	word(3); word(5);
	for (int i=0;i<13;i++) word(i==7 ? 3 : i==8 ? 1 : 0);
	word(6);
	for (int i=0;i<9;i++) word(i==3 || i==7 ? 0x3f800000 : 0);
	word(10); word(0); word(1); word(2); word(4); word(11);
	fs::path path=root/"slots.bg3d";
	std::ofstream file(path,std::ios::binary); file.write(reinterpret_cast<const char*>(bytes),size); file.close();
	char error[256]={}; int first,second,reused;
	assert(Sandbox_LoadModel(path.string().c_str(),&first,error,sizeof(error)));
	assert(Sandbox_LoadModel(path.string().c_str(),&second,error,sizeof(error)));
	assert(first==0 && second==1 && gWorld.previewModel==second);
	size_t actual=gWorld.models[second].allocatedBytes;
	assert(Sandbox_ReleaseModel(first,error,sizeof(error)));
	// Exercise the accounting boundary without allocating 128 MiB of fixture data.
	gWorld.models[second].allocatedBytes=128*1024*1024-actual;
	assert(Sandbox_LoadModel(path.string().c_str(),&reused,error,sizeof(error)));
	gWorld.models[second].allocatedBytes=actual;
	assert(reused==first && gWorld.previewModel==first);
	assert(Sandbox_ReleaseModel(first,error,sizeof(error)) && gWorld.previewModel==-1);
	assert(Sandbox_ReleaseModel(second,error,sizeof(error)));
}

int main(int argc,char** argv)
{
	assert(argc==3);
	std::error_code code;
	fs::path root=fs::absolute(argv[2],code),original=fs::current_path(code);
	assert(!code);
	fs::create_directories(root,code); assert(!code);
	fs::copy(argv[1],root/"working",fs::copy_options::recursive|fs::copy_options::overwrite_existing,code); assert(!code);
	fs::copy(argv[1],root/"broken",fs::copy_options::recursive|fs::copy_options::overwrite_existing,code); assert(!code);
	char error[512]={0}; assert(SDL_Init(0) && PEAssets_Init(error,sizeof(error)));
	model_slots(root);
	SDL_strlcpy(gSession.userDataRoot,(root/"userdata").string().c_str(),sizeof(gSession.userDataRoot));
	assert(Sandbox_OpenPackage((root/"working"/"package.json").string().c_str(),true));
	std::ifstream manifestInput(root/"working"/"package.json");
	std::string manifestText((std::istreambuf_iterator<char>(manifestInput)),std::istreambuf_iterator<char>());
	manifestInput.close();
	PEPackage checked={};
	std::string badID=manifestText;
	size_t idPosition=badID.find("pangea.workshop"); assert(idPosition!=std::string::npos);
	badID.replace(idPosition,strlen("pangea.workshop"),"..");
	write(root/"broken"/"package.json",badID.c_str());
	assert(!PEPackage_Load((root/"broken"/"package.json").string().c_str(),&checked,error,sizeof(error)));
	std::string deep=manifestText;
	size_t end=deep.find_last_of('}'); assert(end!=std::string::npos);
	deep.insert(end,",\"unknown\":"+std::string(64,'[')+"0"+std::string(64,']'));
	write(root/"broken"/"package.json",deep.c_str()); error[0]=0;
	assert(!PEPackage_Load((root/"broken"/"package.json").string().c_str(),&checked,error,sizeof(error)));
	write(root/"broken"/"package.json",manifestText.c_str());
	char entry[256],asset[1024]="";
	assert(PEAssets_PrepareEntry(gSession.package.entry,entry,sizeof(entry),asset,sizeof(asset),error,sizeof(error)));
	PangeaScriptGameInfo game=Sandbox_GameInfo();
	assert(PangeaScript_Init(&game)==PANGEA_SCRIPT_OK && PangeaScript_SetStartupScript(entry)==PANGEA_SCRIPT_OK && Sandbox_Begin());
	ticks(5); assert(gSession.currentScene==0 && gSession.ui.modal);
	gWorld.keys[SDL_SCANCODE_W]=true;
	SDL_Event release={}; release.type=SDL_EVENT_KEY_UP; release.key.scancode=SDL_SCANCODE_W;
	assert(Sandbox_UIInput(&release));
	assert(!gWorld.keys[SDL_SCANCODE_W]);
	SandboxUI savedUI=gSession.ui;
	assert(!Sandbox_UIAction("unknown",gSession.generation,gSession.ui.revision));
	gSession.ui.nodes[1].disabled=true;
	assert(!Sandbox_UIAction("play",gSession.generation,gSession.ui.revision));
	gSession.ui=savedUI;
	for (int i=0;i<SANDBOX_UI_EVENTS;i++) assert(Sandbox_UIAction("play",gSession.generation,gSession.ui.revision));
	assert(!Sandbox_UIAction("play",gSession.generation,gSession.ui.revision)); gSession.actionCount=0;
	gSession.ui.count=SANDBOX_UI_NODES;
	for (int i=0;i<SANDBOX_UI_NODES;i++)
	{
		gSession.ui.nodes[i]={};
		SDL_snprintf(gSession.ui.nodes[i].id,sizeof(gSession.ui.nodes[i].id),"row%d",i);
		memset(gSession.ui.nodes[i].text,1,sizeof(gSession.ui.nodes[i].text)-1);
	}
	assert(strlen(Sandbox_UIJSON())>32768); gSession.ui=savedUI;
	uint32_t menuGeneration=gSession.generation,menuRevision=gSession.ui.revision;
	action("play"); assert(gSession.currentScene==1 && !gSession.ui.modal);
	assert(!Sandbox_UIAction("home",menuGeneration,menuRevision));
	SandboxActor* hero=nullptr;
	for (auto& actor:gWorld.actors) if (actor.active && actor.motion==1) hero=&actor;
	assert(hero); PangeaScriptObjectHandle handle=hero->handle;
	ticks(100); assert(hero->grounded && std::abs(hero->position.y-24)<.05);
	gWorld.keys[SDL_SCANCODE_D]=true; ticks(160); gWorld.keys[SDL_SCANCODE_D]=false;
	assert(hero->position.x>380 && hero->position.x<382.1);
	float height=hero->position.y,x=hero->position.x;
	assert(PETerrain_Retessellate(&gWorld.terrain,32,error,sizeof(error))); ticks(3);
	assert(std::abs(hero->position.y-height)<.01 && hero->position.x==x);
	action("pause"); assert(gSession.physicsPaused && gSession.ui.modal);
	double time=gSession.levelTime; ticks(30); assert(gSession.levelTime==time);
	action("resume"); assert(!gSession.physicsPaused);
	uint32_t generation=gSession.generation;
	fs::path brokenScene=root/"working"/"scenes"/"results.json";
	write(brokenScene,"{bad}");
	assert(Sandbox_Transition(2)); ticks(1);
	assert(gSession.currentScene==1 && gSession.generation==generation && PangeaScript_ObjectExists(handle));
	assert(gSession.error[0]);
	fs::copy_file(fs::path(argv[1])/"scenes"/"results.json",brokenScene,fs::copy_options::overwrite_existing,code); assert(!code);
	write(root/"broken"/"main.lua","return {");
	assert(Sandbox_ConfigureLimits(512,32,256u*1024u*1024u,error,sizeof(error)));
	PEPackageScriptBudgets expandedScriptBudgets=Sandbox_ScriptBudgetsInfo();
	expandedScriptBudgets.eventInstructions=200000;
	assert(Sandbox_StageScriptBudgets(expandedScriptBudgets,error,sizeof(error)));
	PangeaScriptObjectHandle highSlot={0};
	for (int i=0;i<300;i++) assert(Sandbox_Spawn("box",10000,10000,i,&highSlot)==PANGEA_SCRIPT_OK);
	assert(highSlot.id>256);
	assert(!Sandbox_OpenPackage((root/"broken"/"package.json").string().c_str(),false));
	assert(gSession.currentScene==1 && PangeaScript_ObjectExists(handle) && gSession.generation==generation);
	assert(Sandbox_LimitsActors()==512 && Sandbox_LimitsModels()==32 && PangeaScript_ObjectExists(highSlot));
	assert(Sandbox_ScriptBudgetsInfo().eventInstructions==200000);
	assert(Sandbox_OpenPackage((root/"working"/"package.json").string().c_str(),false));
	assert(gSession.currentScene==1 && !PangeaScript_ObjectExists(handle));
	assert(Sandbox_LimitsActors()==256 && Sandbox_LimitsModels()==16 && !PangeaScript_ObjectExists(highSlot));
	assert(Sandbox_ScriptBudgetsInfo().eventInstructions==100000);
	hero=nullptr; for (auto& actor:gWorld.actors) if (actor.active && actor.motion==1) hero=&actor;
	assert(hero);
	assert(Sandbox_Transition(2));
	ticks(1); assert(gSession.currentScene==2 && gSession.ui.modal);
	action("home"); assert(gSession.currentScene==0);
	assert(Sandbox_End());
	lifecycle_retry(root/"working");
	startup_recovery(root/"working");
	PangeaScript_Shutdown(); Sandbox_Clear(); PEAssets_Shutdown(); SDL_Quit();
	fs::current_path(original,code); assert(!code); fs::remove_all(root,code); assert(!code);
	puts("Package, UI, pause, collision, rollback, reload, stale generation and scene completion passed");
	return 0;
}
