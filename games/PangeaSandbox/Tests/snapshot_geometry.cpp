#include "snapshot_geometry.h"
#include <cassert>
#include <cmath>
#include <cstring>

static void Create(PEModel* model)
{
	assert(PEModel_Init(model)); model->materialCount=1;
	auto& material=model->materials[0];
	material.color={1,.5f,.25f,.75f}; material.width=1; material.height=1;
	material.rgba=static_cast<unsigned char*>(PEModel_Allocate(model,4,1)); assert(material.rgba);
	memcpy(material.rgba,"RGBA",4); material.scaleU=2; material.scaleV=3; material.rotationUV=.7f;
	material.alphaCutoff=.4f;
	material.renderFlags=PE_RENDER_ENV_SPHERE|PE_RENDER_UV_SCALE;
	auto* mesh=PEModel_AddMesh(model,3,1); assert(mesh);
	mesh->group=7; mesh->material=0; mesh->layerCount=1; mesh->materials[0]=0; mesh->uvCount=4;
	mesh->vertices[1].position.x=5; mesh->vertices[2].position.z=9;
	mesh->vertices[0].extraUV[2][1]=.6f; mesh->indices[1]=1; mesh->indices[2]=2;
	assert(PEModel_Validate(model));
}

int main()
{
	PEModel source={},restored={},baseline={}; Create(&source); Create(&baseline);
	char error[256]="";
	auto encoded=Sandbox_EncodeSnapshotModel(source); assert(!encoded.is_null());
	assert(Sandbox_DecodeSnapshotModel(encoded,&restored,error,sizeof(error)));
	assert(restored.meshes[0].vertices[0].extraUV[2][1]==.6f && restored.groups[7].present);
	assert(restored.max.x==5 && restored.max.z==9 && restored.materials[0].rotationUV==.7f);
	assert(restored.materials[0].alphaCutoff==.4f);
	assert(restored.materials[0].renderFlags==(PE_RENDER_ENV_SPHERE|PE_RENDER_UV_SCALE));
	assert(memcmp(restored.materials[0].rgba,"RGBA",4)==0 && restored.allocatedBytes==source.allocatedBytes);
	PEModel_Dispose(&restored);
	auto unchanged=Sandbox_EncodeMaterialChanges(source,baseline); assert(unchanged["changes"].empty());
	source.materials[0].rotationUV=1.3f;
	source.materials[0].alphaCutoff=.8f;
	auto delta=Sandbox_EncodeMaterialChanges(source,baseline);
	assert(delta["changes"][0]["material"]["inheritPixels"]==true);
	unsigned char* pixels=baseline.materials[0].rgba; size_t allocated=baseline.allocatedBytes;
	assert(Sandbox_ApplyMaterialChanges(delta,&baseline,error,sizeof(error)));
	assert(baseline.materials[0].rotationUV==1.3f && baseline.materials[0].rgba==pixels && baseline.allocatedBytes==allocated);
	assert(baseline.materials[0].alphaCutoff==.8f);
	source.materials[0].rgba[0]=42;
	delta=Sandbox_EncodeMaterialChanges(source,baseline);
	assert(delta["changes"][0]["material"]["inheritPixels"]==false);
	assert(Sandbox_ApplyMaterialChanges(delta,&baseline,error,sizeof(error)) && baseline.materials[0].rgba[0]==42);
	auto invalid=delta; invalid["changes"].push_back(invalid["changes"][0]);
	pixels=baseline.materials[0].rgba;
	assert(!Sandbox_ApplyMaterialChanges(invalid,&baseline,error,sizeof(error)) && baseline.materials[0].rgba==pixels);
	invalid=encoded; invalid["meshes"][0]["indices"][0]=999;
	assert(!Sandbox_DecodeSnapshotModel(invalid,&restored,error,sizeof(error)) && !restored.meshes);
	invalid=encoded; invalid["materials"][0]["pixels"]="zzzzzzzz";
	assert(!Sandbox_DecodeSnapshotModel(invalid,&restored,error,sizeof(error)));
	invalid=encoded; invalid["materials"][0]["renderFlags"]=64;
	assert(!Sandbox_DecodeSnapshotModel(invalid,&restored,error,sizeof(error)));
	source.meshes[0].vertices[0].position.x=NAN;
	assert(Sandbox_EncodeSnapshotModel(source).is_null());
	PEModel_Dispose(&source); PEModel_Dispose(&baseline);
}
