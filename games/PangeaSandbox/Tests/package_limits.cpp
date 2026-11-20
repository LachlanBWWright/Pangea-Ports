#include "pangea_package.h"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <string>
#include <cstdio>

namespace fs=std::filesystem;

static bool load(const fs::path& path,const std::string& limits,PEPackage* output,const std::string& scriptBudgets="")
{
	std::ofstream file(path);
	file<<"{\"version\":1,\"id\":\"limits\",\"name\":\"Limits\",\"entry\":\"main.lua\",\"tickRate\":60,"
		"\"initialScene\":\"main\",\"scenes\":[{\"id\":\"main\",\"name\":\"Main\",\"file\":\"scene.json\",\"controller\":\"main\"}]";
	if (!limits.empty()) file<<",\"limits\":"<<limits;
	if (!scriptBudgets.empty()) file<<",\"scriptBudgets\":"<<scriptBudgets;
	file<<"}"; assert(file.good()); file.close();
	char error[256]={0}; return PEPackage_Load(path.string().c_str(),output,error,sizeof(error));
}

static void scene(const fs::path& path,int assets,const std::string& splits="")
{
	std::ofstream file(path);
	file<<"{\"version\":1,\"terrain\":{\"samplesX\":2,\"samplesZ\":2,\"sizeX\":100,\"sizeZ\":100,"
		"\"chunkSize\":100,\"cellsPerChunk\":1,\"heights\":[0,0,0,100]";
	if (!splits.empty()) file<<",\"splits\":"<<splits;
	file<<"},\"assets\":[";
	for (int i=0;i<assets;i++)
	{
		if (i) file<<",";
		file<<"{\"id\":\"asset-"<<i<<"\",\"file\":\"models/"<<i<<".bg3d\"}";
	}
	file<<"]}"; assert(file.good());
}

int main(int argc,char** argv)
{
	assert(argc==2);
	std::error_code error; auto root=fs::absolute(argv[1],error); assert(!error);
	fs::create_directories(root,error); assert(!error);
	const auto path=root/"package.json";
	PEPackage package={};
	assert(load(path,"",&package));
	assert(package.limits.actors==256 && package.limits.models==16 && package.limits.modelBytes==134217728);
	assert(package.scriptBudgets.memoryBytes==16777216 && package.scriptBudgets.loadInstructions==1000000 &&
		package.scriptBudgets.eventInstructions==100000 && package.scriptBudgets.frameInstructions==50000 &&
		package.scriptBudgets.aggregateFrameInstructions==1000000);
	assert(load(path,"{\"actors\":2048,\"models\":128,\"modelBytes\":1073741824}",&package));
	assert(package.limits.actors==2048 && package.limits.models==128 && package.limits.modelBytes==1073741824);
	assert(load(path,"{\"actors\":512}",&package) && package.limits.models==16);
	for (const char* invalid:{"null","[]","1","{\"actors\":0}","{\"actors\":2049}","{\"actors\":1.5}",
		"{\"models\":129}","{\"modelBytes\":1048575}","{\"modelBytes\":1073741825}",
		"{\"modelBytes\":1073741823.5}","{\"actors\":\"512\"}","{\"unexpected\":1}"})
	{
		assert(!load(path,invalid,&package));
		assert(package.limits.actors==512 && package.limits.models==16);
	}
	assert(load(path,"",&package,"{\"memoryBytes\":536870912,\"loadInstructions\":500000000,\"eventInstructions\":500000000,"
		"\"frameInstructions\":5000000,\"aggregateFrameInstructions\":50000000}"));
	assert(package.scriptBudgets.memoryBytes==536870912 && package.scriptBudgets.eventInstructions==500000000);
	for (const char* invalid:{"null","[]","{\"memoryBytes\":1048575}","{\"memoryBytes\":536870913}",
		"{\"loadInstructions\":999}","{\"eventInstructions\":500000001}","{\"frameInstructions\":5000001}",
		"{\"frameInstructions\":500000,\"aggregateFrameInstructions\":499999}","{\"aggregateFrameInstructions\":50000001}",
		"{\"eventInstructions\":100000.5}","{\"unknown\":1}"})
	{
		assert(!load(path,"",&package,invalid));
		assert(package.scriptBudgets.memoryBytes==536870912 && package.scriptBudgets.eventInstructions==500000000);
	}
	PESceneData data={}; char message[256]={0};
	scene(root/"scene.json",128);
	assert(PEScene_Load(&package,0,&data,message,sizeof(message)) && data.assetCount==128);
	scene(root/"scene.json",129);
	assert(!PEScene_Load(&package,0,&data,message,sizeof(message)) && data.assetCount==128);
	scene(root/"scene.json",0,"[1]");
	assert(PEScene_Load(&package,0,&data,message,sizeof(message)) && data.terrain.splits[0]==1);
	float sampled=0; PEVector normal={};
	assert(PETerrain_Sample(&data.terrain,25,25,&sampled,&normal) && sampled==0);
	for (const char* invalid:{"[]","[0,1]","[2]","[-1]","[0.5]","[\"1\"]"})
	{
		scene(root/"scene.json",0,invalid);
		assert(!PEScene_Load(&package,0,&data,message,sizeof(message)) && data.terrain.splits[0]==1);
	}
	PEScene_Dispose(&data);
	fs::remove_all(root,error); assert(!error);
	puts("Package load-time defaults, expanded budgets and malformed limits passed");
}
