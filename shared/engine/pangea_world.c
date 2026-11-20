#include "pangea_world.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MAX_BYTES=64*1024*1024, MAX_RECORDS=4096 };
static uint32_t word(const unsigned char* p) { return (uint32_t)p[0]<<24 | (uint32_t)p[1]<<16 | (uint32_t)p[2]<<8 | p[3]; }
static unsigned half(const unsigned char* p) { return (unsigned)p[0]<<8 | p[1]; }
static bool range(size_t offset,size_t count,size_t length) { return offset<=length && count<=length-offset; }
static bool fail(char* error,size_t capacity,const char* message) { snprintf(error,capacity,"%s",message); return false; }

void PEWorldResources_Dispose(PEWorldResources* world)
{
	if (!world) return;
	free(world->storage); free(world->resources); memset(world,0,sizeof(*world));
}

static bool unpack(const unsigned char** bytes,size_t* length)
{
	if (*length<4 || word(*bytes)!=0x00051607) return true;
	const unsigned char* source=*bytes;
	size_t containerLength=*length;
	if (*length<26 || word(source+4)!=0x00020000) return false;
	unsigned count=half(source+24);
	if (!count || count>64 || !range(26,(size_t)count*12,*length)) return false;
	bool found=false;
	for (unsigned i=0;i<count;i++)
	{
		const unsigned char* entry=source+26+i*12;
		size_t offset=word(entry+4),size=word(entry+8);
		if (!range(offset,size,containerLength) || offset<26+(size_t)count*12) return false;
		if (word(entry)!=2) continue;
		if (found) return false;
		*bytes=source+offset; *length=size; found=true;
	}
	return found;
}

static bool read_map(PEWorldResources* next,const unsigned char* bytes,size_t length)
{
	if (length<30) return false;
	size_t data=word(bytes),map=word(bytes+4),dataLength=word(bytes+8),mapLength=word(bytes+12);
	if (!range(data,dataLength,length) || !range(map,mapLength,length) || mapLength<30 || map<data+dataLength) return false;
	size_t end=map+mapLength,types=map+half(bytes+map+24),names=map+half(bytes+map+26);
	if (!range(types,2,end) || types<map+28 || names>end || names<map+28) return false;
	unsigned typeWord=half(bytes+types),typeCount=typeWord==65535 ? 0 : typeWord+1;
	if (typeCount>512 || !range(types+2,(size_t)typeCount*8,end)) return false;
	next->resources=calloc(MAX_RECORDS,sizeof(PEWorldResource));
	if (!next->resources) return false;
	for (unsigned t=0;t<typeCount;t++)
	{
		const unsigned char* entry=bytes+types+2+t*8;
		unsigned count=half(entry+4)+1;
		size_t refs=types+half(entry+6);
		if (count>MAX_RECORDS-next->count || !range(refs,(size_t)count*12,end) || refs<types+2+(size_t)typeCount*8) return false;
		for (unsigned i=0;i<count;i++)
		{
			const unsigned char* ref=bytes+refs+i*12;
			size_t offset=data+(word(ref+4)&0xffffff);
			if (!range(offset,4,data+dataLength) || !range(offset+4,word(bytes+offset),data+dataLength)) return false;
			PEWorldResource* record=&next->resources[next->count++];
			memcpy(record->type,entry,4); record->id=(int16_t)half(ref); record->attributes=ref[4];
			record->bytes=bytes+offset+4; record->length=word(bytes+offset);
			unsigned name=half(ref+2);
			if (name!=65535)
			{
				size_t text=names+name;
				if (!range(text,1,end) || !range(text+1,bytes[text],end)) return false;
				memcpy(record->name,bytes+text+1,bytes[text]);
			}
			for (size_t j=0;j+1<next->count;j++)
				if (record->id==next->resources[j].id && !memcmp(record->type,next->resources[j].type,4)) return false;
		}
	}
	return true;
}

bool PEWorldResources_Decode(const unsigned char* bytes,size_t length,PEWorldResources* output,char* error,size_t capacity)
{
	if (!bytes || !output || length>MAX_BYTES || !unpack(&bytes,&length)) return fail(error,capacity,"World resource container is invalid or exceeds 64 MiB");
	PEWorldResources next={0};
	next.storage=malloc(length ? length : 1); next.storageLength=length;
	if (!next.storage) return fail(error,capacity,"Cannot allocate world resource container");
	memcpy(next.storage,bytes,length);
	if (!read_map(&next,next.storage,length))
	{ PEWorldResources_Dispose(&next); return fail(error,capacity,"Malformed resource map, duplicate resource, or resource budget exceeded"); }
	PEWorldResources_Dispose(output); *output=next; return true;
}

bool PEWorldResources_Load(const char* path,PEWorldResources* output,char* error,size_t capacity)
{
	FILE* file=fopen(path,"rb");
	if (!file) return fail(error,capacity,"Cannot open world resource container");
	long size=fseek(file,0,SEEK_END)==0 ? ftell(file) : -1;
	rewind(file);
	unsigned char* bytes=size>0 && size<=MAX_BYTES ? malloc((size_t)size) : NULL;
	bool read=bytes && fread(bytes,1,(size_t)size,file)==(size_t)size;
	fclose(file);
	bool ok=read && PEWorldResources_Decode(bytes,(size_t)size,output,error,capacity);
	free(bytes);
	if (!read) return fail(error,capacity,"World resource file is unreadable, empty, or over 64 MiB");
	return ok;
}
