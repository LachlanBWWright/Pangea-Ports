#pragma once
#include "pangea_engine.h"

enum { SANDBOX_TERRAIN_CACHE=128 };
typedef struct
{
	float viewDistance,lodDistance;
	unsigned int maxCachedChunks;
	size_t maxCacheBytes;
} SandboxTerrainRendering;
typedef struct
{
	PEMesh mesh;
	unsigned int chunk,cells;
	uint64_t touched;
	size_t bytes;
} SandboxTerrainCacheEntry;
typedef struct
{
	SandboxTerrainCacheEntry entries[SANDBOX_TERRAIN_CACHE];
	SandboxTerrainRendering config;
	size_t bytes;
	uint64_t frame;
	unsigned int drawn,culled;
} SandboxTerrainCache;
typedef void (*SandboxTerrainRelease)(const PEMesh* mesh);
extern SandboxTerrainCache gTerrainCache;
struct lua_State;
void Sandbox_TerrainCacheReset(SandboxTerrainCache* cache,SandboxTerrainRelease release);
bool Sandbox_TerrainRenderingValid(SandboxTerrainRendering config);
bool Sandbox_TerrainVisible(PEVector camera,PEVector target,PEVector center,float radius,float fov,float aspect,float distance);
unsigned int Sandbox_TerrainLOD(unsigned int cells,float distance,float lodDistance);
const PEMesh* Sandbox_TerrainChunk(SandboxTerrainCache* cache,const PETerrain* terrain,unsigned int chunk,unsigned int cells,SandboxTerrainRelease release);
void Sandbox_AddTerrainRenderModule(struct lua_State* lua);
void Sandbox_TerrainStats(const PETerrain* terrain,int* chunks,size_t* vertices,size_t* triangles);
