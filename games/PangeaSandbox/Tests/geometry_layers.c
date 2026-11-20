#include "pangea_engine.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void word(unsigned char* bytes,size_t* at,uint32_t value)
{
	bytes[(*at)++]=(unsigned char)(value>>24); bytes[(*at)++]=(unsigned char)(value>>16);
	bytes[(*at)++]=(unsigned char)(value>>8); bytes[(*at)++]=(unsigned char)value;
}
static void number(unsigned char* bytes,size_t* at,float value)
{
	uint32_t bits; memcpy(&bits,&value,4); word(bytes,at,bits);
}

int main(void)
{
	unsigned char bytes[1024]={0}; memcpy(bytes,"BG3D",4); size_t at=20;
	for (int i=0;i<4;i++) { word(bytes,&at,0); word(bytes,&at,0); word(bytes,&at,1); for (int c=0;c<4;c++) number(bytes,&at,1); }
	word(bytes,&at,3); word(bytes,&at,5); word(bytes,&at,0); word(bytes,&at,4);
	for (int i=0;i<4;i++) word(bytes,&at,(uint32_t)i);
	word(bytes,&at,0); word(bytes,&at,3); word(bytes,&at,1);
	for (int i=0;i<4;i++) word(bytes,&at,0);
	word(bytes,&at,6);
	for (int i=0;i<9;i++) number(bytes,&at,(float)(i%3));
	for (int layer=0;layer<4;layer++)
	{
		word(bytes,&at,8);
		for (int i=0;i<6;i++) number(bytes,&at,(float)layer+.1f*(float)i);
	}
	word(bytes,&at,10); word(bytes,&at,0); word(bytes,&at,1); word(bytes,&at,2);
	word(bytes,&at,4); word(bytes,&at,11);
	PEModel model={0}; char error[256]={0};
	assert(PEModel_DecodeBG3D(bytes,at,&model,error,sizeof(error)));
	assert(model.meshCount==1 && model.materialCount==4);
	const PEMesh* mesh=&model.meshes[0]; assert(mesh->layerCount==4 && mesh->uvCount==4);
	for (int layer=0;layer<4;layer++) assert(mesh->materials[layer]==layer);
	assert(mesh->vertices[0].u==0 && mesh->vertices[0].extraUV[0][0]==1 && mesh->vertices[0].extraUV[2][0]==3);
	for (size_t size=0;size<at;size++) assert(!PEModel_DecodeBG3D(bytes,size,&model,error,sizeof(error)));
	assert(model.meshes[0].layerCount==4);
	PEModel_Dispose(&model);
	puts("BG3D four material layers, four UV sets and failed replacement retention passed");
	return 0;
}
