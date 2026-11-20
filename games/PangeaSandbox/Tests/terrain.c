#include "pangea_engine.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
	PETerrain terrain={0};
	PETerrainConfig config={.samplesX=3,.samplesZ=3,.sizeX=700,.sizeZ=530,.chunkSize=300,.cellsPerChunk=8,.color={.3f,.5f,.2f,1}};
	float heights[]={0,20,30,10,60,15,20,50,0}; char error[256]={0};
	assert(PETerrain_Create(&config,heights,&terrain,error,sizeof(error)));
	assert(terrain.mesh.meshCount==6);
	float original; PEVector normal;
	assert(PETerrain_Sample(&terrain,337,419,&original,&normal));
	for (unsigned int density=8;density<=32;density*=2)
	{
		assert(PETerrain_Retessellate(&terrain,density,error,sizeof(error)));
		assert(terrain.mesh.meshes[0].vertexCount==(density+1)*(density+1));
		float current;
		assert(PETerrain_Sample(&terrain,337,419,&current,&normal) && current==original);
		for (int i=0;i<terrain.mesh.meshCount;i++)
		{
			PEMesh* mesh=&terrain.mesh.meshes[i];
			for (uint32_t v=0;v<mesh->vertexCount;v++)
			{
				PEVertex vertex=mesh->vertices[v];
				assert(vertex.position.x>=0 && vertex.position.x<=700 && vertex.position.z>=0 && vertex.position.z<=530);
				assert(PETerrain_Sample(&terrain,vertex.position.x,vertex.position.z,&current,&normal) && fabsf(current-vertex.position.y)<.001f);
				assert(vertex.u==vertex.position.x/700 && vertex.v==vertex.position.z/530);
			}
		}
		for (int row=0;row<2;row++) for (int col=0;col<2;col++)
		{
			const PEMesh* left=&terrain.mesh.meshes[row*3+col];
			const PEMesh* right=&terrain.mesh.meshes[row*3+col+1];
			for (unsigned int z=0;z<=density;z++)
			{
				const PEVertex* a=&left->vertices[z*(density+1)+density];
				const PEVertex* b=&right->vertices[z*(density+1)];
				assert(memcmp(&a->position,&b->position,sizeof(PEVector))==0);
				assert(memcmp(&a->normal,&b->normal,sizeof(PEVector))==0);
				assert(a->u==b->u && a->v==b->v);
			}
		}
	}
	assert(!PETerrain_Retessellate(&terrain,257,error,sizeof(error)) && terrain.config.cellsPerChunk==32);
	config.chunkSize=1;
	assert(!PETerrain_Create(&config,heights,&terrain,error,sizeof(error)) && terrain.config.cellsPerChunk==32);
	config.chunkSize=300; heights[4]=NAN;
	assert(!PETerrain_Create(&config,heights,&terrain,error,sizeof(error)));
	assert(PETerrain_Sample(&terrain,700,530,&original,&normal));
	assert(!PETerrain_Sample(&terrain,-1,0,&original,&normal));
	assert(!PETerrain_Sample(&terrain,NAN,0,&original,&normal));
	config.color.g=INFINITY; heights[4]=60;
	assert(!PETerrain_Create(&config,heights,&terrain,error,sizeof(error)));
	assert(PETerrain_Retessellate(&terrain,256,error,sizeof(error)));
	assert(terrain.mesh.meshes[0].vertexCount==66049);
	bool wideIndex=false;
	for (uint32_t i=0;i<terrain.mesh.meshes[0].indexCount;i++)
		if (terrain.mesh.meshes[0].indices[i]>65535) wideIndex=true;
	assert(wideIndex);
	PETerrain_Dispose(&terrain);
	config.sizeX=1000; config.sizeZ=1000; config.chunkSize=100; config.color.g=.5f;
	assert(PETerrain_Create(&config,heights,&terrain,error,sizeof(error)));
	PEMesh* retained=terrain.mesh.meshes;
	assert(!PETerrain_Retessellate(&terrain,256,error,sizeof(error)));
	assert(terrain.mesh.meshes==retained && terrain.config.cellsPerChunk==8);
	PETerrain_Dispose(&terrain);
	PEModel model={0};
	assert(!PEModel_DecodeBG3D((const unsigned char*)"bad",3,&model,error,sizeof(error)));
	puts("Terrain density, boundary, placement, UV and budget regressions passed");
	return 0;
}
