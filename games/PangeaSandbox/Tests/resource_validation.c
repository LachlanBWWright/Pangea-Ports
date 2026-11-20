#include "pangea_engine.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void word(unsigned char* bytes,size_t offset,uint32_t value)
{
	bytes[offset]=value>>24; bytes[offset+1]=value>>16; bytes[offset+2]=value>>8; bytes[offset+3]=value;
}

static void write_file(const char* path,const unsigned char* bytes,size_t length)
{
	unsigned char wrapper[38]={0};
	word(wrapper,0,0x00051607); word(wrapper,4,0x00020000);
	wrapper[25]=1; word(wrapper,26,2); word(wrapper,30,38); word(wrapper,34,314);
	FILE* file=fopen(path,"wb");
	assert(file && fwrite(wrapper,1,sizeof(wrapper),file)==sizeof(wrapper));
	assert(fwrite(bytes,1,length,file)==length);
	assert(fclose(file)==0);
}

int main(int argc,char** argv)
{
	assert(argc==2);
	unsigned char fixture[314]={0};
	word(fixture,0,256); word(fixture,4,264); word(fixture,8,8); word(fixture,12,50);
	word(fixture,256,4); word(fixture,260,0x01020304);
	fixture[289]=28; fixture[291]=50;
	memcpy(fixture+294,"Hedr",4); fixture[301]=10;
	fixture[302]=3; fixture[303]=232; fixture[304]=255; fixture[305]=255;
	char error[256]; int types=0,resources=0;
	assert(PEAssets_Init(error,sizeof(error)));
	write_file(argv[1],fixture,sizeof(fixture));
	assert(PEResource_Inspect(argv[1],&types,&resources,error,sizeof(error)) && types==1 && resources==1);
	for (size_t truncated=0;truncated<sizeof(fixture);truncated++)
	{
		write_file(argv[1],fixture,truncated);
		assert(!PEResource_Inspect(argv[1],&types,&resources,error,sizeof(error)));
	}
	fixture[306]=1;
	write_file(argv[1],fixture,sizeof(fixture));
	assert(!PEResource_Inspect(argv[1],&types,&resources,error,sizeof(error)));
	fixture[306]=0;
	for (int i=0;i<20;i++)
	{
		write_file(argv[1],fixture,sizeof(fixture));
		unsigned char* bytes=NULL; size_t length=0;
		assert(PEResource_Read(argv[1],"Hedr",1000,&bytes,&length,error,sizeof(error)) && length==4);
		assert(bytes[0]==1 && bytes[3]==4); free(bytes);
	}
	word(fixture,256,0);
	write_file(argv[1],fixture,sizeof(fixture));
	unsigned char* bytes=NULL; size_t length=1;
	assert(PEResource_Read(argv[1],"Hedr",1000,&bytes,&length,error,sizeof(error)) && bytes && !length);
	free(bytes); PEAssets_Shutdown(); assert(remove(argv[1])==0);
	puts("Resource truncation, compressed-data rejection, empty payloads and recovery passed");
	return 0;
}
