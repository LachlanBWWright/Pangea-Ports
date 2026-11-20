#include "pangea_world.h"
#include "pangea_engine.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static void splits(void)
{
	char error[256]={0};
	PETerrain terrain={0};
	PETerrainConfig config={.samplesX=2,.samplesZ=2,.sizeX=10,.sizeZ=10,.chunkSize=10,.cellsPerChunk=1,.color={1,1,1,1}};
	float heights[]={0,0,0,10},height; PEVector normal;
	assert(PETerrain_Create(&config,heights,&terrain,error,sizeof(error)));
	assert(PETerrain_Sample(&terrain,2,2,&height,&normal) && fabsf(height-2)<.001f);
	uint8_t forward[]={1};
	assert(PETerrain_SetSplits(&terrain,forward,1,error,sizeof(error)));
	assert(PETerrain_Sample(&terrain,2,2,&height,&normal) && fabsf(height)<.001f);
	assert(PETerrain_Sample(&terrain,8,8,&height,&normal) && fabsf(height-6)<.001f);
	assert(terrain.mesh.meshes[0].indices[1]==2);
	uint8_t invalid[]={2};
	assert(!PETerrain_SetSplits(&terrain,invalid,1,error,sizeof(error)));
	assert(PETerrain_SplitAt(&terrain,2,2));
	PETerrain_Dispose(&terrain);
}

int main(int argc,char** argv)
{
	splits();
	char error[256]={0};
	PEWorldResources world={0};
	unsigned char invalid[32]={0};
	assert(!PEWorldResources_Decode(invalid,sizeof(invalid),&world,error,sizeof(error)));
	for (int i=1;i<argc;i++)
	{
		assert(PEWorldResources_Load(argv[i],&world,error,sizeof(error)));
		assert(world.count>0);
		bool header=false;
		for (size_t j=0;j<world.count;j++)
		{
			const PEWorldResource* resource=&world.resources[j];
			assert(resource->bytes>=world.storage && resource->bytes+resource->length<=world.storage+world.storageLength);
			if (!memcmp(resource->type,"Hedr",4) && resource->id==1000) header=true;
		}
		assert(header);
		PEWorldResources bare={0};
		assert(PEWorldResources_Decode(world.storage,world.storageLength,&bare,error,sizeof(error)));
		assert(bare.count==world.count && bare.storageLength==world.storageLength);
		for (size_t length=0;length<world.storageLength;length+=world.storageLength/16+1)
			assert(!PEWorldResources_Decode(world.storage,length,&bare,error,sizeof(error)));
		assert(bare.count==world.count);
		PEWorldResources_Dispose(&bare);
		/* A failed replacement must keep the previous decoded world alive. */
		size_t count=world.count;
		assert(!PEWorldResources_Decode(invalid,sizeof(invalid),&world,error,sizeof(error)));
		assert(world.count==count);
		printf("World resources: %s (%zu records)\n",argv[i],world.count);
	}
	PEWorldResources_Dispose(&world);
	return 0;
}
