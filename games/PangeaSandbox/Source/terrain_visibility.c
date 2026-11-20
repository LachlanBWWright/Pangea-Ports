#include "terrain_visibility.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

SandboxTerrainCache gTerrainCache={.config={100000,4000,64,16*1024*1024}};

void Sandbox_TerrainStats(const PETerrain* terrain,int* chunks,size_t* vertices,size_t* triangles)
{
	*chunks=0; *vertices=*triangles=0;
	if (!terrain || !terrain->heights) return;
	const PETerrainConfig* c=&terrain->config;
	*chunks=(int)(ceilf(c->sizeX/c->chunkSize)*ceilf(c->sizeZ/c->chunkSize));
	*vertices=(size_t)*chunks*(c->cellsPerChunk+1)*(c->cellsPerChunk+1);
	*triangles=(size_t)*chunks*c->cellsPerChunk*c->cellsPerChunk*2;
}

bool Sandbox_TerrainRenderingValid(SandboxTerrainRendering c)
{
	return isfinite(c.viewDistance) && isfinite(c.lodDistance) && c.viewDistance>=1 && c.viewDistance<=20000000 &&
		c.lodDistance>=1 && c.lodDistance<=20000000 && c.maxCachedChunks>=1 && c.maxCachedChunks<=SANDBOX_TERRAIN_CACHE &&
		c.maxCacheBytes>=1024*1024 && c.maxCacheBytes<=64*1024*1024;
}

static void evict(SandboxTerrainCache* cache,int slot,SandboxTerrainRelease release)
{
	SandboxTerrainCacheEntry* entry=&cache->entries[slot];
	if (release && entry->bytes) release(&entry->mesh);
	free(entry->mesh.vertices); free(entry->mesh.indices);
	cache->bytes-=entry->bytes;
	memset(entry,0,sizeof(*entry));
}

void Sandbox_TerrainCacheReset(SandboxTerrainCache* cache,SandboxTerrainRelease release)
{
	for (int i=0;i<SANDBOX_TERRAIN_CACHE;i++) evict(cache,i,release);
	cache->drawn=cache->culled=0;
}

bool Sandbox_TerrainVisible(PEVector camera,PEVector target,PEVector center,float radius,float fov,float aspect,float distance)
{
	PEVector delta={center.x-camera.x,center.y-camera.y,center.z-camera.z};
	float length=sqrtf(delta.x*delta.x+delta.y*delta.y+delta.z*delta.z);
	if (length-radius>distance) return false;
	if (length<=radius) return true;
	PEVector forward={target.x-camera.x,target.y-camera.y,target.z-camera.z};
	float norm=sqrtf(forward.x*forward.x+forward.y*forward.y+forward.z*forward.z);
	if (norm<.0001f) return true;
	float cosine=(delta.x*forward.x+delta.y*forward.y+delta.z*forward.z)/(length*norm);
	float halfAngle=atanf(tanf(fov*.00872664626f)*sqrtf(1+aspect*aspect));
	float allowance=asinf(fminf(1,radius/length));
	return cosine>=cosf(fminf(3.14159265f,halfAngle+allowance));
}

unsigned int Sandbox_TerrainLOD(unsigned int cells,float distance,float lodDistance)
{
	while (cells>1 && distance>lodDistance) { cells=(cells+1)/2; lodDistance*=2; }
	return cells;
}

static size_t mesh_bytes(unsigned int cells)
{
	/* The WebGL compatibility renderer stores 14 floats per uploaded vertex. */
	return ((size_t)(cells+1)*(cells+1)+8*(cells+1))*(sizeof(PEVertex)+14*sizeof(float))+
		((size_t)cells*cells*6+cells*24)*sizeof(uint32_t)*2;
}

