#include "snapshot_codec.h"
#include "mesh_collision.h"
#include "snapshot_animation.h"
#include "snapshot_extensions.h"
#include "engine_limits.h"
#include "snapshot_geometry.h"
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <cmath>
#include <memory>
#include <algorithm>
#include <filesystem>
#include <set>
#include <map>

static_assert(SANDBOX_ACTORS<=PANGEA_SCRIPT_OBJECT_CAPACITY);

static char* copyText(const std::string& value)
{
	char* text=static_cast<char*>(malloc(value.size()+1));
	if (text) memcpy(text,value.c_str(),value.size()+1);
	return text;
}

struct StagedAnimation
{
	PEAnimation rig={};
	PEAnimationPlayer player={};
	char source[1024]={};
	SandboxPreparedAnimation* prepared=nullptr;
	~StagedAnimation() { Sandbox_AnimationDiscardPrepared(prepared); PEAnimation_Dispose(&rig); }
};

static void disposeWorld(SandboxWorld* world)
{
	if (!world) return;
	PETerrain_Dispose(&world->terrain);
	for (int i=0;i<world->modelCount;i++) PEModel_Dispose(&world->models[i]);
	delete world;
}

bool Sandbox_CaptureSnapshot(const char* controller,char** output,char* error,size_t capacity)
{
	*output=nullptr;
	if (!gSession.packaged || gSession.currentScene<0 || gSession.pendingScene>=0)
	{ snprintf(error,capacity,"Snapshots require an active package scene without a pending transition"); return false; }
	SnapshotJSON state=SnapshotJSON::parse(controller,nullptr,false);
	int nodes=0;
	if (state.is_discarded() || !Sandbox_SnapshotData(state,0,&nodes))
	{ snprintf(error,capacity,"Controller state exceeds its plain-data schema budget"); return false; }
	if (static_cast<size_t>(gWorld.terrain.config.samplesX)*gWorld.terrain.config.samplesZ>SANDBOX_SNAPSHOT_BYTES/2)
	{ snprintf(error,capacity,"Terrain heightfield exceeds the 1 MiB checkpoint budget"); return false; }
	SnapshotJSON actors=SnapshotJSON::array();
	SnapshotJSON models=SnapshotJSON::array();
	std::map<int,int> modelIDs;
	size_t modelJSONBytes=0;
	for (const auto& actor:gWorld.actors)
	{
		if (!actor.active || !PangeaScript_ObjectExists(actor.handle)) continue;
		if (PangeaScript_GetObjectDefinition(actor.handle))
		{ snprintf(error,capacity,"Definition-backed actors cannot be checkpointed by this host"); return false; }
		const PEAnimation* rig=nullptr;
		if (Sandbox_AnimationInfo(&actor,&rig) && !Sandbox_AnimationSource(&actor))
		{
			size_t keys=0;
			for (int c=0;c<rig->clipCount;c++) for (int b=0;b<rig->boneCount;b++) keys+=rig->clips[c].tracks[b].count;
			if (keys>SANDBOX_SNAPSHOT_BYTES/48 || rig->vertexCount>SANDBOX_SNAPSHOT_BYTES/2)
			{ snprintf(error,capacity,"Animation rig exceeds the 1 MiB checkpoint budget"); return false; }
		}
		auto value=Sandbox_EncodeActor(actor);
		value["animation"]=Sandbox_EncodeAnimation(actor);
		if (actor.model>=0)
		{
			auto found=modelIDs.find(actor.model);
			if (found==modelIDs.end())
			{
				std::string path="@mesh";
				SnapshotJSON encoded;
				if (strcmp(gWorld.modelPaths[actor.model],"@mesh"))
				{
					auto relative=std::filesystem::path(gWorld.modelPaths[actor.model]).lexically_relative(gSession.package.root);
					if (relative.empty() || relative.is_absolute() || *relative.begin()=="..")
					{ snprintf(error,capacity,"Snapshot model must be inside the package root"); return false; }
					path=relative.generic_string();
					std::unique_ptr<SandboxWorld,decltype(&disposeWorld)> baseline(new(std::nothrow) SandboxWorld{},disposeWorld);
					int slot;
					if (!baseline || !Sandbox_LoadModelInto(baseline.get(),gWorld.modelPaths[actor.model],&slot,error,capacity)) return false;
					encoded=Sandbox_EncodeMaterialChanges(gWorld.models[actor.model],baseline->models[slot]);
				}
				else encoded=Sandbox_EncodeSnapshotModel(gWorld.models[actor.model]);
				if (encoded.is_null()) { snprintf(error,capacity,"Model geometry or material changes exceed the portable checkpoint budget"); return false; }
				modelJSONBytes+=encoded.dump().size();
				if (modelJSONBytes>=SANDBOX_SNAPSHOT_BYTES) { snprintf(error,capacity,"Model geometry exceeds the portable checkpoint budget"); return false; }
				int id=static_cast<int>(models.size()); modelIDs[actor.model]=id;
				models.push_back({{"path",path},{path=="@mesh" ? "geometry" : "materialChanges",std::move(encoded)}});
			}
			value["model"]="@checkpoint:"+std::to_string(modelIDs[actor.model]);
		}
		actors.push_back(std::move(value));
	}
	const auto& terrain=gWorld.terrain.config;
	SnapshotJSON heights=SnapshotJSON::array();
	for (size_t i=0;gWorld.terrain.heights && i<static_cast<size_t>(terrain.samplesX)*terrain.samplesZ;i++) heights.push_back(gWorld.terrain.heights[i]);
	auto extensions=Sandbox_EncodeExtensions();
	if (extensions.is_null()) { snprintf(error,capacity,"Cannot checkpoint an invalid transform hierarchy"); return false; }
	SnapshotJSON value={{"version",1},{"package",gSession.package.id},{"scene",gSession.package.scenes[gSession.currentScene].id},
		{"models",std::move(models)},
		{"extensions",std::move(extensions)},
		{"controller",std::move(state)},{"actors",std::move(actors)},{"camera",Sandbox_EncodeVector(gWorld.camera)},
		{"target",Sandbox_EncodeVector(gWorld.target)},{"fov",gWorld.fov},{"time",gSession.levelTime},{"frame",gSession.levelFrame},
		{"paused",gSession.physicsPaused},{"title",gWorld.title},
		{"terrain",{{"samplesX",terrain.samplesX},{"samplesZ",terrain.samplesZ},{"sizeX",terrain.sizeX},{"sizeZ",terrain.sizeZ},
			{"chunkSize",terrain.chunkSize},{"cellsPerChunk",terrain.cellsPerChunk},
			{"color",{terrain.color.r,terrain.color.g,terrain.color.b,terrain.color.a}},{"heights",std::move(heights)}}}};
	if (gWorld.terrain.splits)
	{
		SnapshotJSON splits=SnapshotJSON::array();
		for (size_t i=0;i<static_cast<size_t>(terrain.samplesX-1)*(terrain.samplesZ-1);i++) splits.push_back(gWorld.terrain.splits[i]);
		value["terrain"]["splits"]=std::move(splits);
	}
	std::string text=value.dump(-1,' ',false,SnapshotJSON::error_handler_t::replace);
	if (text.size()>=SANDBOX_SNAPSHOT_BYTES)
	{ snprintf(error,capacity,"Checkpoint exceeds the 1 MiB checkpoint budget"); return false; }
	*output=copyText(text);
	if (!*output) snprintf(error,capacity,"Cannot allocate checkpoint");
	return *output!=nullptr;
}

