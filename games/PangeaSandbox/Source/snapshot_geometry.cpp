#include "snapshot_geometry.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>

namespace
{
constexpr size_t Budget=SANDBOX_SNAPSHOT_BYTES;
const SnapshotJSON Absent;

const SnapshotJSON& Field(const SnapshotJSON& value,const char* name)
{
	if (!value.is_object()) return Absent;
	auto entry=value.find(name); return entry==value.end() ? Absent : *entry;
}

bool Integer(const SnapshotJSON& value,int minimum,int maximum,int* output)
{
	if (!value.is_number_integer()) return false;
	if (value.is_number_unsigned() && value.get<uint64_t>()>static_cast<uint64_t>(maximum)) return false;
	int64_t number=value.get<int64_t>();
	if (number<minimum || number>maximum) return false;
	*output=static_cast<int>(number); return true;
}

bool Numbers(const SnapshotJSON& value,float* output,size_t count)
{
	if (!value.is_array() || value.size()!=count) return false;
	for (size_t i=0;i<count;i++) if (!Sandbox_SnapshotNumber(value[i],output+i)) return false;
	return true;
}

bool Charge(size_t* used,size_t count,size_t size)
{
	if (count>Budget/size || *used>Budget-count*size) return false;
	*used+=count*size; return true;
}

bool Finite(float value) { return std::isfinite(value) && std::abs(value)<=10000000; }

bool ValidVertex(const PEVertex& v)
{
	const float channels[]={v.position.x,v.position.y,v.position.z,v.normal.x,v.normal.y,v.normal.z,v.u,v.v,
		v.color.r,v.color.g,v.color.b,v.color.a,v.extraUV[0][0],v.extraUV[0][1],v.extraUV[1][0],v.extraUV[1][1],v.extraUV[2][0],v.extraUV[2][1]};
	for (float channel:channels) if (!Finite(channel)) return false;
	return true;
}

int Hex(char c)
{
	if (c>='0' && c<='9') return c-'0';
	if (c>='a' && c<='f') return c-'a'+10;
	return -1;
}

bool DecodeMaterial(const SnapshotJSON& value,PEModel* model,PEMaterial* material,size_t* used)
{
	float color[4],uv[6]; int width,height,flags,render,blend;
	if (!Numbers(Field(value,"color"),color,4) || !Numbers(Field(value,"uv"),uv,6) ||
		!Integer(Field(value,"width"),0,4096,&width) || !Integer(Field(value,"height"),0,4096,&height) ||
		!Integer(Field(value,"flags"),0,INT32_MAX,&flags) || !Integer(Field(value,"renderFlags"),0,63,&render) ||
		!Integer(Field(value,"blend"),0,3,&blend) || !Field(value,"pixels").is_string()) return false;
	for (float channel:color) if (channel<0 || channel>1) return false;
	if (uv[5]<0 || uv[5]>1) return false;
	if ((width==0)!=(height==0)) return false;
	size_t bytes=static_cast<size_t>(width)*height*4;
	const auto& pixels=Field(value,"pixels").get_ref<const std::string&>();
	if (bytes>Budget/2 || pixels.size()!=bytes*2 || !Charge(used,bytes,2) || !Charge(used,1,512)) return false;
	material->color={color[0],color[1],color[2],color[3]};
	material->offsetU=uv[0]; material->offsetV=uv[1]; material->scaleU=uv[2]; material->scaleV=uv[3];
	material->rotationUV=uv[4];
	material->alphaCutoff=uv[5];
	material->width=width; material->height=height; material->flags=flags;
	material->renderFlags=render; material->blend=blend;
	if (!bytes) return true;
	material->rgba=static_cast<unsigned char*>(PEModel_Allocate(model,bytes,1));
	if (!material->rgba) return false;
	for (size_t i=0;i<bytes;i++)
	{
		int high=Hex(pixels[i*2]),low=Hex(pixels[i*2+1]);
		if (high<0 || low<0) return false;
		material->rgba[i]=static_cast<unsigned char>(high*16+low);
	}
	return true;
}

bool DecodeMesh(const SnapshotJSON& value,PEModel* model,size_t* used)
{
	const auto& vertices=Field(value,"vertices"); const auto& indices=Field(value,"indices");
	const auto& layers=Field(value,"layers"); int material,group,uv;
	if (!vertices.is_array() || vertices.empty() || !indices.is_array() || indices.empty() || indices.size()%3 ||
		!layers.is_array() || layers.size()>4 || !Integer(Field(value,"material"),-1,model->materialCount-1,&material) ||
		!Integer(Field(value,"group"),0,PE_MAX_MESHES-1,&group) || !Integer(Field(value,"uvCount"),0,4,&uv) ||
		!Charge(used,vertices.size(),576) || !Charge(used,indices.size(),12) || !Charge(used,1,256)) return false;
	PEMesh* mesh=PEModel_AddMesh(model,static_cast<uint32_t>(vertices.size()),static_cast<uint32_t>(indices.size()/3));
	if (!mesh) return false;
	mesh->material=material; mesh->group=group; mesh->uvCount=uv; mesh->layerCount=static_cast<unsigned>(layers.size());
	for (size_t i=0;i<layers.size();i++) if (!Integer(layers[i],0,model->materialCount-1,&mesh->materials[i])) return false;
	for (size_t i=0;i<vertices.size();i++)
	{
		float channels[18]; if (!Numbers(vertices[i],channels,18)) return false;
		PEVertex& vertex=mesh->vertices[i];
		vertex.position={channels[0],channels[1],channels[2]}; vertex.normal={channels[3],channels[4],channels[5]};
		vertex.u=channels[6]; vertex.v=channels[7]; vertex.color={channels[8],channels[9],channels[10],channels[11]};
		for (int layer=0;layer<3;layer++) for (int axis=0;axis<2;axis++) vertex.extraUV[layer][axis]=channels[12+layer*2+axis];
	}
	for (size_t i=0;i<indices.size();i++)
	{
		int index; if (!Integer(indices[i],0,static_cast<int>(mesh->vertexCount)-1,&index)) return false;
		mesh->indices[i]=static_cast<uint32_t>(index);
	}
	return true;
}

SnapshotJSON EncodeMaterial(const PEMaterial& m,bool includePixels=true)
{
	constexpr char hex[]="0123456789abcdef";
	size_t bytes=includePixels ? static_cast<size_t>(m.width)*m.height*4 : 0;
	std::string pixels(bytes*2,'0');
	for (size_t j=0;j<bytes;j++) { pixels[j*2]=hex[m.rgba[j]>>4]; pixels[j*2+1]=hex[m.rgba[j]&15]; }
	return {{"color",{m.color.r,m.color.g,m.color.b,m.color.a}},{"uv",{m.offsetU,m.offsetV,m.scaleU,m.scaleV,m.rotationUV,m.alphaCutoff}},
		{"width",m.width},{"height",m.height},{"flags",m.flags},{"renderFlags",m.renderFlags},{"blend",m.blend},{"pixels",pixels}};
}

bool SameMaterial(const PEMaterial& a,const PEMaterial& b)
{
	if (a.width!=b.width || a.height!=b.height || a.flags!=b.flags || a.renderFlags!=b.renderFlags || a.blend!=b.blend ||
		a.offsetU!=b.offsetU || a.offsetV!=b.offsetV || a.scaleU!=b.scaleU || a.scaleV!=b.scaleV || a.rotationUV!=b.rotationUV || a.alphaCutoff!=b.alphaCutoff ||
		a.color.r!=b.color.r || a.color.g!=b.color.g || a.color.b!=b.color.b || a.color.a!=b.color.a) return false;
	size_t bytes=static_cast<size_t>(a.width)*a.height*4;
	return !bytes || (a.rgba && b.rgba && memcmp(a.rgba,b.rgba,bytes)==0);
}
}

