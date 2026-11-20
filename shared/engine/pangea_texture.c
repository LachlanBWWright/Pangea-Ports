#include "pangea_asset_reader.h"
#include "stb_image.h"
#include <stdlib.h>
#include <stdio.h>

static unsigned int little16(const unsigned char* bytes)
{
	return (unsigned int)bytes[0]|(unsigned int)bytes[1]<<8;
}

static bool complete_tga(const unsigned char* bytes,size_t length)
{
	if (length>=8 && !memcmp(bytes,"\x89PNG\r\n\x1a\n",8)) return true;
	if (length>=2 && bytes[0]==255 && bytes[1]==216) return true;
	if (length<18) return false;
	unsigned int type=bytes[2],bits=bytes[16],mapBits=bytes[7];
	bool indexed=type==1 || type==9,rle=type==9 || type==10 || type==11;
	if ((type!=1 && type!=2 && type!=3 && type!=9 && type!=10 && type!=11) || bytes[1]!=(indexed ? 1 : 0)) return false;
	if ((indexed && bits!=8 && bits!=16) || (!indexed && bits!=8 && bits!=16 && bits!=24 && bits!=32)) return false;
	if (indexed && mapBits!=15 && mapBits!=16 && mapBits!=24 && mapBits!=32) return false;
	size_t offset=18+bytes[0]+(size_t)little16(bytes+5)*((mapBits+7)/8);
	size_t pixels=(size_t)little16(bytes+12)*little16(bytes+14),stride=bits/8;
	if (!pixels || offset>length) return false;
	if (!rle) return pixels<=(length-offset)/stride;
	size_t remaining=pixels;
	while (remaining)
	{
		if (offset>=length) return false;
		unsigned int packet=bytes[offset++];
		size_t count=(packet&127)+1,bytesNeeded=(packet&128 ? 1 : count)*stride;
		if (count>remaining || bytesNeeded>length-offset) return false;
		offset+=bytesNeeded; remaining-=count;
	}
	return true;
}

bool PEModel_LoadTexture(PEModel* model,int index,const char* path,char* error,size_t capacity)
{
	if (!model || index<0 || index>=model->materialCount || !path) return false;
	FILE* file=fopen(path,"rb");
	if (!file) { snprintf(error,capacity,"Cannot open texture"); return false; }
	bool sized=fseek(file,0,SEEK_END)==0;
	long length=sized ? ftell(file) : -1;
	rewind(file);
	unsigned char* bytes=length>0 && length<=PE_MAX_ASSET_BYTES ? malloc((size_t)length) : NULL;
	bool read=bytes && fread(bytes,1,(size_t)length,file)==(size_t)length;
	fclose(file);
	bool decoded=read && PEModel_DecodeTexture(model,index,bytes,(size_t)length,error,capacity);
	free(bytes);
	if (!read) snprintf(error,capacity,"Texture file is unreadable or exceeds 64 MiB");
	return decoded;
}

bool PEModel_DecodeTexture(PEModel* model,int index,const unsigned char* bytes,size_t length,char* error,size_t capacity)
{
	if (!model || index<0 || index>=model->materialCount || !bytes || !length || length>PE_MAX_ASSET_BYTES) return false;
	int width=0,height=0,channels=0;
	bool valid=complete_tga(bytes,length) && stbi_info_from_memory(bytes,(int)length,&width,&height,&channels) && width>0 && height>0 && width<=4096 && height<=4096;
	PEMaterial* material=&model->materials[index];
	size_t oldBytes=(size_t)material->width*material->height*4;
	size_t newBytes=valid ? (size_t)width*height*4 : 0;
	valid=valid && model->allocatedBytes>=oldBytes && newBytes<=PE_MAX_ASSET_BYTES-(model->allocatedBytes-oldBytes);
	unsigned char* pixels=valid ? stbi_load_from_memory(bytes,(int)length,&width,&height,&channels,4) : NULL;
	if (!pixels) { snprintf(error,capacity,"Invalid texture or texture memory budget exceeded"); return false; }
	free(material->rgba);
	material->rgba=pixels; material->width=(unsigned)width; material->height=(unsigned)height;
	for (size_t i=3;i<newBytes;i+=4) if (pixels[i]>0 && pixels[i]<255) { material->flags|=PE_MATERIAL_BLEND; break; }
	model->allocatedBytes=model->allocatedBytes-oldBytes+newBytes;
	return true;
}

bool PERead_Texture(PEReader* r,PEModel* model,PEMaterial* material,bool jpeg)
{
	uint32_t width=PERead_U32(r),height=PERead_U32(r),format=0,size,alpha=0;
	if (jpeg) { size=PERead_U32(r); alpha=PERead_U32(r); }
	else
	{
		format=PERead_U32(r); PERead_U32(r); size=PERead_U32(r);
		PERead_Bytes(r,16);
	}
	if (!r->valid || !width || !height || width>4096 || height>4096 || size>PE_MAX_ASSET_BYTES || alpha>1) return false;
	const unsigned char* bytes=PERead_Bytes(r,size);
	if (!bytes) return false;
	size_t pixels=(size_t)width*height;
	const unsigned char* alphaBytes=jpeg && alpha ? PERead_Bytes(r,pixels) : NULL;
	if (!r->valid) return false;
	if (material->rgba) return true;
	unsigned char* decoded=NULL;
	if (jpeg)
	{
		int w,h,channels;
		PEReader description={bytes,size,0,true};
		uint32_t offset=PERead_U32(&description);
		if (offset<4 || offset>=size) return false;
		if (!stbi_info_from_memory(bytes+offset,(int)(size-offset),&w,&h,&channels) || w!=(int)width || h!=(int)height) return false;
		decoded=stbi_load_from_memory(bytes+offset,(int)(size-offset),&w,&h,&channels,4);
		if (!decoded) return false;
	}
	unsigned int bytesPerPixel=format==0x8366 ? 2 : format==0x1907 ? 3 : 4;
	if (!jpeg && ((format!=0x1908 && format!=0x1907 && format!=0x8366 && format!=0x8367) || size!=pixels*bytesPerPixel)) return false;
	material->rgba=PEModel_Allocate(model,pixels,4);
	if (!material->rgba) { stbi_image_free(decoded); return false; }
	material->width=width; material->height=height;
	for (size_t i=0;i<pixels;i++)
	{
		unsigned char* out=material->rgba+i*4;
		const unsigned char* in=jpeg ? decoded+i*4 : bytes+i*bytesPerPixel;
		if (jpeg || format==0x1908) memcpy(out,in,4);
		else if (format==0x1907) { memcpy(out,in,3); out[3]=255; }
		else if (format==0x8367) { out[0]=in[1]; out[1]=in[2]; out[2]=in[3]; out[3]=in[0]; }
		else
		{
			unsigned int pixel=(unsigned int)in[0]<<8 | in[1];
			out[0]=((pixel>>10)&31)*255/31; out[1]=((pixel>>5)&31)*255/31;
			out[2]=(pixel&31)*255/31; out[3]=(pixel&32768) ? 255 : 0;
		}
		if (alphaBytes) out[3]=alphaBytes[i];
	}
	stbi_image_free(decoded);
	return true;
}
