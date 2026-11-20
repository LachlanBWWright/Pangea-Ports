#include "pangea_package.h"
#include "json.hpp"
#include <filesystem>
#include <fstream>
#include <cstdio>
#include <cstring>
#include <cmath>

using JSON=nlohmann::json;
namespace fs=std::filesystem;

static bool text(const JSON& parent,const char* key,char* output,size_t capacity)
{
	if (!parent.is_object() || !parent.contains(key) || !parent[key].is_string()) return false;
	const std::string& value=parent[key].get_ref<const std::string&>();
	if (value.empty() || value.size()>=capacity || value.find('\0')!=std::string::npos) return false;
	std::memcpy(output,value.c_str(),value.size()+1);
	return true;
}

static bool identifier(const char* text)
{
	if (!std::strcmp(text,".") || !std::strcmp(text,"..")) return false;
	for (const unsigned char* p=reinterpret_cast<const unsigned char*>(text);*p;p++)
		if (!((*p>='a' && *p<='z') || (*p>='A' && *p<='Z') || (*p>='0' && *p<='9') || *p=='_' || *p=='-' || *p=='.')) return false;
	return text[0]!=0;
}

static bool number(const JSON& parent,const char* key,float* output,float min,float max)
{
	if (!parent.is_object() || !parent.contains(key) || !parent[key].is_number()) return false;
	double value=parent[key].get<double>();
	if (!std::isfinite(value) || value<min || value>max) return false;
	*output=float(value); return true;
}

static bool integer(const JSON& parent,const char* key,unsigned int* output,unsigned int min,unsigned int max)
{
	if (!parent.is_object() || !parent.contains(key) || !parent[key].is_number()) return false;
	double value=parent[key].get<double>();
	if (!std::isfinite(value) || value<min || value>max || std::floor(value)!=value) return false;
	*output=unsigned(value); return true;
}

static bool limits(const JSON& json,PEPackageLimits* output)
{
	*output={256,16,128u*1024u*1024u};
	if (!json.contains("limits")) return true;
	const auto& values=json["limits"];
	if (!values.is_object()) return false;
	for (auto field=values.begin();field!=values.end();++field)
		if (field.key()!="actors" && field.key()!="models" && field.key()!="modelBytes") return false;
	return (!values.contains("actors") || integer(values,"actors",&output->actors,1,2048)) &&
		(!values.contains("models") || integer(values,"models",&output->models,1,128)) &&
		(!values.contains("modelBytes") || integer(values,"modelBytes",&output->modelBytes,1024u*1024u,1024u*1024u*1024u));
}

static bool script_budgets(const JSON& json,PEPackageScriptBudgets* output)
{
	*output={16u*1024u*1024u,1000000,100000,50000,1000000};
	if (!json.contains("scriptBudgets")) return true;
	const auto& values=json["scriptBudgets"];
	if (!values.is_object()) return false;
	for (auto field=values.begin();field!=values.end();++field)
		if (field.key()!="memoryBytes" && field.key()!="loadInstructions" && field.key()!="eventInstructions" && field.key()!="frameInstructions" && field.key()!="aggregateFrameInstructions") return false;
	return (!values.contains("memoryBytes") || integer(values,"memoryBytes",&output->memoryBytes,1024u*1024u,512u*1024u*1024u)) &&
		(!values.contains("loadInstructions") || integer(values,"loadInstructions",&output->loadInstructions,1000,500000000)) &&
		(!values.contains("eventInstructions") || integer(values,"eventInstructions",&output->eventInstructions,1000,500000000)) &&
		(!values.contains("frameInstructions") || integer(values,"frameInstructions",&output->frameInstructions,1000,5000000)) &&
		(!values.contains("aggregateFrameInstructions") || integer(values,"aggregateFrameInstructions",&output->aggregateFrameInstructions,1000,50000000)) &&
		output->aggregateFrameInstructions>=output->frameInstructions;
}

