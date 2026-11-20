#include "pangea_engine.h"
#include "Pomme.h"
#include "PommeFiles.h"
#include "PommeInit.h"
#include "QD3D.h"
#include <cstdio>
#include <exception>
#include <cstring>
#include <cmath>
#include <cstdlib>

TQ3MetaFile* PE3DMF_Open(const char* path,char* error,size_t capacity);
void PE3DMF_Close(TQ3MetaFile* file);
extern "C" bool PEResource_Preflight(const char* path,char* error,size_t capacity);

static bool copy_texture(PEModel* model,const TQ3Pixmap* source,PEMaterial* material)
{
	if (!source || !source->image || !source->width || !source->height || source->width>4096 || source->height>4096) return false;
	bool packed=source->pixelType==kQ3PixelTypeRGB16 || source->pixelType==kQ3PixelTypeARGB16;
	bool wide=source->pixelType==kQ3PixelTypeRGB32 || source->pixelType==kQ3PixelTypeARGB32;
	if ((!packed && !wide) || source->rowBytes<source->width*(packed ? 2 : 4)) return false;
	material->rgba=static_cast<unsigned char*>(PEModel_Allocate(model,(size_t)source->width*source->height,4));
	if (!material->rgba) return false;
	material->width=source->width; material->height=source->height;
	material->color={1,1,1,1};
	for (unsigned int y=0;y<source->height;y++) for (unsigned int x=0;x<source->width;x++)
	{
		unsigned char* out=material->rgba+((size_t)y*source->width+x)*4;
		const unsigned char* in=source->image+(size_t)y*source->rowBytes+x*(packed ? 2 : 4);
		uint32_t value=0;
		if (packed) { uint16_t pixel; std::memcpy(&pixel,in,2); value=pixel; }
		else std::memcpy(&value,in,4);
		if (packed)
		{
			out[0]=((value>>10)&31)*255/31; out[1]=((value>>5)&31)*255/31; out[2]=(value&31)*255/31;
			out[3]=source->pixelType==kQ3PixelTypeRGB16 || (value&32768) ? 255 : 0;
		}
		else { out[0]=value>>16; out[1]=value>>8; out[2]=value; out[3]=source->pixelType==kQ3PixelTypeRGB32 ? 255 : value>>24; }
	}
	return true;
}

static bool copy_mesh(PEModel* model,const TQ3TriMeshData* source,int group)
{
	if (!source || source->numPoints<=0 || source->numTriangles<=0) return false;
	PEMesh* mesh=PEModel_AddMesh(model,source->numPoints,source->numTriangles);
	if (!mesh) return false;
	mesh->group=group;
	if (source->texturingMode!=kQ3TexturingModeOff)
	{
		if (source->internalTextureID<0 || source->internalTextureID>=model->materialCount) return false;
		mesh->material=source->internalTextureID;
	}
	for (uint32_t i=0;i<mesh->vertexCount;i++)
	{
		PEVertex* v=&mesh->vertices[i];
		v->position={source->points[i].x,source->points[i].y,source->points[i].z};
		v->color={source->diffuseColor.r,source->diffuseColor.g,source->diffuseColor.b,source->diffuseColor.a};
		if (source->hasVertexNormals) v->normal={source->vertexNormals[i].x,source->vertexNormals[i].y,source->vertexNormals[i].z};
		if (source->vertexUVs) { v->u=source->vertexUVs[i].u; v->v=source->vertexUVs[i].v; }
		if (source->hasVertexColors)
		{
			v->color.r*=source->vertexColors[i].r; v->color.g*=source->vertexColors[i].g;
			v->color.b*=source->vertexColors[i].b; v->color.a*=source->vertexColors[i].a;
		}
		if (!std::isfinite(v->position.x) || !std::isfinite(v->position.y) || !std::isfinite(v->position.z) ||
			!std::isfinite(v->normal.x) || !std::isfinite(v->normal.y) || !std::isfinite(v->normal.z) || !std::isfinite(v->u) || !std::isfinite(v->v)) return false;
	}
	for (uint32_t i=0;i<mesh->indexCount;i++)
	{
		uint32_t index=source->triangles[i/3].pointIndices[i%3];
		if (index>=mesh->vertexCount) return false;
		mesh->indices[i]=index;
	}
	return true;
}