static bool terrainFromJSON(const SnapshotJSON& value,PETerrain* output,char* error,size_t capacity)
{
	if (!value.is_object()) return false;
	auto config=gWorld.terrain.config;
	const char* integers[]={"samplesX","samplesZ","cellsPerChunk"};
	unsigned int* fields[]={&config.samplesX,&config.samplesZ,&config.cellsPerChunk};
	for (int i=0;i<3;i++)
	{
		auto field=value.find(integers[i]);
		if (field==value.end() || !field->is_number_integer()) return false;
		int64_t number=field->get<int64_t>();
		if (number<1 || number>1025) return false;
		*fields[i]=static_cast<unsigned int>(number);
	}
	auto sx=value.find("sizeX"),sz=value.find("sizeZ"),chunk=value.find("chunkSize"),heights=value.find("heights"),color=value.find("color");
	if (sx==value.end() || sz==value.end() || chunk==value.end() || heights==value.end() || color==value.end() ||
		!Sandbox_SnapshotNumber(*sx,&config.sizeX) || !Sandbox_SnapshotNumber(*sz,&config.sizeZ) || !Sandbox_SnapshotNumber(*chunk,&config.chunkSize) ||
		!heights->is_array() || heights->size()!=static_cast<size_t>(config.samplesX)*config.samplesZ || !color->is_array() || color->size()!=4) return false;
	float channels[4];
	for (int i=0;i<4;i++) if (!Sandbox_SnapshotNumber((*color)[i],&channels[i]) || channels[i]<0 || channels[i]>1) return false;
	config.color={channels[0],channels[1],channels[2],channels[3]};
	std::vector<float> samples(heights->size());
	for (size_t i=0;i<samples.size();i++) if (!Sandbox_SnapshotNumber((*heights)[i],&samples[i])) return false;
	if (!PETerrain_Create(&config,samples.data(),output,error,capacity)) return false;
	auto splits=value.find("splits");
	if (splits!=value.end())
	{
		if (!splits->is_array() || splits->size()!=static_cast<size_t>(config.samplesX-1)*(config.samplesZ-1)) return false;
		std::vector<uint8_t> values(splits->size());
		for (size_t i=0;i<values.size();i++)
		{
			if (!(*splits)[i].is_number_integer() || ((*splits)[i]!=0 && (*splits)[i]!=1)) return false;
			values[i]=(*splits)[i].get<uint8_t>();
		}
		if (!PETerrain_SetSplits(output,values.data(),values.size(),error,capacity)) return false;
	}
	return true;
}