static bool read(const fs::path& path,JSON* output)
{
	std::ifstream input(path,std::ios::binary|std::ios::ate);
	auto length=input.tellg();
	if (!input || length<2 || length>4*1024*1024) return false;
	std::string source(size_t(length),'\0'); input.seekg(0); input.read(source.data(),length);
	if (!input) return false;
	bool exceeded=false;
	JSON::parser_callback_t guard=[&exceeded](int depth,JSON::parse_event_t,JSON&){
		if (depth>32) exceeded=true;
		return depth<=32;
	};
	*output=JSON::parse(source,guard,false);
	return !exceeded && output->is_object() && !output->is_discarded();
}

bool PEPackage_Resolve(const PEPackage* package,const char* path,char* output,size_t capacity)
{
	try
	{
		fs::path relative(path);
		if (relative.empty() || relative.is_absolute()) return false;
		fs::path root=fs::canonical(package->root),resolved=fs::weakly_canonical(root/relative);
		fs::path inside=resolved.lexically_relative(root);
		std::string value=resolved.string();
		if (inside.empty() || inside.is_absolute() || *inside.begin()==".." || value.size()>=capacity) return false;
		std::memcpy(output,value.c_str(),value.size()+1); return true;
	}
	catch (const std::exception&) { return false; }
}

static bool manifest(const JSON& json,PEPackage* next)
{
	if (!limits(json,&next->limits) || !script_budgets(json,&next->scriptBudgets)) return false;
	unsigned int version;
	char initial[64],entry[512],resolved[1024];
	if (!integer(json,"version",&version,1,1) || !text(json,"id",next->id,sizeof(next->id)) || !identifier(next->id) ||
		!text(json,"name",next->name,sizeof(next->name)) || !text(json,"entry",entry,sizeof(entry)) ||
		!text(json,"initialScene",initial,sizeof(initial)) || !integer(json,"tickRate",&next->tickRate,1,240) ||
		!PEPackage_Resolve(next,entry,next->entry,sizeof(next->entry)) || !json.contains("scenes") || !json["scenes"].is_array()) return false;
	const auto& scenes=json["scenes"];
	if (scenes.empty() || scenes.size()>PE_MAX_SCENES) return false;
	next->initialScene=-1;
	for (const auto& scene:scenes)
	{
		PESceneEntry* out=&next->scenes[next->sceneCount];
		if (!text(scene,"id",out->id,sizeof(out->id)) || !identifier(out->id) || !text(scene,"name",out->name,sizeof(out->name)) ||
			!text(scene,"file",out->path,sizeof(out->path)) || !text(scene,"controller",out->controller,sizeof(out->controller)) ||
			!identifier(out->controller) || !PEPackage_Resolve(next,out->path,resolved,sizeof(resolved))) return false;
		for (int i=0;i<next->sceneCount;i++) if (!std::strcmp(next->scenes[i].id,out->id)) return false;
		if (!std::strcmp(out->id,initial)) next->initialScene=next->sceneCount;
		next->sceneCount++;
	}
	return next->initialScene>=0;
}

bool PEPackage_Load(const char* path,PEPackage* output,char* error,size_t capacity)
{
	try
	{
		PEPackage next={}; JSON json;
		std::string root=fs::canonical(fs::absolute(path).parent_path()).string();
		std::string manifestPath=fs::absolute(path).lexically_normal().string();
		bool valid=root.size()<sizeof(next.root) && manifestPath.size()<sizeof(next.manifest);
		if (valid) std::memcpy(next.root,root.c_str(),root.size()+1);
		if (valid) std::memcpy(next.manifest,manifestPath.c_str(),manifestPath.size()+1);
		if (valid && read(path,&json) && manifest(json,&next)) { *output=next; return true; }
		std::snprintf(error,capacity,"Invalid version-1 package manifest, paths or scene catalog"); return false;
	}
	catch (const std::exception& failure) { std::snprintf(error,capacity,"Package read failed: %s",failure.what()); return false; }
}

static bool vector(const JSON& json,PEVector* out)
{
	return number(json,"x",&out->x,-10000000,10000000) && number(json,"y",&out->y,-10000000,10000000) && number(json,"z",&out->z,-10000000,10000000);
}

#include "pangea_scene_entities.inc"

