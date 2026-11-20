#include "snapshot_codec.h"
#include <cmath>
#include <cstring>

SnapshotJSON Sandbox_EncodeVector(PEVector value) { return {value.x,value.y,value.z}; }

bool Sandbox_SnapshotNumber(const SnapshotJSON& value,float* output)
{
	if (!value.is_number()) return false;
	double number=value.get<double>();
	if (!std::isfinite(number) || std::abs(number)>10000000) return false;
	*output=static_cast<float>(number); return true;
}

bool Sandbox_DecodeVector(const SnapshotJSON& value,PEVector* output)
{
	return value.is_array() && value.size()==3 && Sandbox_SnapshotNumber(value[0],&output->x) &&
		Sandbox_SnapshotNumber(value[1],&output->y) && Sandbox_SnapshotNumber(value[2],&output->z);
}

bool Sandbox_SnapshotData(const SnapshotJSON& value,int depth,int* nodes)
{
	if (depth>16 || ++*nodes>4096) return false;
	if (value.is_null() || value.is_boolean()) return true;
	if (value.is_number_unsigned() && value.get<uint64_t>()>INT64_MAX) return false;
	if (value.is_number()) return std::isfinite(value.get<double>());
	if (value.is_string()) return value.get_ref<const std::string&>().size()<=8192;
	if (!value.is_array() && !value.is_object()) return false;
	for (auto iterator=value.begin();iterator!=value.end();++iterator)
	{
		if (value.is_object() && (iterator.key().empty() || iterator.key().size()>128)) return false;
		if (!Sandbox_SnapshotData(iterator.value(),depth+1,nodes)) return false;
	}
	return true;
}

SnapshotJSON Sandbox_EncodeActor(const SandboxActor& actor)
{
	std::string model=actor.model<0 ? "box" : gWorld.modelPaths[actor.model];
	return {{"model",model},{"group",actor.group},{"previous",{{"id",actor.handle.id},{"generation",actor.handle.generation}}},{"position",Sandbox_EncodeVector(actor.position)},
		{"velocity",Sandbox_EncodeVector(actor.velocity)},{"rotation",Sandbox_EncodeVector(actor.rotation)},
		{"scale",actor.scale},{"health",actor.health},{"gravity",actor.gravity},{"motion",actor.motion},
		{"layer",actor.layer},{"enabled",actor.enabled},{"collision",actor.collision},{"customBounds",actor.customBounds},{"meshCollision",actor.meshCollision},
		{"unlit",actor.unlit},{"sceneEntityID",actor.sceneEntityID},
		{"grounded",actor.grounded},{"contactNormal",Sandbox_EncodeVector(actor.contactNormal)},
		{"halfExtents",Sandbox_EncodeVector(actor.halfExtents)},
		{"bodyVersion",1},{"mask",actor.collisionMask},{"sensor",actor.sensor},{"vectorGravity",actor.vectorGravity},
		{"gravityVector",Sandbox_EncodeVector(actor.gravityVector)},{"groundUp",Sandbox_EncodeVector(actor.groundUp)},
		{"restitution",actor.restitution},{"friction",actor.friction},{"groundThreshold",actor.groundThreshold},
		{"color",{actor.color.r,actor.color.g,actor.color.b,actor.color.a}}};
}