static bool stageActors(const SnapshotJSON& values,const SnapshotJSON& savedModels,SandboxWorld* world,std::vector<SandboxActor>* actors,
	std::vector<std::unique_ptr<StagedAnimation>>* animations,char* error,size_t capacity)
{
	if (!values.is_array() || values.size()>static_cast<size_t>(Sandbox_LimitsActors())) return false;
	std::vector<std::string> loaded;
	size_t collisionTriangles=0;
	size_t animationMemory=0;
	std::set<int> previousIDs;
	std::set<std::string> entityIDs;
	std::vector<int> inlineSlots;
	for (int i=0;i<gSession.scene.assetCount;i++)
	{
		int index;
		if (!Sandbox_LoadModelInto(world,gSession.scene.assets[i].path,&index,error,capacity)) return false;
		loaded.emplace_back(gSession.scene.assets[i].path);
	}
	if (!savedModels.is_null())
	{
		if (!savedModels.is_array() || savedModels.size()>static_cast<size_t>(Sandbox_LimitsModels())) return false;
		for (const auto& saved:savedModels)
		{
			if (!saved.is_object() || !saved.contains("path") || !saved["path"].is_string()) return false;
			auto path=saved["path"].get<std::string>(); char resolved[1024]="@mesh";
			if (path!="@mesh" && !PEPackage_Resolve(&gSession.package,path.c_str(),resolved,sizeof(resolved))) return false;
			auto found=path=="@mesh" ? loaded.end() : std::find(loaded.begin(),loaded.end(),resolved);
			if (path!="@mesh")
			{
				int slot;
				if (found==loaded.end())
				{
					if (!Sandbox_LoadModelInto(world,resolved,&slot,error,capacity)) return false;
					loaded.emplace_back(resolved);
				}
				else slot=static_cast<int>(found-loaded.begin());
				if (!saved.contains("materialChanges") || !Sandbox_ApplyMaterialChanges(saved["materialChanges"],&world->models[slot],error,capacity)) return false;
				inlineSlots.push_back(slot); continue;
			}
			if (!saved.contains("geometry")) return false;
			int slot=found==loaded.end() ? world->modelCount : static_cast<int>(found-loaded.begin());
			if (slot>=Sandbox_LimitsModels()) return false;
			PEModel decoded={}; if (!Sandbox_DecodeSnapshotModel(saved["geometry"],&decoded,error,capacity)) return false;
			size_t used=decoded.allocatedBytes;
			for (int i=0;i<world->modelCount;i++) if (i!=slot) used+=world->models[i].allocatedBytes;
			if (used>Sandbox_LimitsModelBytes()) { PEModel_Dispose(&decoded); return false; }
			if (slot==world->modelCount) { world->modelCount++; loaded.emplace_back(resolved); world->modelVersions[slot]=Sandbox_NextModelVersion(); }
			else PEModel_Dispose(&world->models[slot]);
			world->models[slot]=decoded; snprintf(world->modelPaths[slot],sizeof(world->modelPaths[slot]),"%s",resolved);
			inlineSlots.push_back(slot);
		}
	}
	for (const auto& value:values)
	{
		SandboxActor actor; std::string model;
		if (!Sandbox_DecodeActor(value,&actor,&model)) return false;
		if (!previousIDs.insert(value["previous"]["id"].get<int>()).second ||
			(actor.sceneEntityID[0] && !entityIDs.insert(actor.sceneEntityID).second)) return false;
		actor.model=-1;
		if (model!="box")
		{
			if (model.rfind("@checkpoint:",0)==0)
			{
				std::string digits=model.substr(12);
				if (digits.empty() || digits.size()>3 || digits.find_first_not_of("0123456789")!=std::string::npos) return false;
				unsigned slot=0; for (char digit:digits) slot=slot*10+static_cast<unsigned>(digit-'0');
				if (slot>=inlineSlots.size()) return false;
				actor.model=inlineSlots[slot];
			}
			else
			{
			char resolved[1024];
			if (!PEPackage_Resolve(&gSession.package,model.c_str(),resolved,sizeof(resolved))) return false;
			auto existing=std::find(loaded.begin(),loaded.end(),resolved);
			if (existing!=loaded.end()) actor.model=static_cast<int>(existing-loaded.begin());
			else
			{
				if (!Sandbox_LoadModelInto(world,resolved,&actor.model,error,capacity)) return false;
				loaded.emplace_back(resolved);
			}
			}
			PEVector low,high;
			if (!PEModel_GroupBounds(&world->models[actor.model],actor.group,&low,&high)) return false;
		}
		if (actor.meshCollision)
		{
			if (actor.model<0 || actor.motion!=2) return false;
			size_t count=0;
			const auto& model=world->models[actor.model];
			for (int i=0;i<model.meshCount;i++) if (model.meshes[i].group==actor.group) count+=model.meshes[i].indexCount/3;
			if (!count || count>SANDBOX_COLLISION_TRIANGLES-collisionTriangles) return false;
			collisionTriangles+=count; actor.collisionModelVersion=world->modelVersions[actor.model];
		}
		auto animation=std::make_unique<StagedAnimation>();
		const auto saved=value.find("animation"); const SnapshotJSON absent;
		if (!Sandbox_DecodeAnimation(saved==value.end() ? absent : *saved,actor.model<0 ? nullptr : &world->models[actor.model],
			&animation->rig,&animation->player,error,capacity)) return false;
		if (!Sandbox_AnimationSnapshotSource(saved==value.end() ? absent : *saved,animation->source,sizeof(animation->source))) return false;
		if (animation->rig.boneCount)
		{
			size_t memory=PEAnimation_Memory(&animation->rig);
			if (memory>64*1024*1024-animationMemory) return false;
			animationMemory+=memory;
		}
		animations->push_back(std::move(animation));
		actors->push_back(actor);
	}
	size_t modelBytes=0;
	for (int i=0;i<world->modelCount;i++) modelBytes+=world->models[i].allocatedBytes;
	if (modelBytes>Sandbox_LimitsModelBytes()) return false;
	return true;
}