SnapshotJSON Sandbox_EncodeSnapshotModel(const PEModel& model)
{
	if (!model.meshes || !model.materials || model.meshCount<1 || model.meshCount>PE_MAX_MESHES ||
		model.materialCount<0 || model.materialCount>PE_MAX_MATERIALS) return nullptr;
	size_t used=256;
	for (int i=0;i<model.meshCount;i++)
	{
		const PEMesh& mesh=model.meshes[i];
		if (!mesh.vertices || !mesh.indices || !mesh.vertexCount || !mesh.indexCount || mesh.indexCount%3 ||
			mesh.layerCount>4 || mesh.uvCount>4 || !Charge(&used,mesh.vertexCount,576) ||
			!Charge(&used,mesh.indexCount,12) || !Charge(&used,1,256)) return nullptr;
		if (mesh.group<0 || mesh.group>=PE_MAX_MESHES || mesh.material< -1 || mesh.material>=model.materialCount) return nullptr;
		for (unsigned layer=0;layer<mesh.layerCount;layer++) if (mesh.materials[layer]<0 || mesh.materials[layer]>=model.materialCount) return nullptr;
		for (uint32_t j=0;j<mesh.vertexCount;j++) if (!ValidVertex(mesh.vertices[j])) return nullptr;
		for (uint32_t j=0;j<mesh.indexCount;j++) if (mesh.indices[j]>=mesh.vertexCount) return nullptr;
	}
	for (int i=0;i<model.materialCount;i++)
	{
		const PEMaterial& material=model.materials[i];
		if (material.width>4096 || material.height>4096 || (material.width==0)!=(material.height==0) ||
			(material.width && !material.rgba) || !Charge(&used,static_cast<size_t>(material.width)*material.height,8) ||
			!Charge(&used,1,512)) return nullptr;
		const float channels[]={material.color.r,material.color.g,material.color.b,material.color.a,
			material.offsetU,material.offsetV,material.scaleU,material.scaleV,material.rotationUV,material.alphaCutoff};
		for (float channel:channels) if (!Finite(channel)) return nullptr;
		if (material.color.r<0 || material.color.r>1 || material.color.g<0 || material.color.g>1 ||
			material.color.b<0 || material.color.b>1 || material.color.a<0 || material.color.a>1 ||
			material.alphaCutoff<0 || material.alphaCutoff>1 || material.flags>INT32_MAX || material.renderFlags>63 || material.blend>3) return nullptr;
	}
	SnapshotJSON materials=SnapshotJSON::array(),meshes=SnapshotJSON::array();
	for (int i=0;i<model.materialCount;i++)
		materials.push_back(EncodeMaterial(model.materials[i]));
	for (int i=0;i<model.meshCount;i++)
	{
		const PEMesh& m=model.meshes[i]; SnapshotJSON vertices=SnapshotJSON::array(),indices=SnapshotJSON::array(),layers=SnapshotJSON::array();
		for (unsigned layer=0;layer<m.layerCount;layer++) layers.push_back(m.materials[layer]);
		for (uint32_t j=0;j<m.vertexCount;j++)
		{
			const PEVertex& v=m.vertices[j]; vertices.push_back({v.position.x,v.position.y,v.position.z,v.normal.x,v.normal.y,v.normal.z,
				v.u,v.v,v.color.r,v.color.g,v.color.b,v.color.a,v.extraUV[0][0],v.extraUV[0][1],v.extraUV[1][0],v.extraUV[1][1],v.extraUV[2][0],v.extraUV[2][1]});
		}
		for (uint32_t j=0;j<m.indexCount;j++) indices.push_back(m.indices[j]);
		meshes.push_back({{"vertices",vertices},{"indices",indices},{"layers",layers},{"uvCount",m.uvCount},{"material",m.material},{"group",m.group}});
	}
	return {{"version",1},{"materials",materials},{"meshes",meshes}};
}

