#include "collision_state.h"
#include <assert.h>
#include <math.h>
#include <string.h>

static SandboxActor* actor(float x,float y,float z)
{
	PangeaScriptObjectHandle handle;
	assert(Sandbox_Spawn("box",x,y,z,&handle)==PANGEA_SCRIPT_OK);
	SandboxActor* out=Sandbox_Actor(handle); assert(out);
	out->collision=true; out->halfExtents=(PEVector){1,1,1}; out->customBounds=true;
	out->collisionMask=1; out->groundThreshold=.5f; return out;
}
static void events(void)
{
	Sandbox_CollisionReset(); unsigned mask;
	assert(Sandbox_DefineCollisionLayer("players",3));
	assert(Sandbox_CollisionLayer("players",&mask) && mask==8);
	assert(!Sandbox_DefineCollisionLayer("players",4));
	assert(!Sandbox_DefineCollisionLayer("enemies",3));
	assert(!Sandbox_DefineCollisionLayer("solid",2));
	SandboxCollisionLayers layers; Sandbox_CollisionCapture(&layers);
	Sandbox_CollisionReset(); assert(!Sandbox_CollisionLayer("players",&mask));
	assert(Sandbox_CollisionRestore(&layers) && Sandbox_CollisionLayer("players",&mask) && mask==8);
	layers.names[3][0]='!'; assert(!Sandbox_CollisionRestore(&layers));
	assert(Sandbox_CollisionLayer("players",&mask) && mask==8);
	SandboxActor* sensor=actor(0,0,0); sensor->sensor=true; sensor->layer=2; sensor->collisionMask=8; sensor->motion=2;
	SandboxActor* moving=actor(-100,0,0); moving->layer=8; moving->velocity.x=1000;
	Sandbox_Physics(.2f);
	SandboxContact contacts[16]; unsigned dropped;
	int count=Sandbox_Contacts(contacts,16,&dropped);
	assert(count==1 && !dropped && contacts[0].sensor && contacts[0].phase==0);
	Sandbox_Physics(.2f); count=Sandbox_Contacts(contacts,16,&dropped);
	assert(count==1 && contacts[0].phase==2);
	assert(PangeaScript_DeleteObject(sensor->handle) && PangeaScript_DeleteObject(moving->handle));
}
static void phases(void)
{
	Sandbox_CollisionReset(); SandboxContact output[2]; unsigned dropped;
	PangeaScriptObjectHandle a={1,1},b={2,1};
	for (int i=0;i<2;i++)
	{
		Sandbox_ContactBegin(); Sandbox_ContactRecord(a,b,(PEVector){0,1,0},true);
		Sandbox_ContactRecord(b,a,(PEVector){0,-1,0},true); Sandbox_ContactEnd();
		assert(Sandbox_Contacts(output,2,&dropped)==1 && !dropped && output[0].phase==i);
	}
	Sandbox_ContactBegin(); Sandbox_ContactEnd();
	assert(Sandbox_Contacts(output,2,&dropped)==1 && output[0].phase==2);
	for (int i=0;i<1100;i++)
	{
		Sandbox_ContactBegin(); Sandbox_ContactRecord(a,b,(PEVector){0},true); Sandbox_ContactEnd();
	}
	assert(Sandbox_Contacts(output,2,&dropped)==2 && dropped>1000);
}
static void platform(void)
{
	Sandbox_CollisionReset();
	SandboxActor* rider=actor(0,2.01f,0); rider->motion=1; rider->gravity=-100;
	SandboxActor* platform=actor(0,0,0); platform->halfExtents=(PEVector){10,1,10}; platform->motion=0; platform->velocity.x=20;
	Sandbox_Physics(.02f); assert(rider->grounded && rider->groundObject.id==platform->handle.id);
	float old=rider->position.x;
	Sandbox_Physics(.02f); assert(fabsf(rider->position.x-old-.4f)<.001f);
	platform->velocity=(PEVector){0,20,0};
	for (int i=0;i<10;i++)
	{
		Sandbox_Physics(.02f);
		assert(rider->grounded && fabsf(rider->position.y-platform->position.y-2)<.005f);
	}
	assert(PangeaScript_DeleteObject(platform->handle) && PangeaScript_DeleteObject(rider->handle));
}
static void response(void)
{
	Sandbox_CollisionReset();
	SandboxActor* wall=actor(0,0,0); wall->motion=2; wall->halfExtents=(PEVector){1,100,100};
	SandboxActor* moving=actor(-100,0,0); moving->motion=1; moving->velocity.x=10000; moving->restitution=1;
	Sandbox_Physics(.02f); assert(moving->position.x<-1.99f && moving->velocity.x<-9999);
	assert(PangeaScript_DeleteObject(wall->handle) && PangeaScript_DeleteObject(moving->handle));
}
static void terrain_masks(void)
{
	PETerrainConfig config={.samplesX=2,.samplesZ=2,.sizeX=100,.sizeZ=100,.chunkSize=100,.cellsPerChunk=1,.color={1,1,1,1}};
	float heights[4]={0}; char error[256];
	assert(PETerrain_Create(&config,heights,&gWorld.terrain,error,sizeof(error)));
	SandboxActor* moving=actor(25,10,25); moving->motion=1; moving->collisionMask=9; moving->velocity.y=-1000;
	Sandbox_Physics(.02f); assert(moving->grounded && fabsf(moving->position.y-1)<.005f);
	assert(PangeaScript_DeleteObject(moving->handle)); PETerrain_Dispose(&gWorld.terrain);
}
int main(int argc,char** argv)
{
	assert(SDL_Init(0)); PangeaScriptGameInfo game=Sandbox_GameInfo(); assert(PangeaScript_Init(&game)==PANGEA_SCRIPT_OK);
	events(); phases(); platform(); response(); terrain_masks();
	if (argc>1)
	{
		Sandbox_CollisionReset();
		char entry[256],asset[1024],error[512];
		assert(PEAssets_PrepareEntry(argv[1],entry,sizeof(entry),asset,sizeof(asset),error,sizeof(error)));
		assert(PangeaScript_SetStartupScript(entry)==PANGEA_SCRIPT_OK && Sandbox_Begin());
		assert(Sandbox_Step(.02f) && Sandbox_Step(.02f) && Sandbox_Step(.02f)); assert(Sandbox_End());
	}
	Sandbox_Clear(); PangeaScript_Shutdown(); SDL_Quit(); return 0;
}