bool PEModel_Load3DMF(const char* path,PEModel* output,char* error,size_t capacity)
{
	TQ3MetaFile* file=PE3DMF_Open(path,error,capacity);
	if (!file) return false;
	PEModel next={};
	bool valid=PEModel_Init(&next) && file->numMeshes>0 && file->numMeshes<=PE_MAX_MESHES && file->numTextures>=0 && file->numTextures<=PE_MAX_MATERIALS;
	for (int i=0;valid && i<file->numTextures;i++)
	{
		next.materialCount++;
		valid=copy_texture(&next,file->textures[i].pixmap,&next.materials[i]);
		if (file->textures[i].boundaryU==kQ3ShaderUVBoundaryClamp) next.materials[i].flags|=PE_MATERIAL_CLAMP_U;
		if (file->textures[i].boundaryV==kQ3ShaderUVBoundaryClamp) next.materials[i].flags|=PE_MATERIAL_CLAMP_V;
	}
	if (file->numTopLevelGroups>0)
	{
		for (int group=0;valid && group<file->numTopLevelGroups;group++)
			for (int i=0;valid && i<file->topLevelGroups[group].numMeshes;i++) valid=copy_mesh(&next,file->topLevelGroups[group].meshes[i],group);
	}
	else for (int i=0;valid && i<file->numMeshes;i++) valid=copy_mesh(&next,file->meshes[i],0);
	PE3DMF_Close(file);
	valid=valid && PEModel_Validate(&next);
	if (!valid)
	{
		PEModel_Dispose(&next);
		std::snprintf(error,capacity,"3DMF geometry is invalid or exceeds the model budget");
		return false;
	}
	PEModel_Dispose(output);
	*output=next;
	return true;
}

bool PEResource_Inspect(const char* path,int* types,int* resources,char* error,size_t capacity)
{
	if (!PEResource_Preflight(path,error,capacity)) return false;
	short ref=-1;
	try
	{
		fs::path logical(path);
		if (logical.extension()==".rsrc") logical.replace_extension("");
		FSSpec spec=Pomme::Files::HostPathToFSSpec(logical);
		ref=FSpOpenResFile(&spec,fsRdPerm);
		if (ref<0) { std::snprintf(error,capacity,"Cannot open resource fork: %s",path); return false; }
		*types=Count1Types(); *resources=0;
		for (int i=1;i<=*types;i++)
		{
			ResType type=0;
			Get1IndType(&type,i);
			*resources+=Count1Resources(type);
		}
		CloseResFile(ref);
		return true;
	}
	catch (const std::exception& failure)
	{
		if (ref>=0) { try { CloseResFile(ref); } catch (const std::exception&) {} }
		std::snprintf(error,capacity,"Resource decode failed: %s",failure.what());
		return false;
	}
}

extern "C" bool PEAssets_Init(char* error,size_t capacity)
{
	try { Pomme::Init(); return true; }
	catch (const std::exception& failure) { std::snprintf(error,capacity,"Resource initialization failed: %s",failure.what()); return false; }
}

extern "C" void PEAssets_Shutdown(void) { Pomme::Shutdown(); }