static bool terrain(const JSON& json,PETerrain* output,char* error,size_t capacity)
{
	PETerrainConfig c={}; c.color={.28f,.42f,.32f,1};
	if (!integer(json,"samplesX",&c.samplesX,2,1025) || !integer(json,"samplesZ",&c.samplesZ,2,1025) ||
		!integer(json,"cellsPerChunk",&c.cellsPerChunk,1,256) || !number(json,"sizeX",&c.sizeX,1,10000000) ||
		!number(json,"sizeZ",&c.sizeZ,1,10000000) || !number(json,"chunkSize",&c.chunkSize,1,10000000) ||
		!json.contains("heights") || !json["heights"].is_array() || json["heights"].size()!=size_t(c.samplesX)*c.samplesZ) return false;
	std::vector<float> heights; heights.reserve(json["heights"].size());
	for (const auto& value:json["heights"])
	{
		if (!value.is_number()) return false;
		double height=value.get<double>();
		if (!std::isfinite(height) || std::abs(height)>10000000) return false;
		heights.push_back(float(height));
	}
	std::vector<uint8_t> splits;
	if (json.contains("splits"))
	{
		const auto& values=json["splits"];
		if (!values.is_array() || values.size()!=size_t(c.samplesX-1)*(c.samplesZ-1)) return false;
		splits.reserve(values.size());
		for (const auto& value:values)
		{
			if (!value.is_number_integer() || value.get<int64_t>()<0 || value.get<int64_t>()>1) return false;
			splits.push_back(value.get<uint8_t>());
		}
	}
	if (!PETerrain_Create(&c,heights.data(),output,error,capacity)) return false;
	if (splits.empty() || PETerrain_SetSplits(output,splits.data(),splits.size(),error,capacity)) return true;
	PETerrain_Dispose(output); return false;
}

static bool scene_data(const PEPackage* package,const JSON& json,PESceneData* next,char* error,size_t capacity)
{
	unsigned int version;
	if (!integer(json,"version",&version,1,1) || !json.contains("terrain") || !terrain(json["terrain"],&next->terrain,error,capacity)) return false;
	next->background={.055f,.075f,.1f,1};
	if (json.contains("colliders"))
	{
		if (!json["colliders"].is_array() || json["colliders"].size()>PE_MAX_COLLIDERS) return false;
		for (const auto& value:json["colliders"])
		{
			PEBox* box=&next->boxes[next->boxCount++];
			if (!value.is_object() || !value.contains("min") || !value.contains("max") || !vector(value["min"],&box->min) ||
				!vector(value["max"],&box->max) || !integer(value,"layer",&box->layer,1,65535) ||
				box->min.x>=box->max.x || box->min.y>=box->max.y || box->min.z>=box->max.z) return false;
		}
	}
	if (json.contains("assets"))
	{
		if (!json["assets"].is_array() || json["assets"].size()>PE_MAX_SCENE_ASSETS) return false;
		for (const auto& value:json["assets"])
		{
			PEAsset* asset=&next->assets[next->assetCount++]; char path[512];
			if (!text(value,"id",asset->id,sizeof(asset->id)) || !identifier(asset->id) || !text(value,"file",path,sizeof(path)) ||
				!PEPackage_Resolve(package,path,asset->path,sizeof(asset->path))) return false;
			for (int i=0;i<next->assetCount-1;i++) if (!std::strcmp(next->assets[i].id,asset->id)) return false;
		}
	}
	return scene_entities(json,next);
}

bool PEScene_Load(const PEPackage* package,int index,PESceneData* output,char* error,size_t capacity)
{
	PESceneData next={};
	try
	{
		char path[1024]; JSON json;
		bool valid=index>=0 && index<package->sceneCount && PEPackage_Resolve(package,package->scenes[index].path,path,sizeof(path)) && read(path,&json);
		if (valid && scene_data(package,json,&next,error,capacity)) { PEScene_Dispose(output); *output=next; return true; }
		PEScene_Dispose(&next);
		if (!error[0]) std::snprintf(error,capacity,"Scene data violates version-1 terrain, collider, asset or entity constraints");
		return false;
	}
	catch (const std::exception& failure)
	{ PEScene_Dispose(&next); std::snprintf(error,capacity,"Scene read failed: %s",failure.what()); return false; }
}

void PEScene_Dispose(PESceneData* scene)
{
	PETerrain_Dispose(&scene->terrain); std::memset(scene,0,sizeof(*scene));
}
