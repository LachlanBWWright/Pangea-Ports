#include "mesh_collision.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

static void near(float actual,float expected)
{
	assert(fabsf(actual-expected)<.0002f);
}

static SandboxActor* spawn(int group)
{
	char id[128]; Sandbox_ModelID(0,group,id,sizeof(id));
	PangeaScriptObjectHandle handle={0};
	assert(Sandbox_Spawn(id,0,0,0,&handle)==PANGEA_SCRIPT_OK);
	SandboxActor* actor=Sandbox_Actor(handle);
	assert(actor && Sandbox_MeshColliderConfigure(actor,true));
	return actor;
}

static PangeaScriptCollisionHit sweep(SandboxActor* actor,PangeaScriptVector3 origin,PangeaScriptVector3 delta)
{
	PangeaScriptBounds bounds={{origin.x-1,origin.y-1,origin.z-1},{origin.x+1,origin.y+1,origin.z+1}};
	PangeaScriptCollisionHit hit={0};
	assert(PangeaScript_SweepBoxResult(&bounds,&delta,"solid",(PangeaScriptObjectHandle){0},&hit)==PANGEA_SCRIPT_OK);
	assert(hit.surface==PANGEA_SCRIPT_SURFACE_OBJECT && hit.object.id==actor->handle.id);
	return hit;
}

static void geometry(void)
{
	PEModel* model=&gWorld.models[0]; assert(PEModel_Init(model));
	for (int group=0;group<2;group++)
	{
		PEMesh* mesh=PEModel_AddMesh(model,4,2); assert(mesh); mesh->group=group;
		mesh->vertices[0].position=(PEVector){-100,group*50,-100};
		mesh->vertices[1].position=(PEVector){100,group*50,-100};
		mesh->vertices[2].position=(PEVector){100,group*50,100};
		mesh->vertices[3].position=(PEVector){-100,group*50,100};
		uint32_t indices[]={0,2,1,0,3,2};
		for (int i=0;i<6;i++) mesh->indices[i]=indices[i];
	}
	assert(PEModel_Validate(model)); gWorld.modelCount=1; gWorld.modelVersions[0]=7;
	SandboxActor* actor=spawn(0);
	assert(Sandbox_MeshColliderConfigure(actor,false) && !Sandbox_UsesMeshGeometry(actor->handle));
	assert(Sandbox_MeshColliderConfigure(actor,true) && Sandbox_UsesMeshGeometry(actor->handle));
	PangeaScriptCollisionHit hit=sweep(actor,(PangeaScriptVector3){0,100,0},(PangeaScriptVector3){0,-10000,0});
	near(hit.fraction,.0099f); near(hit.normal.y,1);
	for (int i=0;i<50;i++)
	{
		hit=sweep(actor,(PangeaScriptVector3){0,100,0},(PangeaScriptVector3){0,-10000,0});
		near(hit.fraction,.0099f); near(hit.normal.y,1);
	}
	actor->rotation.z=.78539816339f;
	hit=sweep(actor,(PangeaScriptVector3){0,100,0},(PangeaScriptVector3){0,-200,0});
	near(hit.normal.x,-.70710678f); near(hit.normal.y,.70710678f); near(hit.position.y,2);
	actor->rotation.z=1.57079632679f;
	hit=sweep(actor,(PangeaScriptVector3){100,0,0},(PangeaScriptVector3){-10000,0,0});
	near(hit.normal.x,1); near(hit.fraction,.0099f);
	actor->rotation=(PEVector){0}; actor->position=(PEVector){40,30,20}; actor->scale=2;
	hit=sweep(actor,(PangeaScriptVector3){40,130,20},(PangeaScriptVector3){0,-1000,0});
	near(hit.position.y,31);
	actor->scale=-2;
	hit=sweep(actor,(PangeaScriptVector3){40,130,20},(PangeaScriptVector3){0,-1000,0});
	near(hit.position.y,31);
	actor->layer=2;
	PangeaScriptVector3 from={40,130,20},to={40,-100,20};
	assert(PangeaScript_RaycastResult(&from,&to,"solid",(PangeaScriptObjectHandle){0},&hit)==PANGEA_SCRIPT_OK && !hit.surface);
	assert(PangeaScript_RaycastResult(&from,&to,"sensor",(PangeaScriptObjectHandle){0},&hit)==PANGEA_SCRIPT_OK && hit.surface);
	assert(PangeaScript_RaycastResult(&from,&to,"all",actor->handle,&hit)==PANGEA_SCRIPT_OK && !hit.surface);
	actor->enabled=false;
	assert(PangeaScript_RaycastResult(&from,&to,"all",(PangeaScriptObjectHandle){0},&hit)==PANGEA_SCRIPT_OK && !hit.surface);
	actor->enabled=true;
	PangeaScriptObjectHandle stale=actor->handle;
	actor->collisionModelVersion=6;
	PangeaScriptBounds broad={{-1000,-1000,-1000},{1000,1000,1000}};
	PangeaScriptVector3 delta={0,-230,0};
	assert(Sandbox_MeshQuery(stale,&broad,&from,&delta,NULL,&hit)==PANGEA_SCRIPT_BAD_ARGUMENT);
	actor->collisionModelVersion=7;
	char error[256]={0}; assert(!Sandbox_ReleaseModel(0,error,sizeof(error)));
	assert(PangeaScript_DeleteObject(stale));
	assert(!Sandbox_UsesMeshGeometry(stale));
	assert(Sandbox_ReleaseModel(0,error,sizeof(error)));
	assert(Sandbox_MeshQuery(stale,&broad,&from,&delta,NULL,&hit)==PANGEA_SCRIPT_BAD_ARGUMENT);
	PangeaScriptObjectHandle replacement={0};
	assert(Sandbox_Spawn("box",0,0,0,&replacement)==PANGEA_SCRIPT_OK);
	assert(!Sandbox_MeshColliderConfigure(Sandbox_Actor(replacement),true));
	assert(!Sandbox_UsesMeshGeometry(stale));
	assert(Sandbox_MeshQuery(stale,&broad,&from,&delta,NULL,&hit)==PANGEA_SCRIPT_BAD_ARGUMENT);
	assert(PangeaScript_DeleteObject(replacement));
}

