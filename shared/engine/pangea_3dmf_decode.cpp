#include "pangea_engine.h"
#include "3DMFInternal.h"
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <exception>

static uint32_t word(const std::string& bytes,size_t offset)
{
	const auto* p=reinterpret_cast<const unsigned char*>(bytes.data()+offset);
	return uint32_t(p[0])<<24 | uint32_t(p[1])<<16 | uint32_t(p[2])<<8 | p[3];
}

static bool budget(size_t amount,size_t* allocated)
{
	if (amount>PE_MAX_ASSET_BYTES-*allocated) return false;
	*allocated+=amount;
	return true;
}

static bool mesh_chunk(const std::string& bytes,size_t offset,size_t size,size_t* allocated)
{
	if (size<52) return false;
	uint32_t triangles=word(bytes,offset),vertices=word(bytes,offset+16);
	if (!triangles || triangles>2000000 || !vertices || vertices>1000000 || word(bytes,offset+8) || word(bytes,offset+12)) return false;
	size_t indexBytes=vertices<=255 ? 1 : vertices<=65535 ? 2 : 4;
	return size==52+size_t(vertices)*12+size_t(triangles)*3*indexBytes &&
		budget(size_t(vertices)*sizeof(PEVertex)+size_t(triangles)*12,allocated);
}

static bool texture_chunk(const std::string& bytes,size_t offset,size_t size,bool mipmap,size_t* allocated)
{
	size_t header=mipmap ? 32 : 28;
	if (size<header) return false;
	uint32_t width=word(bytes,offset+(mipmap ? 16 : 0)),height=word(bytes,offset+(mipmap ? 20 : 4));
	uint32_t row=word(bytes,offset+(mipmap ? 24 : 8)),type=word(bytes,offset+(mipmap ? 4 : 16));
	uint32_t bitOrder=word(bytes,offset+(mipmap ? 8 : 20));
	unsigned int pixelBytes=type==kQ3PixelTypeRGB16 || type==kQ3PixelTypeARGB16 ? 2 :
		type==kQ3PixelTypeRGB32 || type==kQ3PixelTypeARGB32 ? 4 : 0;
	if (!pixelBytes || !width || !height || width>4096 || height>4096 || row<width*pixelBytes || bitOrder!=kQ3EndianBig ||
		(mipmap && (word(bytes,offset) || word(bytes,offset+28)))) return false;
	size_t image=(size_t(row)*height+3)&~size_t(3);
	return image==size-header && budget(size_t(width)*height*4,allocated);
}

static bool chunks(const std::string& bytes,size_t start,size_t end,int depth,size_t* allocated,int* meshes,int* work)
{
	if (depth>64) return false;
	int groups=0;
	for (size_t offset=start;offset<end;)
	{
		if (end-offset<8 || --*work<0) return false;
		uint32_t type=word(bytes,offset),size=word(bytes,offset+4);
		// Nanosaur's Diloph file uses Pomme's legacy top-level early EOF marker.
		if (!type) return !size && !depth && !groups && *meshes>0;
		size_t payload=offset+8;
		if (size>end-payload) return false;
		if (type==0x636e7472)
		{
			if (!chunks(bytes,payload,payload+size,depth+groups+1,allocated,meshes,work)) return false;
		}
		else if (type==0x62676e67) { if (++groups+depth>64) return false; }
		else if (type==0x656e6467) { if (size || --groups<0) return false; }
		else if (type==0x746d7368)
		{
			if (++*meshes>PE_MAX_MESHES || !mesh_chunk(bytes,payload,size,allocated)) return false;
		}
		else if (type==0x7478706d || type==0x74786d6d)
		{
			if (!texture_chunk(bytes,payload,size,type==0x74786d6d,allocated)) return false;
		}
		else if (type==0x7266726e)
		{
			if (size!=4 || word(bytes,16)) return false;
			size_t toc=word(bytes,20);
			if (!toc || toc>bytes.size()-36) return false;
			uint32_t count=word(bytes,toc+32);
			if (count>(bytes.size()-toc-36)/16) return false;
			bool found=false;
			for (uint32_t i=0;i<count;i++)
			{
				size_t entry=toc+36+size_t(i)*16;
				if (word(bytes,entry)!=word(bytes,payload)) continue;
				size_t target=word(bytes,entry+8);
				if (word(bytes,entry+4) || target<24 || target>=offset || offset-target<8) return false;
				// Forward/self references can recurse indefinitely in the legacy parser.
				if (word(bytes,target)!=0x636e7472 || word(bytes,target+4)>offset-target-8) return false;
				size_t referencedBytes=*allocated; int referencedMeshes=*meshes;
				if (!chunks(bytes,target+8,target+8+word(bytes,target+4),depth+groups+1,&referencedBytes,&referencedMeshes,work)) return false;
				found=true;
			}
			if (!found) return false;
		}
		offset=payload+size;
	}
	return groups==0;
}

void PE3DMF_Close(TQ3MetaFile* file)
{
	if (!file) return;
	// The public disposer assumes every texture finished decoding.
	for (int i=0;i<file->numTextures;i++) if (file->textures[i].pixmap) Q3Pixmap_Dispose(file->textures[i].pixmap);
	file->numTextures=0;
	Q3MetaFile_Dispose(file);
}

TQ3MetaFile* PE3DMF_Open(const char* path,char* error,size_t capacity)
{
	TQ3MetaFile* file=nullptr;
	try
	{
		std::ifstream input(path,std::ios::binary|std::ios::ate);
		std::streamoff length=input.tellg();
		if (!input || length<24 || length>PE_MAX_ASSET_BYTES)
		{ std::snprintf(error,capacity,"3DMF is missing, truncated or exceeds 64 MiB"); return nullptr; }
		std::string bytes(size_t(length),'\0');
		input.seekg(0); input.read(bytes.data(),length);
		size_t allocated=0; int meshes=0,work=65536;
		if (!input || word(bytes,0)!=0x33444d46 || word(bytes,4)!=16 || !chunks(bytes,24,bytes.size(),0,&allocated,&meshes,&work))
		{ std::snprintf(error,capacity,"3DMF structure, references or allocation sizes are invalid"); return nullptr; }
		std::istringstream stream(std::move(bytes));
		file=__Q3Alloc<TQ3MetaFile>(1,0x33444d46);
		Q3MetaFileParser(stream,*file).Parse3DMF();
		return file;
	}
	catch (const std::exception& failure)
	{
		PE3DMF_Close(file);
		std::snprintf(error,capacity,"3DMF decode failed: %s",failure.what());
		return nullptr;
	}
}