bool Sandbox_DecodeSnapshotModel(const SnapshotJSON& value,PEModel* output,char* error,size_t capacity)
{
	const auto& materials=Field(value,"materials"); const auto& meshes=Field(value,"meshes");
	bool valid=output && Field(value,"version")==1 && materials.is_array() && materials.size()<=PE_MAX_MATERIALS &&
		meshes.is_array() && !meshes.empty() && meshes.size()<=PE_MAX_MESHES;
	PEModel model={}; size_t used=256;
	if (valid) valid=PEModel_Init(&model);
	if (valid)
	{
		model.materialCount=static_cast<int>(materials.size());
		for (size_t i=0;i<materials.size() && valid;i++) valid=DecodeMaterial(materials[i],&model,&model.materials[i],&used);
		for (const auto& mesh:meshes) { if (!valid) break; valid=DecodeMesh(mesh,&model,&used); }
		if (valid) valid=PEModel_Validate(&model);
	}
	if (!valid)
	{
		PEModel_Dispose(&model);
		if (error && capacity) snprintf(error,capacity,"Invalid or oversized inline checkpoint geometry");
		return false;
	}
	*output=model; return true;
}

SnapshotJSON Sandbox_EncodeMaterialChanges(const PEModel& model,const PEModel& baseline)
{
	if (!model.materials || !baseline.materials || model.materialCount!=baseline.materialCount ||
		model.materialCount<0 || model.materialCount>PE_MAX_MATERIALS) return nullptr;
	size_t used=256; SnapshotJSON changes=SnapshotJSON::array();
	for (int i=0;i<model.materialCount;i++)
	{
		const PEMaterial& m=model.materials[i];
		if (m.width>4096 || m.height>4096 || (m.width==0)!=(m.height==0) || (m.width && !m.rgba)) return nullptr;
		if (SameMaterial(m,baseline.materials[i])) continue;
		const PEMaterial& original=baseline.materials[i];
		size_t bytes=static_cast<size_t>(m.width)*m.height*4;
		bool inherited=m.width==original.width && m.height==original.height &&
			(!bytes || (original.rgba && memcmp(m.rgba,original.rgba,bytes)==0));
		if ((!inherited && !Charge(&used,bytes,2)) || !Charge(&used,1,512)) return nullptr;
		SnapshotJSON material=EncodeMaterial(m,!inherited);
		material["inheritPixels"]=inherited;
		SnapshotJSON checked=material;
		if (inherited) { checked["width"]=0; checked["height"]=0; }
		PEModel check={}; size_t checkUsed=0;
		if (!PEModel_Init(&check)) return nullptr;
		check.materialCount=1;
		bool valid=DecodeMaterial(checked,&check,&check.materials[0],&checkUsed);
		PEModel_Dispose(&check);
		if (!valid) return nullptr;
		changes.push_back({{"index",i},{"material",material}});
	}
	return {{"version",1},{"count",model.materialCount},{"changes",changes}};
}

