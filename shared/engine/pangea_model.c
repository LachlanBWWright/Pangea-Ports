#include "pangea_engine.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>

void* PEModel_Allocate(PEModel* model,size_t count,size_t size)
{
	if (!model || !count || !size || model->allocatedBytes>PE_MAX_ASSET_BYTES || count>PE_MAX_ASSET_BYTES/size || count*size>PE_MAX_ASSET_BYTES-model->allocatedBytes) return NULL;
	void* allocation=calloc(count,size);
	if (allocation) model->allocatedBytes+=count*size;
	return allocation;
}

bool PEModel_Init(PEModel* model)
{
	memset(model,0,sizeof(*model));
	model->meshes=PEModel_Allocate(model,PE_MAX_MESHES,sizeof(PEMesh));
	model->materials=PEModel_Allocate(model,PE_MAX_MATERIALS,sizeof(PEMaterial));
	model->groups=PEModel_Allocate(model,PE_MAX_MESHES,sizeof(PEModelGroup));
	if (model->meshes && model->materials && model->groups) return true;
	PEModel_Dispose(model);
	return false;
}

void PEModel_Dispose(PEModel* model)
{
	for (int i=0;i<model->meshCount;i++) { free(model->meshes[i].vertices); free(model->meshes[i].indices); }
	for (int i=0;i<model->materialCount;i++) free(model->materials[i].rgba);
	free(model->meshes);
	free(model->materials);
	free(model->groups);
	memset(model,0,sizeof(*model));
}

PEMesh* PEModel_AddMesh(PEModel* model,uint32_t vertices,uint32_t triangles)
{
	if (!model || !model->meshes || !vertices || !triangles || vertices>1000000 || triangles>2000000 || model->meshCount>=PE_MAX_MESHES) return NULL;
	size_t previous=model->allocatedBytes;
	PEMesh next={0};
	next.vertices=PEModel_Allocate(model,vertices,sizeof(PEVertex));
	next.indices=PEModel_Allocate(model,triangles*3,sizeof(uint32_t));
	if (!next.vertices || !next.indices)
	{
		free(next.vertices); free(next.indices);
		model->allocatedBytes=previous;
		return NULL;
	}
	PEMesh* mesh=&model->meshes[model->meshCount++];
	*mesh=next;
	mesh->vertexCount=vertices;
	mesh->indexCount=triangles*3;
	mesh->material=-1;
	for (uint32_t i=0;i<vertices;i++)
	{
		mesh->vertices[i].color=(PEColor){1,1,1,1};
		mesh->vertices[i].normal.y=1;
	}
	return mesh;
}

bool PEModel_Validate(PEModel* model)
{
	if (!model || !model->meshes || !model->materials || !model->groups || model->meshCount<1 || model->meshCount>PE_MAX_MESHES ||
		model->materialCount<0 || model->materialCount>PE_MAX_MATERIALS) return false;
	model->hasBounds=false;
	memset(model->groups,0,PE_MAX_MESHES*sizeof(PEModelGroup));
	for (int i=0;i<model->meshCount;i++)
	{
		const PEMesh* mesh=&model->meshes[i];
		if (!mesh->vertices || !mesh->indices || !mesh->vertexCount || !mesh->indexCount || mesh->indexCount%3 ||
			mesh->group<0 || mesh->group>=PE_MAX_MESHES || mesh->material< -1 || mesh->material>=model->materialCount) return false;
		if (mesh->layerCount>4 || mesh->uvCount>4) return false;
		for (unsigned int layer=0;layer<mesh->layerCount;layer++)
			if (mesh->materials[layer]<0 || mesh->materials[layer]>=model->materialCount) return false;
		for (uint32_t j=0;j<mesh->indexCount;j++) if (mesh->indices[j]>=mesh->vertexCount) return false;
	}
	for (int i=0;i<model->meshCount;i++) for (uint32_t j=0;j<model->meshes[i].vertexCount;j++)
	{
		PEVertex* v=&model->meshes[i].vertices[j];
		if (!isfinite(v->position.x) || !isfinite(v->position.y) || !isfinite(v->position.z) ||
			!isfinite(v->normal.x) || !isfinite(v->normal.y) || !isfinite(v->normal.z) || !isfinite(v->u) || !isfinite(v->v) ||
			!isfinite(v->color.r) || !isfinite(v->color.g) || !isfinite(v->color.b) || !isfinite(v->color.a)) return false;
		for (int layer=0;layer<3;layer++) if (!isfinite(v->extraUV[layer][0]) || !isfinite(v->extraUV[layer][1])) return false;
		if (!model->hasBounds) { model->min=v->position; model->max=v->position; model->hasBounds=true; }
		PEModelGroup* group=&model->groups[model->meshes[i].group];
		if (!group->present) { group->min=v->position; group->max=v->position; group->present=true; }
		group->min.x=fminf(group->min.x,v->position.x); group->min.y=fminf(group->min.y,v->position.y); group->min.z=fminf(group->min.z,v->position.z);
		group->max.x=fmaxf(group->max.x,v->position.x); group->max.y=fmaxf(group->max.y,v->position.y); group->max.z=fmaxf(group->max.z,v->position.z);
		model->min.x=fminf(model->min.x,v->position.x); model->min.y=fminf(model->min.y,v->position.y); model->min.z=fminf(model->min.z,v->position.z);
		model->max.x=fmaxf(model->max.x,v->position.x); model->max.y=fmaxf(model->max.y,v->position.y); model->max.z=fmaxf(model->max.z,v->position.z);
	}
	return model->hasBounds;
}

bool PEModel_GroupBounds(const PEModel* model,int group,PEVector* min,PEVector* max)
{
	if (!model || !model->groups || !min || !max || group<0 || group>=PE_MAX_MESHES || !model->groups[group].present) return false;
	*min=model->groups[group].min; *max=model->groups[group].max;
	return true;
}
