#include "pangea_asset_reader.h"
#include <stdio.h>

static PEMesh* read_geometry(PEReader* r,PEModel* model,int group)
{
	uint32_t type=PERead_U32(r),layers=PERead_U32(r),materials[4];
	for (int i=0;i<4;i++) materials[i]=PERead_U32(r);
	PERead_U32(r);
	uint32_t vertices=PERead_U32(r),triangles=PERead_U32(r);
	PERead_Bytes(r,16);
	if (!r->valid || type || layers>4 || (layers && materials[0]>=(uint32_t)model->materialCount)) return NULL;
	if ((size_t)vertices*12+(size_t)triangles*12>r->size-r->offset) return NULL;
	PEMesh* mesh=PEModel_AddMesh(model,vertices,triangles);
	if (!mesh) return NULL;
	mesh->material=layers ? (int)materials[0] : -1;
	mesh->layerCount=layers;
	for (unsigned int i=0;i<layers;i++)
	{
		if (materials[i]>=(uint32_t)model->materialCount) return NULL;
		mesh->materials[i]=(int)materials[i];
	}
	mesh->group=group;
	return mesh;
}

static bool read_array(PEReader* r,PEMesh* mesh,unsigned int tag)
{
	if (!mesh) return false;
	size_t bytes=tag==10 ? (size_t)mesh->indexCount*4 : (size_t)mesh->vertexCount*(tag==6 || tag==7 ? 12 : tag==8 ? 8 : 4);
	if (!r->valid || r->offset>r->size || bytes>r->size-r->offset) return false;
	if (tag==10)
	{
		for (uint32_t i=0;i<mesh->indexCount;i++)
		{
			mesh->indices[i]=PERead_U32(r);
			if (mesh->indices[i]>=mesh->vertexCount) return false;
		}
		return r->valid;
	}
	for (uint32_t i=0;i<mesh->vertexCount;i++)
	{
		PEVertex* v=&mesh->vertices[i];
		if (tag==6 || tag==7)
		{
			PEVector vector={PERead_Float(r),PERead_Float(r),PERead_Float(r)};
			if (tag==6) v->position=vector; else v->normal=vector;
		}
		else if (tag==8)
		{
			float u=PERead_Float(r),value=PERead_Float(r);
			if (!mesh->uvCount) { v->u=u; v->v=value; }
			else { v->extraUV[mesh->uvCount-1][0]=u; v->extraUV[mesh->uvCount-1][1]=value; }
		}
		else if (tag==9)
		{
			const unsigned char* color=PERead_Bytes(r,4);
			if (!color) return false;
			v->color.r*=color[0]/255.f; v->color.g*=color[1]/255.f;
			v->color.b*=color[2]/255.f; v->color.a*=color[3]/255.f;
		}
	}
	if (tag==8) mesh->uvCount++;
	return r->valid;
}

static bool decode(PEReader* r,PEModel* model)
{
	PEMesh* mesh=NULL;
	PEMaterial* material=NULL;
	int depth=0,group=-1;
	unsigned int arrays=0;
	while (r->valid && r->offset<r->size)
	{
		uint32_t tag=PERead_U32(r);
		if (tag==0)
		{
			if (model->materialCount>=PE_MAX_MATERIALS) return false;
			material=&model->materials[model->materialCount++];
			material->color=(PEColor){1,1,1,1};
			material->flags=PERead_U32(r);
		}
		else if (tag==1)
		{
			if (!material) return false;
			material->color=(PEColor){PERead_Float(r),PERead_Float(r),PERead_Float(r),PERead_Float(r)};
		}
		else if (tag==2 || tag==13)
		{
			if (!material || !PERead_Texture(r,model,material,tag==13)) return false;
		}
		else if (tag==3) { if (depth++==0) group++; if (depth>64) return false; }
		else if (tag==4) { if (--depth<0) return false; }
		else if (tag==5)
		{
			if (mesh && (arrays&17)!=17) return false;
			mesh=read_geometry(r,model,group<0 ? 0 : group); arrays=0;
			if (!mesh) return false;
		}
		else if (tag>=6 && tag<=10)
		{
			unsigned int bit=1u<<(tag-6);
			if ((arrays&bit) && tag!=8) return false;
			if (tag==8 && (!mesh || mesh->uvCount>=4)) return false;
			if (!read_array(r,mesh,tag)) return false;
			arrays|=bit;
		}
		else if (tag==12) { if (!mesh) return false; PERead_Bytes(r,28); }
		else if (tag==11) return r->valid && depth==0 && mesh && (arrays&17)==17;
		else return false;
	}
	return false;
}

bool PEModel_DecodeBG3D(const unsigned char* bytes,size_t size,PEModel* output,char* error,size_t capacity)
{
	PEModel next={0};
	PEReader reader={bytes,size,20,true};
	if (!bytes || size<20 || size>PE_MAX_ASSET_BYTES || memcmp(bytes,"BG3D",4) || !PEModel_Init(&next) || !decode(&reader,&next) || !PEModel_Validate(&next))
	{
		PEModel_Dispose(&next);
		snprintf(error,capacity,"Invalid, unsupported or over-budget BG3D data near byte %zu",reader.offset);
		return false;
	}
	PEModel_Dispose(output);
	*output=next;
	return true;
}
