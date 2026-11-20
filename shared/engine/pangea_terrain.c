#include "pangea_engine.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <float.h>

static bool streamingDefault;
void PETerrain_SetStreamingDefault(bool enabled) { streamingDefault=enabled; }

static bool fail(char* error,size_t capacity,const char* message)
{
	snprintf(error,capacity,"%s",message);
	return false;
}

static float height_at(const PETerrain* terrain,float x,float z)
{
	const PETerrainConfig* c=&terrain->config;
	float u=fminf(c->samplesX-1,fmaxf(0,x/c->sizeX*(c->samplesX-1)));
	float v=fminf(c->samplesZ-1,fmaxf(0,z/c->sizeZ*(c->samplesZ-1)));
	unsigned int col=fminf(c->samplesX-2,floorf(u)),row=fminf(c->samplesZ-2,floorf(v));
	u-=col; v-=row;
	const float* h=&terrain->heights[row*c->samplesX+col];
	if (terrain->splits && terrain->splits[row*(c->samplesX-1)+col])
		return u+v<=1 ? h[0]*(1-u-v)+h[1]*u+h[c->samplesX]*v :
			h[1]*(1-v)+h[c->samplesX]*(1-u)+h[c->samplesX+1]*(u+v-1);
	return u>=v ? h[0]*(1-u)+h[1]*(u-v)+h[c->samplesX+1]*v :
		h[0]*(1-v)+h[c->samplesX]*(v-u)+h[c->samplesX+1]*u;
}

bool PETerrain_SplitAt(const PETerrain* terrain,float x,float z)
{
	if (!terrain || !terrain->heights || !terrain->splits || !isfinite(x) || !isfinite(z)) return false;
	const PETerrainConfig* c=&terrain->config;
	unsigned col=(unsigned)fminf(c->samplesX-2,fmaxf(0,floorf(x/c->sizeX*(c->samplesX-1))));
	unsigned row=(unsigned)fminf(c->samplesZ-2,fmaxf(0,floorf(z/c->sizeZ*(c->samplesZ-1))));
	return terrain->splits[row*(c->samplesX-1)+col]!=0;
}

bool PETerrain_Sample(const PETerrain* terrain,float x,float z,float* height,PEVector* normal)
{
	if (!terrain || !terrain->heights || !height || !normal || !isfinite(x) || !isfinite(z) ||
		x<0 || z<0 || x>terrain->config.sizeX || z>terrain->config.sizeZ) return false;
	*height=height_at(terrain,x,z);
	const PETerrainConfig* c=&terrain->config;
	float u=x/c->sizeX*(c->samplesX-1),v=z/c->sizeZ*(c->samplesZ-1);
	unsigned col=(unsigned)fminf(c->samplesX-2,floorf(u)),row=(unsigned)fminf(c->samplesZ-2,floorf(v));
	u-=col; v-=row;
	const float* h=&terrain->heights[row*c->samplesX+col];
	float slopeX,slopeZ;
	if (PETerrain_SplitAt(terrain,x,z))
	{
		slopeX=u+v<=1 ? h[1]-h[0] : h[c->samplesX+1]-h[c->samplesX];
		slopeZ=u+v<=1 ? h[c->samplesX]-h[0] : h[c->samplesX+1]-h[1];
	}
	else
	{
		slopeX=u>=v ? h[1]-h[0] : h[c->samplesX+1]-h[c->samplesX];
		slopeZ=u>=v ? h[c->samplesX+1]-h[1] : h[c->samplesX]-h[0];
	}
	*normal=(PEVector){-slopeX*(c->samplesX-1)/c->sizeX,1,-slopeZ*(c->samplesZ-1)/c->sizeZ};
	float length=sqrtf(normal->x*normal->x+1+normal->z*normal->z);
	normal->x/=length; normal->y/=length; normal->z/=length;
	return true;
}

static bool build_chunk(const PETerrain* terrain,PEModel* model,unsigned int col,unsigned int row)
{
	const PETerrainConfig* c=&terrain->config;
	unsigned int n=c->cellsPerChunk,stride=n+1;
	PEMesh* mesh=PEModel_AddMesh(model,stride*stride,n*n*2);
	if (!mesh) return false;
	float x0=col*c->chunkSize,z0=row*c->chunkSize;
	float x1=fminf(c->sizeX,(col+1)*c->chunkSize),z1=fminf(c->sizeZ,(row+1)*c->chunkSize);
	float width=x1-x0,depth=z1-z0;
	for (unsigned int z=0;z<=n;z++) for (unsigned int x=0;x<=n;x++)
	{
		PEVertex* v=&mesh->vertices[z*stride+x];
		v->position.x=x==n ? x1 : x0+width*(float)x/n;
		v->position.z=z==n ? z1 : z0+depth*(float)z/n;
		if (!PETerrain_Sample(terrain,v->position.x,v->position.z,&v->position.y,&v->normal)) return false;
		v->u=v->position.x/c->sizeX;
		v->v=v->position.z/c->sizeZ;
		v->color=c->color;
	}
	unsigned int offset=0;
	for (unsigned int z=0;z<n;z++) for (unsigned int x=0;x<n;x++)
	{
		uint32_t a=z*stride+x,b=a+1,d=a+stride,e=d+1;
		uint32_t indices[]={a,e,b,a,d,e};
		float centerX=x0+width*((float)x+.5f)/n,centerZ=z0+depth*((float)z+.5f)/n;
		if (PETerrain_SplitAt(terrain,centerX,centerZ))
		{
			uint32_t alternate[]={a,d,b,b,d,e};
			memcpy(indices,alternate,sizeof(indices));
		}
		memcpy(mesh->indices+offset,indices,sizeof(indices));
		offset+=6;
	}
	return true;
}

