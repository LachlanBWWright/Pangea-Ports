#pragma once
#include "pangea_engine.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { PE_MAX_SCENES=32, PE_MAX_COLLIDERS=128, PE_MAX_SCENE_ASSETS=128, PE_MAX_SCENE_ENTITIES=128 };
typedef struct { unsigned int actors,models,modelBytes; } PEPackageLimits;
typedef struct
{
	unsigned int memoryBytes,loadInstructions,eventInstructions,frameInstructions,aggregateFrameInstructions;
} PEPackageScriptBudgets;
typedef struct { PEVector min,max; unsigned int layer; } PEBox;
typedef struct { char id[64],path[512]; } PEAsset;
typedef struct { char id[64],name[128],path[512],controller[128]; } PESceneEntry;
typedef struct
{
	char id[64],model[64];
	PEVector position,rotation,halfExtents;
	PEColor color;
	float scale,gravity;
	bool hasBody,collision;
	int motion;
	unsigned int layer;
} PESceneEntity;
typedef struct
{
	char root[1024],manifest[1024],id[64],name[128],entry[512];
	unsigned int tickRate;
	PEPackageLimits limits;
	PEPackageScriptBudgets scriptBudgets;
	int initialScene,sceneCount;
	PESceneEntry scenes[PE_MAX_SCENES];
} PEPackage;
typedef struct
{
	PETerrain terrain;
	PEBox boxes[PE_MAX_COLLIDERS];
	int boxCount,assetCount;
	PEAsset assets[PE_MAX_SCENE_ASSETS];
	int entityCount;
	PESceneEntity entities[PE_MAX_SCENE_ENTITIES];
	PEColor background;
} PESceneData;

bool PEPackage_Load(const char* path,PEPackage* output,char* error,size_t capacity);
bool PEPackage_Resolve(const PEPackage* package,const char* path,char* output,size_t size);
bool PEScene_Load(const PEPackage* package,int index,PESceneData* output,char* error,size_t capacity);
void PEScene_Dispose(PESceneData* scene);

#ifdef __cplusplus
}
#endif
