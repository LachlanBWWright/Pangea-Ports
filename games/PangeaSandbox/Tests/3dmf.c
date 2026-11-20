#include "pangea_engine.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void word(unsigned char* bytes,size_t* size,uint32_t value)
{
	bytes[(*size)++]=value>>24; bytes[(*size)++]=value>>16; bytes[(*size)++]=value>>8; bytes[(*size)++]=value;
}

static void number(unsigned char* bytes,size_t* size,float value)
{
	uint32_t bits; memcpy(&bits,&value,4); word(bytes,size,bits);
}

static void write_file(const char* path,const unsigned char* bytes,size_t length)
{
	FILE* file=fopen(path,"wb");
	assert(file && fwrite(bytes,1,length,file)==length);
	assert(fclose(file)==0);
}

int main(int argc,char** argv)
{
	assert(argc==2);
	unsigned char bytes[200]={0}; size_t size=0;
	word(bytes,&size,0x33444d46); word(bytes,&size,16); word(bytes,&size,0x00010006);
	word(bytes,&size,0); word(bytes,&size,0); word(bytes,&size,0);
	word(bytes,&size,0x746d7368); word(bytes,&size,91);
	word(bytes,&size,1); word(bytes,&size,0); word(bytes,&size,0); word(bytes,&size,0); word(bytes,&size,3); word(bytes,&size,0);
	bytes[size++]=0; bytes[size++]=1; bytes[size++]=2;
	for (int i=0;i<9;i++) number(bytes,&size,i==3 || i==7 ? 1 : 0);
	for (int i=0;i<6;i++) number(bytes,&size,i>=3 ? 1 : 0);
	word(bytes,&size,0);
	char error[256]={0}; PEModel model={0};
	assert(PEAssets_Init(error,sizeof(error)));
	write_file(argv[1],bytes,size);
	assert(PEModel_Load3DMF(argv[1],&model,error,sizeof(error)) && model.meshCount==1 && model.max.x==1);
	PEVertex* retained=model.meshes[0].vertices;
	for (size_t truncated=0;truncated<size;truncated++)
	{
		write_file(argv[1],bytes,truncated);
		assert(!PEModel_Load3DMF(argv[1],&model,error,sizeof(error)) && model.meshes[0].vertices==retained);
	}
	word(bytes,&size,0x74787375); word(bytes,&size,0);
	word(bytes,&size,0x62616421); word(bytes,&size,0);
	for (int i=0;i<50;i++)
	{
		write_file(argv[1],bytes,size);
		assert(!PEModel_Load3DMF(argv[1],&model,error,sizeof(error)) && model.meshes[0].vertices==retained);
	}
	size_t offset=48; word(bytes,&offset,0x7fffffff);
	write_file(argv[1],bytes,size);
	assert(!PEModel_Load3DMF(argv[1],&model,error,sizeof(error)));
	PEModel_Dispose(&model); PEAssets_Shutdown();
	assert(remove(argv[1])==0);
	puts("3DMF truncation, preflight limits, partial decoder cleanup and rollback passed");
	return 0;
}