static bool tessellate(const PETerrain* terrain,PEModel* output,char* error,size_t capacity)
{
	unsigned int columns=(unsigned int)ceilf(terrain->config.sizeX/terrain->config.chunkSize);
	unsigned int rows=(unsigned int)ceilf(terrain->config.sizeZ/terrain->config.chunkSize);
	if (!columns || !rows || columns>PE_MAX_MESHES || rows>PE_MAX_MESHES/columns)
		return fail(error,capacity,"Terrain exceeds the 512 chunk budget");
	if (!PEModel_Init(output)) return fail(error,capacity,"Cannot allocate terrain mesh");
	for (unsigned int z=0;z<rows;z++) for (unsigned int x=0;x<columns;x++)
		if (!build_chunk(terrain,output,x,z))
		{
			PEModel_Dispose(output);
			return fail(error,capacity,"Terrain mesh exceeds its memory budget or contains invalid coordinates");
		}
	return true;
}

bool PETerrain_Create(const PETerrainConfig* config,const float* heights,PETerrain* output,char* error,size_t capacity)
{
	if (!config || !heights || !output || config->samplesX<2 || config->samplesZ<2 || config->samplesX>1025 || config->samplesZ>1025 ||
		!isfinite(config->sizeX) || !isfinite(config->sizeZ) || !isfinite(config->chunkSize) || config->sizeX<1 || config->sizeZ<1 ||
		config->sizeX>10000000 || config->sizeZ>10000000 || config->chunkSize<1 || config->cellsPerChunk<1 || config->cellsPerChunk>256)
		return fail(error,capacity,"Terrain requires finite extents, 2..1025 height samples per axis and 1..256 cells per chunk");
	const PEColor color=config->color;
	if (!isfinite(color.r) || !isfinite(color.g) || !isfinite(color.b) || !isfinite(color.a) ||
		color.r<0 || color.r>1 || color.g<0 || color.g>1 || color.b<0 || color.b>1 || color.a<0 || color.a>1)
		return fail(error,capacity,"Terrain color channels must be finite values in 0..1");
	unsigned int columns=(unsigned int)ceilf(config->sizeX/config->chunkSize);
	unsigned int rows=(unsigned int)ceilf(config->sizeZ/config->chunkSize);
	if (!columns || !rows || columns>PE_MAX_MESHES || rows>PE_MAX_MESHES/columns)
		return fail(error,capacity,"Terrain exceeds the 512 chunk budget");
	PETerrain next={.config=*config,.streamed=streamingDefault};
	size_t count=(size_t)config->samplesX*config->samplesZ;
	next.heights=malloc(count*sizeof(float));
	if (!next.heights) return fail(error,capacity,"Cannot allocate terrain heights");
	for (size_t i=0;i<count;i++)
	{
		if (!isfinite(heights[i]) || fabsf(heights[i])>10000000)
		{ PETerrain_Dispose(&next); return fail(error,capacity,"Terrain height samples must be finite and bounded"); }
		next.heights[i]=heights[i];
		if (!i) next.minHeight=next.maxHeight=heights[i];
		next.minHeight=fminf(next.minHeight,heights[i]); next.maxHeight=fmaxf(next.maxHeight,heights[i]);
	}
	if (!next.streamed && !tessellate(&next,&next.mesh,error,capacity)) { PETerrain_Dispose(&next); return false; }
	PETerrain_Dispose(output);
	*output=next;
	return true;
}

bool PETerrain_Retessellate(PETerrain* terrain,unsigned int cells,char* error,size_t capacity)
{
	if (!terrain->heights || cells<1 || cells>256) return fail(error,capacity,"Terrain density requires 1..256 cells per chunk");
	if (terrain->streamed) { terrain->config.cellsPerChunk=cells; return true; }
	PETerrain next=*terrain;
	next.config.cellsPerChunk=cells;
	PEModel mesh={0};
	if (!tessellate(&next,&mesh,error,capacity)) return false;
	PEModel_Dispose(&terrain->mesh);
	terrain->mesh=mesh;
	terrain->config.cellsPerChunk=cells;
	return true;
}

bool PETerrain_SetSplits(PETerrain* terrain,const uint8_t* splits,size_t count,char* error,size_t capacity)
{
	if (!terrain || !terrain->heights || !splits || count!=(size_t)(terrain->config.samplesX-1)*(terrain->config.samplesZ-1))
		return fail(error,capacity,"Terrain splits require one 0 or 1 value per source cell");
	for (size_t i=0;i<count;i++) if (splits[i]>1) return fail(error,capacity,"Terrain split values must be 0 or 1");
	uint8_t* copy=malloc(count);
	if (!copy) return fail(error,capacity,"Cannot allocate terrain splits");
	memcpy(copy,splits,count);
	PETerrain next=*terrain;
	next.splits=copy;
	PEModel mesh={0};
	if (!next.streamed && !tessellate(&next,&mesh,error,capacity)) { free(copy); return false; }
	free(terrain->splits); terrain->splits=copy;
	if (!next.streamed) { PEModel_Dispose(&terrain->mesh); terrain->mesh=mesh; }
	return true;
}

void PETerrain_Dispose(PETerrain* terrain)
{
	free(terrain->heights);
	free(terrain->splits);
	PEModel_Dispose(&terrain->mesh);
	memset(terrain,0,sizeof(*terrain));
}
