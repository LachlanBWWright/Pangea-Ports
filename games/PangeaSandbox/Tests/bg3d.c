#include "pangea_engine.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>

static void u32(unsigned char* bytes,size_t* size,uint32_t value)
{
	bytes[(*size)++]=value>>24; bytes[(*size)++]=value>>16; bytes[(*size)++]=value>>8; bytes[(*size)++]=value;
}

static void number(unsigned char* bytes,size_t* size,float value)
{
	uint32_t bits; memcpy(&bits,&value,4); u32(bytes,size,bits);
}

int main(void)
{
	unsigned char bytes[160]={0}; size_t size=20;
	memcpy(bytes,"BG3D",4);
	u32(bytes,&size,3); u32(bytes,&size,5);
	for (int i=0;i<13;i++) u32(bytes,&size,i==7 ? 3 : i==8 ? 1 : 0);
	u32(bytes,&size,6);
	for (int i=0;i<9;i++) number(bytes,&size,i==3 || i==7 ? 1.f : 0.f);
	u32(bytes,&size,10); size_t indexOffset=size;
	u32(bytes,&size,0); u32(bytes,&size,1); u32(bytes,&size,2);
	u32(bytes,&size,4); u32(bytes,&size,11);
	PEModel model={0}; char error[256]={0};
	assert(PEModel_DecodeBG3D(bytes,size,&model,error,sizeof(error)));
	assert(model.meshCount==1 && model.hasBounds && model.max.x==1 && model.max.y==1);
	PEVertex* retained=model.meshes[0].vertices;
	for (size_t truncated=0;truncated<size;truncated++)
		assert(!PEModel_DecodeBG3D(bytes,truncated,&model,error,sizeof(error)) && model.meshes[0].vertices==retained);
	unsigned int rejected=0;
	for (size_t i=0;i<size;i++)
	{
		unsigned char original=bytes[i]; bytes[i]=255;
		PEModel candidate={0};
		if (PEModel_DecodeBG3D(bytes,size,&candidate,error,sizeof(error))) assert(PEModel_Validate(&candidate));
		else rejected++;
		PEModel_Dispose(&candidate); bytes[i]=original;
	}
	assert(rejected>50);
	size_t cursor=indexOffset; u32(bytes,&cursor,999999);
	assert(!PEModel_DecodeBG3D(bytes,size,&model,error,sizeof(error)) && model.meshes[0].vertices==retained);
	PEModel_Dispose(&model);
	puts("BG3D truncation, index validation and transactional replacement passed");
	return 0;
}