bool PEResource_Read(const char* path,const char type[4],int id,unsigned char** bytes,size_t* length,char* error,size_t capacity)
{
	short ref=-1;
	Handle resource=nullptr;
	*bytes=nullptr; *length=0;
	if (!PEResource_Preflight(path,error,capacity)) return false;
	try
	{
		fs::path logical(path);
		if (logical.extension()==".rsrc") logical.replace_extension("");
		FSSpec spec=Pomme::Files::HostPathToFSSpec(logical);
		ref=FSpOpenResFile(&spec,fsRdPerm);
		if (ref<0) { std::snprintf(error,capacity,"Cannot open resource fork"); return false; }
		ResType code=(uint32_t)(unsigned char)type[0]<<24 | (uint32_t)(unsigned char)type[1]<<16 | (uint32_t)(unsigned char)type[2]<<8 | (unsigned char)type[3];
		short count=Count1Resources(code);
		for (int i=1;i<=count;i++)
		{
			resource=Get1IndResource(code,i);
			if (!resource) continue;
			short resourceID; ResType resourceType; char name[256];
			GetResInfo(resource,&resourceID,&resourceType,name);
			if (resourceID!=id) { ReleaseResource(resource); resource=nullptr; continue; }
			Size size=GetHandleSize(resource);
			if (size>=0 && size<=PE_MAX_ASSET_BYTES) *bytes=static_cast<unsigned char*>(std::malloc(size ? size : 1));
			if (*bytes) { if (size) std::memcpy(*bytes,*resource,size); *length=size; }
			ReleaseResource(resource); resource=nullptr;
			break;
		}
		CloseResFile(ref); ref=-1;
		if (*bytes) return true;
		std::snprintf(error,capacity,"Resource ID is missing or over budget");
		return false;
	}
	catch (const std::exception& failure)
	{
		if (resource) { try { ReleaseResource(resource); } catch (const std::exception&) {} }
		if (ref>=0) { try { CloseResFile(ref); } catch (const std::exception&) {} }
		std::free(*bytes); *bytes=nullptr; *length=0;
		std::snprintf(error,capacity,"Resource read failed: %s",failure.what()); return false;
	}
}

extern "C" bool PEAssets_PathAllowed(const char* path,const char* approved)
{
	try
	{
		fs::path resolved=fs::weakly_canonical(fs::absolute(path));
		if (approved[0] && resolved==fs::weakly_canonical(fs::absolute(approved))) return true;
		fs::path relative=resolved.lexically_relative(fs::weakly_canonical(fs::current_path()));
		return !relative.empty() && !relative.is_absolute() && *relative.begin()!="..";
	}
	catch (const std::exception&) { return false; }
}

extern "C" bool PEAssets_ResourcePathAllowed(const char* path,const char* approved)
{
	try
	{
		fs::path physical(path);
		if (physical.extension()!=".rsrc") physical+=".rsrc";
		return PEAssets_PathAllowed(physical.string().c_str(),approved);
	}
	catch (const std::exception&) { return false; }
}

extern "C" bool PEAssets_ResourcePathAllowedInRoot(const char* path,const char* root)
{
	try
	{
		fs::path physical(path);
		if (physical.extension()!=".rsrc") physical+=".rsrc";
		fs::path resolved=fs::weakly_canonical(fs::absolute(physical));
		fs::path relative=resolved.lexically_relative(fs::canonical(root));
		return !relative.empty() && !relative.is_absolute() && *relative.begin()!="..";
	}
	catch (const std::exception&) { return false; }
}

extern "C" bool PEAssets_PrepareEntry(const char* entry,char* local,size_t localCapacity,char* asset,size_t assetCapacity,char* error,size_t capacity)
{
	try
	{
		fs::path absolute=fs::absolute(entry).lexically_normal();
		if (!fs::is_regular_file(absolute)) { std::snprintf(error,capacity,"Missing Lua entrypoint: %s",entry); return false; }
		if (asset[0])
		{
			std::string resolved=fs::absolute(asset).lexically_normal().string();
			if (resolved.size()>=assetCapacity) { std::snprintf(error,capacity,"Asset path is too long"); return false; }
			std::snprintf(asset,assetCapacity,"%s",resolved.c_str());
		}
		std::string filename=absolute.filename().string();
		if (filename.size()>=localCapacity) { std::snprintf(error,capacity,"Entrypoint filename is too long"); return false; }
		fs::current_path(absolute.parent_path());
		std::snprintf(local,localCapacity,"%s",filename.c_str());
		return true;
	}
	catch (const std::exception& failure) { std::snprintf(error,capacity,"Package path failed: %s",failure.what()); return false; }
}

extern "C" bool PEAssets_SetRoot(const char* path,char* error,size_t capacity)
{
	try { fs::current_path(path); return true; }
	catch (const std::exception& failure) { std::snprintf(error,capacity,"Package root failed: %s",failure.what()); return false; }
}

extern "C" bool PEAssets_GetRoot(char* output,size_t capacity)
{
	try
	{
		std::string path=fs::current_path().string();
		if (path.size()>=capacity) return false;
		std::memcpy(output,path.c_str(),path.size()+1); return true;
	}
	catch (const std::exception&) { return false; }
}
