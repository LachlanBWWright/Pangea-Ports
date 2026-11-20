#include "pangea_engine.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void fixture(const char* path,unsigned int width,bool truncated)
{
	unsigned char header[18]={0}; header[2]=2; header[12]=(unsigned char)width;
	header[13]=(unsigned char)(width>>8); header[14]=1; header[16]=24; header[17]=32;
	FILE* file=fopen(path,"wb"); assert(file);
	assert(fwrite(header,1,18,file)==18);
	if (!truncated) for (unsigned int i=0;i<width;i++)
	{
		unsigned char pixel[3]={0,(unsigned char)(i*50),255}; assert(fwrite(pixel,1,3,file)==3);
	}
	assert(fclose(file)==0);
}

int main(int argc,char** argv)
{
	assert(argc==2);
	PEModel model={0}; char error[256]={0}; assert(PEModel_Init(&model));
	model.materialCount=1; model.materials[0].color=(PEColor){1,1,1,1};
	size_t base=model.allocatedBytes;
	fixture(argv[1],2,false);
	assert(PEModel_LoadTexture(&model,0,argv[1],error,sizeof(error)));
	PEMaterial* material=&model.materials[0];
	assert(material->width==2 && material->height==1 && material->rgba[0]==255 && material->rgba[3]==255 && material->rgba[5]==50);
	assert(model.allocatedBytes==base+8);
	assert(PEModel_LoadTexture(&model,0,argv[1],error,sizeof(error)) && model.allocatedBytes==base+8);
	unsigned char* retained=material->rgba;
	fixture(argv[1],2,true);
	assert(!PEModel_LoadTexture(&model,0,argv[1],error,sizeof(error)) && material->rgba==retained && model.allocatedBytes==base+8);
	fixture(argv[1],4097,false);
	assert(!PEModel_LoadTexture(&model,0,argv[1],error,sizeof(error)) && material->rgba==retained);
	fixture(argv[1],4,false); model.allocatedBytes=PE_MAX_ASSET_BYTES;
	assert(!PEModel_LoadTexture(&model,0,argv[1],error,sizeof(error)) && material->rgba==retained);
	PEModel_Dispose(&model); assert(remove(argv[1])==0);
	puts("Texture RGBA decode, replacement accounting, bounded dimensions and failure retention passed");
	return 0;
}