bool Sandbox_DecodeActor(const SnapshotJSON& value,SandboxActor* actor,std::string* model)
{
	if (!value.is_object()) return false;
	const SnapshotJSON absent;
	auto field=[&](const char* name)->const SnapshotJSON& { auto entry=value.find(name); return entry==value.end() ? absent : *entry; };
	const auto& previous=field("previous");
	if (!previous.is_object() || !previous.contains("id") || !previous.contains("generation") ||
		!previous["id"].is_number_integer() || !previous["generation"].is_number_integer()) return false;
	int64_t oldID=previous["id"].get<int64_t>(),oldGeneration=previous["generation"].get<int64_t>();
	if (oldID<1 || oldID>SANDBOX_ACTORS || oldGeneration<1 || oldGeneration>UINT32_MAX) return false;
	if (!field("model").is_string() || !field("group").is_number_integer() || !field("motion").is_number_integer() ||
		!field("layer").is_number_integer() || !field("enabled").is_boolean() || !field("collision").is_boolean() || !field("customBounds").is_boolean() ||
		!field("meshCollision").is_boolean() || !field("unlit").is_boolean() || !field("sceneEntityID").is_string() || !field("grounded").is_boolean()) return false;
	*model=field("model").get<std::string>();
	if (model->empty() || model->size()>1023 || model->find('\0')!=std::string::npos) return false;
	int64_t group=field("group").get<int64_t>(),motion=field("motion").get<int64_t>(),layer=field("layer").get<int64_t>();
	if (group<0 || group>=PE_MAX_MESHES || motion<0 || motion>2 || layer<1 || layer>65535) return false;
	*actor={}; actor->active=true; actor->group=static_cast<int>(group); actor->motion=static_cast<int>(motion);
	actor->layer=static_cast<unsigned>(layer); actor->enabled=field("enabled").get<bool>();
	actor->collision=field("collision").get<bool>(); actor->customBounds=field("customBounds").get<bool>();
	actor->meshCollision=field("meshCollision").get<bool>();
	actor->unlit=field("unlit").get<bool>();
	actor->grounded=field("grounded").get<bool>();
	actor->collisionMask=1; actor->groundUp={0,1,0}; actor->groundThreshold=.5f;
	if (value.contains("bodyVersion"))
	{
		if (field("bodyVersion")!=1 || !field("mask").is_number_integer() || !field("sensor").is_boolean() ||
			!field("vectorGravity").is_boolean()) return false;
		int64_t mask=field("mask").get<int64_t>();
		if (mask<0 || mask>65535 || !Sandbox_DecodeVector(field("gravityVector"),&actor->gravityVector) ||
			!Sandbox_DecodeVector(field("groundUp"),&actor->groundUp)) return false;
		float length=actor->groundUp.x*actor->groundUp.x+actor->groundUp.y*actor->groundUp.y+actor->groundUp.z*actor->groundUp.z;
		if (std::abs(length-1)>0.001f) return false;
		const char* names[]={"restitution","friction","groundThreshold"};
		float* fields[]={&actor->restitution,&actor->friction,&actor->groundThreshold};
		for (int i=0;i<3;i++) if (!Sandbox_SnapshotNumber(field(names[i]),fields[i]) || *fields[i]<0 || *fields[i]>1) return false;
		actor->collisionMask=static_cast<unsigned>(mask); actor->sensor=field("sensor").get<bool>();
		actor->vectorGravity=field("vectorGravity").get<bool>();
	}
	const auto& entity=field("sceneEntityID").get_ref<const std::string&>();
	if (entity.size()>=sizeof(actor->sceneEntityID) || entity.find('\0')!=std::string::npos) return false;
	memcpy(actor->sceneEntityID,entity.c_str(),entity.size()+1);
	if (!Sandbox_DecodeVector(field("position"),&actor->position) || !Sandbox_DecodeVector(field("velocity"),&actor->velocity) ||
		!Sandbox_DecodeVector(field("rotation"),&actor->rotation) || !Sandbox_DecodeVector(field("halfExtents"),&actor->halfExtents) ||
		!Sandbox_DecodeVector(field("contactNormal"),&actor->contactNormal) ||
		!Sandbox_SnapshotNumber(field("scale"),&actor->scale) || actor->scale<=0 || !Sandbox_SnapshotNumber(field("health"),&actor->health) ||
		!Sandbox_SnapshotNumber(field("gravity"),&actor->gravity) || actor->halfExtents.x<=0 || actor->halfExtents.y<=0 || actor->halfExtents.z<=0) return false;
	const auto& color=field("color"); float channels[4];
	if (!color.is_array() || color.size()!=4) return false;
	for (int i=0;i<4;i++) if (!Sandbox_SnapshotNumber(color[i],&channels[i]) || channels[i]<0 || channels[i]>1) return false;
	actor->color={channels[0],channels[1],channels[2],channels[3]}; return true;
}