bool Sandbox_ApplyMaterialChanges(const SnapshotJSON& value,PEModel* model,char* error,size_t capacity)
{
	const auto& changes=Field(value,"changes"); int count=0;
	bool valid=model && model->materials && Field(value,"version")==1 &&
		Integer(Field(value,"count"),0,PE_MAX_MATERIALS,&count) && count==model->materialCount &&
		changes.is_array() && changes.size()<=static_cast<size_t>(count);
	PEModel staged={}; bool seen[PE_MAX_MATERIALS]={},inherited[PE_MAX_MATERIALS]={}; size_t used=256,newBytes=0,oldBytes=0;
	if (valid) valid=PEModel_Init(&staged);
	if (valid)
	{
		staged.materialCount=count;
		for (const auto& change:changes)
		{
			int index;
			if (!Integer(Field(change,"index"),0,count-1,&index) || seen[index]) { valid=false; break; }
			SnapshotJSON material=Field(change,"material");
			if (!Field(material,"inheritPixels").is_boolean()) { valid=false; break; }
			inherited[index]=Field(material,"inheritPixels").get<bool>();
			if (inherited[index])
			{
				if (Field(material,"width")!=model->materials[index].width || Field(material,"height")!=model->materials[index].height ||
					Field(material,"pixels")!="") { valid=false; break; }
				material["width"]=0; material["height"]=0;
			}
			if (!DecodeMaterial(material,&staged,&staged.materials[index],&used)) { valid=false; break; }
			seen[index]=true;
			if (inherited[index]) continue;
			newBytes+=static_cast<size_t>(staged.materials[index].width)*staged.materials[index].height*4;
			oldBytes+=static_cast<size_t>(model->materials[index].width)*model->materials[index].height*4;
		}
		valid=valid && oldBytes<=model->allocatedBytes && newBytes<=PE_MAX_ASSET_BYTES &&
			model->allocatedBytes-oldBytes<=PE_MAX_ASSET_BYTES-newBytes;
	}
	if (valid)
	{
		for (int i=0;i<count;i++) if (seen[i])
		{
			if (inherited[i])
			{
				staged.materials[i].rgba=model->materials[i].rgba;
				staged.materials[i].width=model->materials[i].width; staged.materials[i].height=model->materials[i].height;
			}
			else free(model->materials[i].rgba);
			model->materials[i]=staged.materials[i]; staged.materials[i].rgba=nullptr;
		}
		model->allocatedBytes=model->allocatedBytes-oldBytes+newBytes;
	}
	PEModel_Dispose(&staged);
	if (!valid && error && capacity) snprintf(error,capacity,"Invalid or oversized checkpoint material changes");
	return valid;
}