bool Sandbox_RestoreSnapshot(const char* source,size_t length,char** controller,PangeaScriptObjectHandle* handles,int* count,char* error,size_t capacity)
{
	*controller=nullptr; *count=0;
	if (!gSession.packaged || length>=SANDBOX_SNAPSHOT_BYTES || gSession.pendingScene>=0)
	{ snprintf(error,capacity,"Checkpoint requires an active package, no transition and fewer than 1048576 bytes"); return false; }
	bool tooDeep=false;
	auto value=SnapshotJSON::parse(source,source+length,[&](int depth,SnapshotJSON::parse_event_t,SnapshotJSON&) { if (depth>24) tooDeep=true; return depth<=24; },false);
	if (tooDeep || !value.is_object()) { snprintf(error,capacity,"Invalid checkpoint JSON or nesting depth"); return false; }
	const SnapshotJSON absent;
	auto field=[&](const char* name)->const SnapshotJSON& { auto entry=value.find(name); return entry==value.end() ? absent : *entry; };
	if (field("version")!=1 || field("package")!=gSession.package.id || field("scene")!=gSession.package.scenes[gSession.currentScene].id)
	{ snprintf(error,capacity,"Checkpoint version, package or scene does not match"); return false; }
	int nodes=0; PEVector camera,target; float fov,time;
	if (!Sandbox_SnapshotData(field("controller"),0,&nodes) || !Sandbox_DecodeVector(field("camera"),&camera) ||
		!Sandbox_DecodeVector(field("target"),&target) || !Sandbox_SnapshotNumber(field("fov"),&fov) || fov<1 || fov>179 ||
		!Sandbox_SnapshotNumber(field("time"),&time) || time<0 || !field("frame").is_number_unsigned() || field("frame").get<uint64_t>()>UINT32_MAX ||
		!field("paused").is_boolean() || !field("title").is_string() || field("title").get_ref<const std::string&>().size()>=sizeof(gWorld.title))
	{ snprintf(error,capacity,"Invalid checkpoint controller, camera or clock schema"); return false; }
	std::unique_ptr<SandboxWorld,decltype(&disposeWorld)> next(new(std::nothrow) SandboxWorld{},disposeWorld);
	std::vector<SandboxActor> actors;
	std::vector<std::unique_ptr<StagedAnimation>> animations;
	SandboxSnapshotExtensions extensions;
	if (!next || !terrainFromJSON(field("terrain"),&next->terrain,error,capacity) || !stageActors(field("actors"),field("models"),next.get(),&actors,&animations,error,capacity))
	{ if (!error[0]) snprintf(error,capacity,"Invalid checkpoint terrain, actor or asset schema"); return false; }
	if (!Sandbox_DecodeExtensions(value,field("actors"),&extensions))
	{ snprintf(error,capacity,"Invalid checkpoint engine extension schema"); return false; }
	std::vector<std::array<float,16>> jointMatrices(extensions.transforms.size());
	for (size_t i=0;i<extensions.transforms.size();i++)
	{
		const auto& state=extensions.transforms[i];
		if (state.attached && state.joint>=0 && state.joint>=animations[extensions.parents[i]]->rig.boneCount)
		{ snprintf(error,capacity,"Checkpoint attachment references a missing animation joint"); return false; }
		if (state.attached && state.joint>=0 && !PEAnimation_JointMatrix(&animations[extensions.parents[i]]->rig,
			&animations[extensions.parents[i]]->player,state.joint,jointMatrices[i].data()))
		{ snprintf(error,capacity,"Checkpoint attachment joint transform is invalid"); return false; }
	}
	if (!Sandbox_ValidateSnapshotTransforms(extensions,actors,jointMatrices))
	{ snprintf(error,capacity,"Checkpoint transform hierarchy exceeds finite matrix range"); return false; }
	for (size_t i=0;i<animations.size();i++)
	{
		auto& animation=*animations[i];
		if (!animation.rig.boneCount) continue;
		animation.prepared=Sandbox_AnimationPrepare(&next->models[actors[i].model],&animation.rig,&animation.player,
			animation.source,error,capacity);
		if (!animation.prepared) return false;
	}
	char* restored=copyText(field("controller").dump());
	if (!restored) { snprintf(error,capacity,"Cannot allocate controller state"); return false; }
	int nativeCount=0;
	for (auto& actor:gWorld.actors) if (actor.active && PangeaScript_ObjectExists(actor.handle)) nativeCount++;
	if (nativeCount!=PangeaScript_GetRegisteredObjectCount())
	{ free(restored); snprintf(error,capacity,"Checkpoint cannot replace actors owned by another host"); return false; }
	// Replacement retires the whole graph; child destroy callbacks must not mutate publication.
	for (auto& actor:gWorld.actors)
		if (actor.active && PangeaScript_ObjectExists(actor.handle)) PangeaScript_ClearObjectOwnership(actor.handle);
	Sandbox_ResetSceneGraphics(); Sandbox_Clear();
	gSession.actionCount=0; gSession.generation++; Sandbox_UIReset();
	gWorld.terrain=next->terrain; next->terrain={};
	gWorld.modelCount=next->modelCount; gWorld.previewModel=-1;
	memset(gSession.assetNames,0,sizeof(gSession.assetNames));
	for (int i=0;i<next->modelCount;i++)
	{
		gWorld.models[i]=next->models[i]; next->models[i]={}; gWorld.modelVersions[i]=next->modelVersions[i];
		memcpy(gWorld.modelPaths[i],next->modelPaths[i],sizeof(gWorld.modelPaths[i]));
		for (int j=0;j<gSession.scene.assetCount;j++) if (!strcmp(gWorld.modelPaths[i],gSession.scene.assets[j].path))
			snprintf(gSession.assetNames[i],sizeof(gSession.assetNames[i]),"%s",gSession.scene.assets[j].id);
	}
	for (size_t i=0;i<actors.size();i++)
	{
		auto& actor=actors[i];
		char id[64]="box";
		if (actor.model>=0) Sandbox_ModelID(actor.model,actor.group,id,sizeof(id));
		PangeaScriptObjectHandle handle;
		if (Sandbox_Spawn(id,actor.position.x,actor.position.y,actor.position.z,&handle)!=PANGEA_SCRIPT_OK)
		{
			free(restored); gSession.paused=true; snprintf(error,capacity,"Actor registration failed during checkpoint publication");
			snprintf(gSession.error,sizeof(gSession.error),"%s",error); return false;
		}
		actor.handle=handle; *Sandbox_Actor(handle)=actor; handles[(*count)++]=handle;
		if (animations[i]->prepared)
		{
			Sandbox_AnimationCommitPrepared(Sandbox_Actor(handle),animations[i]->prepared);
			animations[i]->prepared=nullptr;
		}
	}
	gWorld.camera=camera; gWorld.target=target; gWorld.fov=fov;
	if (!extensions.present)
	{ gSandboxViews[0].camera=camera; gSandboxViews[0].target=target; gSandboxViews[0].fov=fov; }
	if (!Sandbox_PublishExtensions(extensions,handles))
	{ free(restored); gSession.paused=true; snprintf(error,capacity,"Cannot publish checkpoint transforms"); return false; }
	snprintf(gWorld.title,sizeof(gWorld.title),"%s",field("title").get_ref<const std::string&>().c_str());
	gSession.levelTime=time; gSession.levelFrame=field("frame").get<uint32_t>(); gSession.physicsPaused=field("paused").get<bool>();
	gSession.paused=false; gSession.error[0]='\0';
	*controller=restored; return true;
}
