#pragma once
#include "pangea_engine.h"
#include "pangea_package.h"
#include "ui.h"
#include "pangea_script_backend.h"
#include <SDL3/SDL.h>

enum { SANDBOX_ACTORS=2048, SANDBOX_MODELS=128 };
typedef struct
{
	bool active,enabled,collision,grounded,customBounds;
	bool meshCollision;
	bool unlit;
	uint32_t collisionModelVersion;
	char sceneEntityID[64];
	PangeaScriptObjectHandle handle;
	PEVector position,velocity,rotation,visualOffset;
	float scale,health;
	float gravity;
	unsigned int layer;
	int motion;
	PEVector halfExtents,contactNormal;
	PEVector gravityVector,groundUp,platformDelta;
	float restitution,friction,groundThreshold;
	unsigned int collisionMask;
	bool vectorGravity,sensor;
	PangeaScriptObjectHandle groundObject;
	PEColor color;
	int model,group;
} SandboxActor;
typedef struct
{
	PETerrain terrain;
	PEModel models[SANDBOX_MODELS];
	uint32_t modelVersions[SANDBOX_MODELS];
	char modelPaths[SANDBOX_MODELS][1024];
	int modelCount;
	int previewModel;
	SandboxActor actors[SANDBOX_ACTORS];
	PEVector camera,target;
	float fov;
	bool keys[SDL_SCANCODE_COUNT];
	SDL_Window* window;
	char title[256],assetPath[1024];
} SandboxWorld;

typedef struct
{
	SandboxWorld world;
	PEPackage package;
	PESceneData scene;
	bool packaged,paused,physicsPaused;
	int currentScene,pendingScene;
	uint32_t generation,levelFrame;
	double levelTime;
	char error[512],assetNames[SANDBOX_MODELS][64];
	char userDataRoot[1024];
	SandboxUI ui;
	SandboxUIAction actions[SANDBOX_UI_EVENTS];
	int actionCount;
} SandboxSession;

#ifdef __cplusplus
extern "C" {
#endif
extern SandboxSession gSession;
#define gWorld (gSession.world)
void Sandbox_InstallModule(struct lua_State* lua);
void Sandbox_AddTerrainModule(struct lua_State* lua);
void Sandbox_AddAssetModule(struct lua_State* lua);
int Sandbox_Result(struct lua_State* lua,bool ok,const char* message);
bool Sandbox_Number(struct lua_State* lua,int table,const char* key,float* output);
bool Sandbox_Vector(struct lua_State* lua,int index,PEVector* output);
bool Sandbox_MutationAllowed(struct lua_State* lua);
SandboxActor* Sandbox_LuaActor(struct lua_State* lua,int index);
PangeaScriptStatus Sandbox_Spawn(const char* id,float x,float y,float z,PangeaScriptObjectHandle* handle);
bool Sandbox_Sample(float x,float z,PangeaScriptTerrainSample* sample);
void Sandbox_Update(float delta);
PangeaScriptStatus Sandbox_DispatchObjects(const PangeaScriptFrameContext* frame);
void Sandbox_Clear(void);
bool Sandbox_Begin(void);
bool Sandbox_End(void);
bool Sandbox_LoadModel(const char* path,int* index,char* error,size_t capacity);
bool Sandbox_LoadModelInto(SandboxWorld* world,const char* path,int* index,char* error,size_t capacity);
bool Sandbox_InstallModel(PEModel* owned,int* index,char* error,size_t capacity);
uint32_t Sandbox_NextModelVersion(void);
bool Sandbox_OpenPackage(const char* path,bool initial);
bool Sandbox_Transition(int index);
bool Sandbox_ApplyTransition(void);
PangeaScriptGameInfo Sandbox_GameInfo(void);
bool Sandbox_Step(float delta);
PangeaScriptStatus Sandbox_LoadPersistent(const char* key,unsigned char* bytes,int capacity,int* size);
PangeaScriptStatus Sandbox_SavePersistent(const char* key,const unsigned char* bytes,int size);
void Sandbox_AddSessionModule(struct lua_State* lua);
bool Sandbox_LoadScene(void);
bool Sandbox_UnloadScene(void);
void Sandbox_ResetSceneGraphics(void);
void Sandbox_ResetModelGraphics(int index);
void Sandbox_ModelID(int index,int group,char* output,size_t capacity);
bool Sandbox_ModelFromID(const char* id,int* index,int* group);
bool Sandbox_ReleaseModel(int index,char* error,size_t capacity);
SandboxActor* Sandbox_Actor(PangeaScriptObjectHandle handle);
bool Sandbox_Overlap(const PangeaScriptBounds* bounds,unsigned int mask,PangeaScriptObjectHandle* results,int capacity,int* count);
bool Sandbox_Geometry(const PangeaScriptBounds* bounds,PangeaScriptSurface surface,PangeaScriptGeometryVisitor visitor,void* context);
bool Sandbox_StaticBodies(void);
void Sandbox_Physics(float delta);
void Sandbox_AddBodyModule(struct lua_State* lua);
void Sandbox_InstallPackageLoader(struct lua_State* lua);
bool Sandbox_ResolveAsset(const char* path,char* output,size_t capacity);
bool Sandbox_RenderInit(char* error,size_t capacity);
void Sandbox_Render(void);
void Sandbox_InvalidateTerrain(void);
void Sandbox_RenderShutdown(void);
#ifdef __cplusplus
}
#endif