static void real_asset(const char* path)
{
	int index=-1; char error[256]={0};
	assert(Sandbox_LoadModel(path,&index,error,sizeof(error)) && index==0);
	int tested=0;
	for (int group=0;group<PE_MAX_MESHES;group++)
	{
		PEVector min,max;
		if (!PEModel_GroupBounds(&gWorld.models[0],group,&min,&max)) continue;
		SandboxActor* actor=spawn(group);
		PangeaScriptVector3 from={(min.x+max.x)/2,max.y+100,(min.z+max.z)/2},delta={0,min.y-max.y-200,0};
		PangeaScriptBounds broad={{min.x-1,min.y-1,min.z-1},{max.x+1,max.y+101,max.z+1}};
		PangeaScriptCollisionHit hit={0};
		assert(Sandbox_MeshQuery(actor->handle,&broad,&from,&delta,NULL,&hit)==PANGEA_SCRIPT_OK);
		assert(PangeaScript_DeleteObject(actor->handle)); tested++;
	}
	assert(tested>0 && Sandbox_ReleaseModel(0,error,sizeof(error)));
	printf("Mesh collision tested %d groups: %s\n",tested,path);
}

static void triangle_budget(void)
{
	PEModel* model=&gWorld.models[0]; assert(PEModel_Init(model));
	PEMesh* mesh=PEModel_AddMesh(model,3,SANDBOX_COLLISION_TRIANGLES/2+1); assert(mesh);
	mesh->vertices[0].position=(PEVector){-10,0,-10};
	mesh->vertices[1].position=(PEVector){10,0,-10};
	mesh->vertices[2].position=(PEVector){0,0,10};
	for (uint32_t i=0;i<mesh->indexCount;i++) mesh->indices[i]=i%3;
	assert(PEModel_Validate(model)); gWorld.modelCount=1; gWorld.modelVersions[0]=8;
	SandboxActor* first=spawn(0);
	char id[128]; Sandbox_ModelID(0,0,id,sizeof(id));
	PangeaScriptObjectHandle second={0}; assert(Sandbox_Spawn(id,0,0,0,&second)==PANGEA_SCRIPT_OK);
	SandboxActor* actor=Sandbox_Actor(second);
	assert(actor && !Sandbox_MeshColliderConfigure(actor,true) && !actor->meshCollision);
	assert(Sandbox_MeshColliderConfigure(first,false));
	assert(Sandbox_MeshColliderConfigure(actor,true));
	assert(PangeaScript_DeleteObject(first->handle) && PangeaScript_DeleteObject(second));
	char error[128]={0}; assert(Sandbox_ReleaseModel(0,error,sizeof(error)));
}

int main(int argc,char** argv)
{
	char error[256]={0}; assert(SDL_Init(0) && PEAssets_Init(error,sizeof(error)));
	PangeaScriptGameInfo game=Sandbox_GameInfo(); assert(PangeaScript_Init(&game)==PANGEA_SCRIPT_OK);
	geometry(); triangle_budget();
	for (int i=1;i<argc;i++) real_asset(argv[i]);
	Sandbox_Clear(); PangeaScript_Shutdown(); PEAssets_Shutdown(); SDL_Quit();
	return 0;
}
