#include "sandbox.h"
#include "scene_entities.h"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <cstring>

namespace fs=std::filesystem;

static void scene(const fs::path& root,const char* entities)
{
	std::ofstream out(root/"scene.json");
	out<<R"({"version":1,"terrain":{"samplesX":2,"samplesZ":2,"cellsPerChunk":1,"sizeX":100,"sizeZ":100,"chunkSize":100,"heights":[0,0,0,0]},"entities":)"<<entities<<"}";
	assert(out.good());
}

int main(int argc,char** argv)
{
	assert(argc==2);
	std::error_code code; fs::path root=fs::absolute(argv[1],code); assert(!code);
	fs::create_directories(root,code); assert(!code);
	PEPackage package={}; std::snprintf(package.root,sizeof(package.root),"%s",root.string().c_str());
	package.sceneCount=1; std::strcpy(package.scenes[0].path,"scene.json");
	PESceneData data={}; char error[512]={};
	scene(root,R"([{"id":"player","model":"box","position":{"x":10,"y":20,"z":30},"scale":50,"body":{"mode":"dynamic","halfExtents":{"x":1,"y":2,"z":3}}}])");
	assert(PEScene_Load(&package,0,&data,error,sizeof(error)) && data.entityCount==1);
	assert(data.entities[0].scale==50 && data.entities[0].gravity==-980 && data.entities[0].color.r==1);
	PangeaScriptGameInfo game=Sandbox_GameInfo();
	assert(PangeaScript_Init(&game)==PANGEA_SCRIPT_OK);
	assert(Sandbox_SpawnSceneEntities(&data,error,sizeof(error)));
	PangeaScriptObjectHandle handle={}; assert(Sandbox_FindSceneEntity("player",&handle));
	SandboxActor* actor=Sandbox_Actor(handle);
	assert(actor && actor->motion==1 && actor->collision && actor->halfExtents.y==2 && actor->position.z==30);
	actor->active=false; assert(!Sandbox_FindSceneEntity("player",&handle));
	PEScene_Dispose(&data);
	scene(root,R"([{"id":"bad","model":"missing","position":{"x":0,"y":0,"z":0}}])");
	assert(!PEScene_Load(&package,0,&data,error,sizeof(error)));
	scene(root,R"([{"id":"same","model":"box","position":{"x":0,"y":0,"z":0}},{"id":"same","model":"box","position":{"x":0,"y":0,"z":0}}])");
	assert(!PEScene_Load(&package,0,&data,error,sizeof(error)));
	scene(root,R"([{"id":"bad","model":"box","position":{"x":0,"y":0,"z":0},"body":{"mode":"dynamic","halfExtents":{"x":0,"y":2,"z":3}}}])");
	assert(!PEScene_Load(&package,0,&data,error,sizeof(error)));
	PangeaScript_Shutdown(); fs::remove_all(root,code); assert(!code);
	return 0;
}