static bool build(const PETerrain* terrain,unsigned int chunk,unsigned int cells,PEMesh* mesh)
{
	const PETerrainConfig* c=&terrain->config;
	unsigned int columns=(unsigned int)ceilf(c->sizeX/c->chunkSize),rows=(unsigned int)ceilf(c->sizeZ/c->chunkSize);
	if (chunk>=columns*rows || !cells || cells>256) return false;
	unsigned int stride=cells+1,grid=stride*stride;
	mesh->vertexCount=grid+8*stride; mesh->indexCount=cells*cells*6+cells*24; mesh->material=-1;
	mesh->vertices=calloc(mesh->vertexCount,sizeof(PEVertex)); mesh->indices=calloc(mesh->indexCount,sizeof(uint32_t));
	if (!mesh->vertices || !mesh->indices) { free(mesh->vertices); free(mesh->indices); memset(mesh,0,sizeof(*mesh)); return false; }
	float x0=(chunk%columns)*c->chunkSize,z0=(chunk/columns)*c->chunkSize;
	float x1=fminf(c->sizeX,x0+c->chunkSize),z1=fminf(c->sizeZ,z0+c->chunkSize);
	float low=terrain->minHeight,high=terrain->maxHeight;
	for (unsigned int z=0;z<=cells;z++) for (unsigned int x=0;x<=cells;x++)
	{
		PEVertex* v=&mesh->vertices[z*stride+x];
		v->position.x=x==cells ? x1 : x0+(x1-x0)*x/cells;
		v->position.z=z==cells ? z1 : z0+(z1-z0)*z/cells;
		PETerrain_Sample(terrain,v->position.x,v->position.z,&v->position.y,&v->normal);
		v->u=v->position.x/c->sizeX; v->v=v->position.z/c->sizeZ; v->color=c->color;
	}
	unsigned int offset=0;
	for (unsigned int z=0;z<cells;z++) for (unsigned int x=0;x<cells;x++)
	{
		uint32_t a=z*stride+x,b=a+1,d=a+stride,e=d+1,indices[]={a,e,b,a,d,e};
		if (PETerrain_SplitAt(terrain,x0+(x1-x0)*((float)x+.5f)/cells,z0+(z1-z0)*((float)z+.5f)/cells))
		{
			uint32_t alternate[]={a,d,b,b,d,e}; memcpy(indices,alternate,sizeof(indices));
		}
		memcpy(mesh->indices+offset,indices,sizeof(indices)); offset+=6;
	}
	/* Skirts reach below the entire height range so mixed-density edges never reveal holes. */
	for (unsigned int edge=0;edge<4;edge++) for (unsigned int j=0;j<=cells;j++)
	{
		unsigned int source=edge==0 ? j : edge==1 ? cells*stride+j : edge==2 ? j*stride : j*stride+cells;
		unsigned int top=grid+edge*stride*2+j,bottom=top+stride;
		mesh->vertices[top]=mesh->vertices[source]; mesh->vertices[bottom]=mesh->vertices[source];
		mesh->vertices[bottom].position.y-=fmaxf(1,high-low+c->chunkSize*.01f);
		if (j<cells) { uint32_t indices[]={top,bottom,top+1,top+1,bottom,bottom+1}; memcpy(mesh->indices+offset,indices,sizeof(indices)); offset+=6; }
	}
	return true;
}

const PEMesh* Sandbox_TerrainChunk(SandboxTerrainCache* cache,const PETerrain* terrain,unsigned int chunk,unsigned int cells,SandboxTerrainRelease release)
{
	if (!terrain || !terrain->heights || !cells || cells>256 || !Sandbox_TerrainRenderingValid(cache->config)) return NULL;
	while (cells>1 && mesh_bytes(cells)>cache->config.maxCacheBytes) cells=(cells+1)/2;
	for (unsigned int i=0;i<cache->config.maxCachedChunks;i++)
	{
		SandboxTerrainCacheEntry* e=&cache->entries[i];
		if (e->bytes && e->chunk==chunk && e->cells==cells) { e->touched=cache->frame; return &e->mesh; }
	}
	size_t bytes=mesh_bytes(cells);
	if (bytes>cache->config.maxCacheBytes) return NULL;
	int slot=-1;
	while (slot<0 || cache->bytes+bytes>cache->config.maxCacheBytes)
	{
		int oldest=-1;
		for (unsigned int i=0;i<cache->config.maxCachedChunks;i++)
		{
			if (!cache->entries[i].bytes) { slot=i; continue; }
			if (oldest<0 || cache->entries[i].touched<cache->entries[oldest].touched) oldest=i;
		}
		if (slot>=0 && cache->bytes+bytes<=cache->config.maxCacheBytes) break;
		if (oldest<0) return NULL;
		evict(cache,oldest,release); slot=oldest;
	}
	SandboxTerrainCacheEntry* e=&cache->entries[slot];
	if (!build(terrain,chunk,cells,&e->mesh)) return NULL;
	e->chunk=chunk; e->cells=cells; e->bytes=bytes; e->touched=cache->frame; cache->bytes+=bytes;
	return &e->mesh;
}
