#include "snapshot_extensions.h"
#include "snapshot_geometry.h"
#include "engine_limits.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>

int main(int argc,char** argv)
{
 assert(argc==3); namespace fs=std::filesystem;
 std::error_code code; auto root=fs::absolute(argv[2],code); assert(!code);
 fs::create_directories(root,code); assert(!code);
 fs::copy(argv[1],root/"package",fs::copy_options::recursive|fs::copy_options::overwrite_existing,code); assert(!code);
 { std::ofstream source(root/"package"/"main.lua"); source<<"return {}"; assert(source.good()); }
 char error[512]="",entry[256],asset[1024]="";
 assert(SDL_Init(0) && PEAssets_Init(error,sizeof(error)));
 assert(Sandbox_OpenPackage((root/"package"/"package.json").string().c_str(),true));
 assert(PEAssets_PrepareEntry(gSession.package.entry,entry,sizeof(entry),asset,sizeof(asset),error,sizeof(error)));
 auto game=Sandbox_GameInfo(); assert(PangeaScript_Init(&game)==PANGEA_SCRIPT_OK);
 assert(PangeaScript_SetStartupScript(entry)==PANGEA_SCRIPT_OK && Sandbox_Begin());
 PangeaScriptObjectHandle a,b;
 assert(Sandbox_Spawn("box",4,8,12,&a)==PANGEA_SCRIPT_OK && Sandbox_Spawn("box",20,30,40,&b)==PANGEA_SCRIPT_OK);
 auto* actor=Sandbox_Actor(a); actor->sensor=true; actor->collisionMask=12; actor->layer=4;
 actor->vectorGravity=true; actor->gravityVector={1,-2,3}; actor->groundUp={1,0,0};
 actor->restitution=.75f; actor->friction=.25f; actor->groundThreshold=.8f;
 assert(Sandbox_DefineCollisionLayer("player",2));
 assert(Sandbox_SetTransform(actor,{4,8,12},{0,0,0},{2,3,4}));
 assert(Sandbox_Attach(Sandbox_Actor(b),actor,-1,{5,0,0},{0,0,0},{1,2,1}));
 PEModel geometry={}; assert(PEModel_Init(&geometry)); geometry.materialCount=1;
 geometry.materials[0].color={.2f,.4f,.8f,1}; geometry.materials[0].scaleU=1; geometry.materials[0].scaleV=1;
 auto* mesh=PEModel_AddMesh(&geometry,3,1); assert(mesh);
 mesh->group=0; mesh->material=0; mesh->layerCount=1; mesh->materials[0]=0; mesh->uvCount=1;
 mesh->vertices[1].position.x=3; mesh->vertices[2].position.z=5;
 mesh->indices[1]=1; mesh->indices[2]=2; assert(PEModel_Validate(&geometry));
 int modelSlot; assert(Sandbox_InstallModel(&geometry,&modelSlot,error,sizeof(error)));
 char modelID[64]; Sandbox_ModelID(modelSlot,0,modelID,sizeof(modelID)); PangeaScriptObjectHandle triangle;
 assert(Sandbox_Spawn(modelID,100,200,300,&triangle)==PANGEA_SCRIPT_OK);
 gSandboxViews[0].up={1,0,0}; gSandboxViews[0].camera={0,0,100}; gSandboxViews[0].target={0,0,0};
 gSandboxViews[0].fov=175; gWorld.fov=175;
 gSandboxViews[1]=gSandboxViews[0]; gSandboxViews[1].enabled=true; gSandboxViews[1].width=.5f;
 gSandboxEnvironment.fogEnabled=true; gSandboxEnvironment.fogStart=12; gSandboxEnvironment.fogEnd=140;
 std::vector<uint8_t> splits(static_cast<size_t>(gWorld.terrain.config.samplesX-1)*(gWorld.terrain.config.samplesZ-1),1);
 assert(PETerrain_SetSplits(&gWorld.terrain,splits.data(),splits.size(),error,sizeof(error)));
 char* captured=nullptr; assert(Sandbox_CaptureSnapshot("{}",&captured,error,sizeof(error)));
 auto json=SnapshotJSON::parse(captured,nullptr,false); assert(!json.is_discarded());
 auto invalid=json; invalid["extensions"]["transforms"][0]["attached"]=true;
 invalid["extensions"]["transforms"][0]["parent"]=b.id;
 invalid["extensions"]["transforms"][0]["parentGeneration"]=b.generation;
 auto text=invalid.dump(); char* state=nullptr; int count=0; PangeaScriptObjectHandle handles[SANDBOX_ACTORS];
 assert(!Sandbox_RestoreSnapshot(text.data(),text.size(),&state,handles,&count,error,sizeof(error)));
 assert(PangeaScript_ObjectExists(a) && Sandbox_Actor(a)->collisionMask==12);
 error[0]=0;
 assert(Sandbox_RestoreSnapshot(captured,strlen(captured),&state,handles,&count,error,sizeof(error)));
 assert(count==3 && !PangeaScript_ObjectExists(a)); actor=Sandbox_Actor(handles[0]);
 assert(actor->sensor && actor->vectorGravity && actor->gravityVector.z==3 && actor->groundUp.x==1);
 assert(actor->collisionMask==12 && actor->layer==4 && actor->restitution==.75f && actor->friction==.25f && actor->groundThreshold==.8f);
 assert(Sandbox_IsAttached(Sandbox_Actor(handles[1])));
 float matrix[16]; assert(Sandbox_ActorWorldMatrix(actor,matrix) && matrix[0]==2 && matrix[5]==3 && matrix[10]==4);
 assert(gSandboxViews[0].fov==175 && gSandboxViews[1].enabled && gSandboxViews[1].width==.5f);
 assert(gSandboxEnvironment.fogEnabled && gSandboxEnvironment.fogEnd==140);
 unsigned mask; assert(Sandbox_CollisionLayer("player",&mask) && mask==4);
 assert(gWorld.terrain.splits && gWorld.terrain.splits[0]==1);
 auto* restoredMesh=Sandbox_Actor(handles[2]); assert(restoredMesh && restoredMesh->model>=0);
 assert(!strcmp(gWorld.modelPaths[restoredMesh->model],"@mesh"));
 assert(gWorld.models[restoredMesh->model].meshes[0].vertices[2].position.z==5);
 assert(gWorld.models[restoredMesh->model].materials[0].color.b==.8f);
 free(captured); free(state);
 assert(Sandbox_End()); PangeaScript_Shutdown(); Sandbox_Clear(); PEAssets_Shutdown(); SDL_Quit();
 fs::remove_all(root,code); assert(!code);
 puts("Portable engine extensions preserve body settings, transforms, views, environment, layers and terrain topology; invalid cycles leave live state intact");
}
