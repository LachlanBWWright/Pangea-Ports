#include "pangea_asset_reader.h"
#include <stdio.h>
#include <stdlib.h>

static uint32_t word(const unsigned char* bytes,size_t offset)
{
	return (uint32_t)bytes[offset]<<24 | (uint32_t)bytes[offset+1]<<16 | (uint32_t)bytes[offset+2]<<8 | bytes[offset+3];
}

static unsigned int half(const unsigned char* bytes,size_t offset)
{
	return (unsigned int)bytes[offset]<<8 | bytes[offset+1];
}

static bool range(size_t offset,size_t length,size_t end)
{
	return offset<=end && length<=end-offset;
}

static bool validate(const unsigned char* bytes,size_t length)
{
	if (length<286) return false;
	size_t data=word(bytes,0),map=word(bytes,4),dataLength=word(bytes,8),mapLength=word(bytes,12);
	if (data!=256 || !range(data,dataLength,length) || !range(map,mapLength,length) || map<data+dataLength || mapLength<30) return false;
	size_t end=map+mapLength,types=map+half(bytes,map+24),names=map+half(bytes,map+26);
	if (types!=map+28 || !range(types,2,end) || names>end) return false;
	unsigned int count=half(bytes,types)+1,total=0;
	if (count>512 || !range(types+2,(size_t)count*8,end)) return false;
	for (unsigned int i=0;i<count;i++)
	{
		size_t entry=types+2+i*8;
		unsigned int resources=half(bytes,entry+4)+1;
		size_t references=types+half(bytes,entry+6);
		if (resources>4096-total || !range(references,(size_t)resources*12,end)) return false;
		total+=resources;
		for (unsigned int j=0;j<resources;j++)
		{
			size_t ref=references+j*12;
			unsigned int name=half(bytes,ref+2);
			uint32_t packed=word(bytes,ref+4);
			if (packed&0x01000000) return false;
			size_t item=data+(packed&0x00ffffff);
			if (!range(item,4,data+dataLength) || !range(item+4,word(bytes,item),data+dataLength)) return false;
			if (name==65535) continue;
			size_t text=names+name;
			if (!range(text,1,end) || !range(text+1,bytes[text],end)) return false;
		}
	}
	return true;
}

static bool apple_double(const unsigned char* bytes,size_t length)
{
	if (length<38 || word(bytes,0)!=0x00051607 || word(bytes,4)!=0x00020000) return false;
	unsigned int entries=half(bytes,24);
	if (!entries || entries>64 || !range(26,(size_t)entries*12,length)) return false;
	for (unsigned int i=0;i<entries;i++)
	{
		size_t entry=26+i*12,offset=word(bytes,entry+4),size=word(bytes,entry+8);
		if (!range(offset,size,length)) return false;
		if (word(bytes,entry)==2) return offset>=26+(size_t)entries*12 && validate(bytes+offset,size);
	}
	return false;
}

bool PEResource_Preflight(const char* path,char* error,size_t capacity)
{
	char filename[1100];
	size_t length=strlen(path);
	bool suffix=length>=5 && !strcmp(path+length-5,".rsrc");
	int written=snprintf(filename,sizeof(filename),"%s%s",path,suffix ? "" : ".rsrc");
	if (written<0 || (size_t)written>=sizeof(filename))
	{ snprintf(error,capacity,"Resource path is too long"); return false; }
	FILE* file=fopen(filename,"rb");
	if (!file) { snprintf(error,capacity,"Cannot open resource fork: %s",filename); return false; }
	bool sized=fseek(file,0,SEEK_END)==0;
	long size=sized ? ftell(file) : -1;
	rewind(file);
	unsigned char* bytes=size>0 && size<=PE_MAX_ASSET_BYTES ? malloc((size_t)size) : NULL;
	bool valid=bytes && fread(bytes,1,size,file)==(size_t)size && apple_double(bytes,size);
	free(bytes); fclose(file);
	if (!valid) snprintf(error,capacity,"Resource fork is malformed, compressed or exceeds its size/count budget");
	return valid;
}
