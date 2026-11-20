#include "terrain_visibility.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"Failed line %d: %s\n",__LINE__,#x); return 1; } } while (0)
static int released;
static void release(const PEMesh* mesh) { if (mesh->vertices && mesh->indices) released++; }

int main(void)
{
	CHECK(Sandbox_TerrainVisible((PEVector){0,0,0},(PEVector){0,0,1},(PEVector){0,0,10},1,60,1,100));
	CHECK(!Sandbox_TerrainVisible((PEVector){0,0,0},(PEVector){0,0,1},(PEVector){0,0,-10},1,60,1,100));
	CHECK(!Sandbox_TerrainVisible((PEVector){0,0,0},(PEVector){0,0,1},(PEVector){0,0,200},1,60,1,100));
	CHECK(Sandbox_TerrainVisible((PEVector){0,0,0},(PEVector){0,0,1},(PEVector){0,0,-1},2,60,1,100));
	CHECK(Sandbox_TerrainLOD(64,0,100)==64 && Sandbox_TerrainLOD(64,401,100)==8);
	PETerrain terrain={0}; char error[256];
	float heights[]={0,10,20,5,15,25,10,20,30};
	PETerrainConfig config={.samplesX=3,.samplesZ=3,.sizeX=200,.sizeZ=200,.chunkSize=100,.cellsPerChunk=256,.color={1,1,1,1}};
	PETerrain_SetStreamingDefault(true);
	CHECK(PETerrain_Create(&config,heights,&terrain,error,sizeof(error)));
	CHECK(terrain.streamed && terrain.mesh.meshCount==0 && terrain.minHeight==0 && terrain.maxHeight==30);
	float before,after; PEVector normal;
	CHECK(PETerrain_Sample(&terrain,73,82,&before,&normal));
	CHECK(PETerrain_Retessellate(&terrain,16,error,sizeof(error)));
	CHECK(PETerrain_Sample(&terrain,73,82,&after,&normal) && before==after && terrain.mesh.meshCount==0);
	SandboxTerrainCache cache={.config={10000,100,2,1024*1024}};
	cache.frame=1;
	const PEMesh* first=Sandbox_TerrainChunk(&cache,&terrain,0,8,release);
	CHECK(first && first->vertexCount==153);
	for (unsigned int i=0;i<81;i++)
	{
		const PEVertex* v=&first->vertices[i]; float h;
		CHECK(PETerrain_Sample(&terrain,v->position.x,v->position.z,&h,&normal));
		CHECK(fabsf(h-v->position.y)<.0001f);
	}
	CHECK(Sandbox_TerrainChunk(&cache,&terrain,0,8,release)==first);
	cache.frame=2;
	const PEMesh* second=Sandbox_TerrainChunk(&cache,&terrain,1,4,release);
	CHECK(second);
	for (unsigned int j=0;j<=4;j++) CHECK(first->vertices[j*2*9+8].position.y==second->vertices[j*5].position.y);
	cache.frame=3;
	CHECK(Sandbox_TerrainChunk(&cache,&terrain,2,256,release));
	CHECK(cache.bytes<=cache.config.maxCacheBytes && released>0);
	CHECK(!Sandbox_TerrainChunk(&cache,&terrain,4,8,release));
	CHECK(!Sandbox_TerrainChunk(&cache,&terrain,0,0,release));
	Sandbox_TerrainCacheReset(&cache,release);
	CHECK(cache.bytes==0);
	PETerrain_Dispose(&terrain);
	config.sizeX=3200; config.sizeZ=1600;
	CHECK(PETerrain_Create(&config,heights,&terrain,error,sizeof(error)));
	int chunks; size_t vertices,triangles;
	Sandbox_TerrainStats(&terrain,&chunks,&vertices,&triangles);
	CHECK(chunks==512 && vertices==512*257*257 && triangles==512*256*256*2);
	CHECK(terrain.mesh.allocatedBytes==0);
	PETerrain_Dispose(&terrain);
	PETerrain_SetStreamingDefault(false);
	puts("Terrain streaming, LOD, visibility, seam heights and cache budgets passed");
	return 0;
}
