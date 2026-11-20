#include "query_shapes.h"
#include "mesh_collision.h"
#include <assert.h>
#include <math.h>

static PangeaScriptCollisionHit query(PangeaScriptVector3 a,PangeaScriptVector3 b,float radius,PangeaScriptVector3 delta,unsigned mask,PangeaScriptObjectHandle ignore)
{
 PangeaScriptCollisionHit hit;
 assert(Sandbox_QueryCapsule(a,b,radius,delta,mask,ignore,&hit)==PANGEA_SCRIPT_OK);
 return hit;
}
static void boxes(void)
{
 PangeaScriptObjectHandle handle;
 assert(Sandbox_Spawn("box",0,0,0,&handle)==PANGEA_SCRIPT_OK);
 SandboxActor* actor=Sandbox_Actor(handle); assert(actor);
 actor->halfExtents=(PEVector){1,1,1}; actor->customBounds=true; actor->collision=true; actor->layer=2;
 PangeaScriptVector3 zero={0},corner={1.8f,1.8f,0};
 assert(!query(corner,corner,1,zero,2,(PangeaScriptObjectHandle){0}).surface);
 PangeaScriptVector3 tangent={2,0,0};
 assert(query(tangent,tangent,1,zero,2,(PangeaScriptObjectHandle){0}).surface);
 PangeaScriptVector3 from={-10000,0,0},delta={20000,0,0};
 PangeaScriptCollisionHit hit=query(from,from,1,delta,2,(PangeaScriptObjectHandle){0});
 assert(hit.surface&&fabsf(hit.fraction-.4999f)<.000001f&&hit.normal.x<-.999f);
 assert(!query(from,from,1,delta,1,(PangeaScriptObjectHandle){0}).surface);
 assert(!query(from,from,1,delta,2,handle).surface);
 assert(query(zero,zero,.5f,zero,2,(PangeaScriptObjectHandle){0}).surface);
 PangeaScriptVector3 a={-3,1.8f,0},b={3,1.8f,0};
 assert(query(a,b,1,zero,2,(PangeaScriptObjectHandle){0}).surface);
 a.y=b.y=2.1f;
 assert(!query(a,b,1,zero,2,(PangeaScriptObjectHandle){0}).surface);
 assert(Sandbox_QueryCapsule(zero,zero,-1,zero,2,handle,&hit)==PANGEA_SCRIPT_BAD_ARGUMENT);
 assert(Sandbox_QueryCapsule((PangeaScriptVector3){NAN,0,0},zero,1,zero,2,handle,&hit)==PANGEA_SCRIPT_BAD_ARGUMENT);
 assert(PangeaScript_DeleteObject(handle));
}
static void meshes(void)
{
 PEModel* model=&gWorld.models[0]; assert(PEModel_Init(model));
 PEMesh* mesh=PEModel_AddMesh(model,3,1); assert(mesh);
 mesh->vertices[0].position=(PEVector){-100,0,-100};
 mesh->vertices[1].position=(PEVector){100,0,-100};
 mesh->vertices[2].position=(PEVector){0,0,100};
 mesh->indices[0]=0; mesh->indices[1]=2; mesh->indices[2]=1;
 assert(PEModel_Validate(model)); gWorld.modelCount=1; gWorld.modelVersions[0]=1;
 char id[128]; Sandbox_ModelID(0,0,id,sizeof(id)); PangeaScriptObjectHandle handle;
 assert(Sandbox_Spawn(id,0,0,0,&handle)==PANGEA_SCRIPT_OK);
 SandboxActor* actor=Sandbox_Actor(handle); assert(Sandbox_MeshColliderConfigure(actor,true));
 actor->rotation.z=.78539816339f;
 PangeaScriptVector3 center={0,100,0},delta={0,-200,0};
 PangeaScriptCollisionHit hit=query(center,center,1,delta,65535,(PangeaScriptObjectHandle){0});
 assert(hit.surface&&fabsf(hit.fraction-(100-sqrtf(2))/200)<.00001f);
 assert(fabsf(hit.normal.x+.70710678f)<.0001f&&fabsf(hit.normal.y-.70710678f)<.0001f);
 assert(PangeaScript_DeleteObject(handle)); char error[128]; assert(Sandbox_ReleaseModel(0,error,sizeof(error)));
}
static void terrain(void)
{
 PETerrainConfig config={.samplesX=2,.samplesZ=2,.sizeX=100,.sizeZ=100,.chunkSize=100,.cellsPerChunk=2,.color={1,1,1,1}};
 float heights[]={0,100,0,100}; char error[256];
 assert(PETerrain_Create(&config,heights,&gWorld.terrain,error,sizeof(error)));
 PangeaScriptVector3 center={50,100,50},delta={0,-200,0};
 PangeaScriptCollisionHit hit=query(center,center,1,delta,1,(PangeaScriptObjectHandle){0});
 assert(hit.surface==PANGEA_SCRIPT_SURFACE_TERRAIN&&fabsf(hit.fraction-(50-sqrtf(2))/200)<.00001f);
 assert(fabsf(hit.normal.x+.70710678f)<.0001f&&fabsf(hit.normal.y-.70710678f)<.0001f);
 assert(!query(center,center,1,delta,2,(PangeaScriptObjectHandle){0}).surface);
}
int main(void)
{
 char error[256]; assert(SDL_Init(0)&&PEAssets_Init(error,sizeof(error)));
 PangeaScriptGameInfo info=Sandbox_GameInfo(); assert(PangeaScript_Init(&info)==PANGEA_SCRIPT_OK);
 boxes(); meshes(); terrain(); Sandbox_Clear(); PangeaScript_Shutdown(); PEAssets_Shutdown(); SDL_Quit(); return 0;
}
