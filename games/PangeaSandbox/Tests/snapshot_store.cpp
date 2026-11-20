#include "sandbox.h"
#include "snapshot_store.h"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <string>
#include <cstdlib>
#include <cstring>

namespace fs=std::filesystem;

static void roundtrip(const char* key,const std::string& expected)
{
	char error[256],*text=nullptr; size_t length=0;
	assert(Sandbox_LoadCheckpoint(key,&text,&length,error,sizeof(error)));
	assert(length==expected.size()); assert(std::memcmp(text,expected.data(),length)==0);
	assert(text[length]==0); std::free(text);
}

int main()
{
	const auto root=fs::temp_directory_path()/("pangea-checkpoint-"+std::to_string(SDL_GetTicksNS()));
	SDL_strlcpy(gSession.userDataRoot,root.string().c_str(),sizeof(gSession.userDataRoot));
	gSession.packaged=false;
	char error[256],*text=nullptr; size_t length=0;
	std::string initial="{\"payload\":\""+std::string(150000,'a')+"\"}";
	assert(Sandbox_SaveCheckpoint("test",initial.data(),initial.size(),error,sizeof(error)));
	roundtrip("test",initial);
	const auto directory=root/"standalone";
	assert(fs::exists(directory/"ck.test.00000001.02.bin"));
	std::string replacement="{\"payload\":\""+std::string(70000,'b')+"\"}";
	{ std::ofstream stale(directory/"ck.test.00000002.17.bin"); stale<<"interrupted staging"; }
	assert(Sandbox_SaveCheckpoint("test",replacement.data(),replacement.size(),error,sizeof(error)));
	roundtrip("test",replacement);
	assert(!fs::exists(directory/"ck.test.00000001.00.bin"));
	assert(!fs::exists(directory/"ck.test.00000002.17.bin"));
	{ std::ofstream retired(directory/"ck.test.00000001.00.bin"); retired<<"interrupted cleanup"; }
	std::string oversized(1024*1024+1,'x');
	assert(!Sandbox_SaveCheckpoint("test",oversized.data(),oversized.size(),error,sizeof(error)));
	roundtrip("test",replacement);
	std::string budget(1024*1024-1024,'x');
	assert(!Sandbox_SaveCheckpoint("test",budget.data(),budget.size(),error,sizeof(error)));
	roundtrip("test",replacement);
	assert(!fs::exists(directory/"ck.test.00000001.00.bin"));
	assert(!fs::exists(directory/"ck.test.00000003.00.bin"));
	assert(!Sandbox_SaveCheckpoint("../bad",replacement.data(),replacement.size(),error,sizeof(error)));
	assert(!Sandbox_LoadCheckpoint("missing",&text,&length,error,sizeof(error)));
	assert(text==nullptr && length==0);
	{ std::fstream chunk(directory/"ck.test.00000002.00.bin",std::ios::binary|std::ios::in|std::ios::out); chunk.put('!'); }
	assert(!Sandbox_LoadCheckpoint("test",&text,&length,error,sizeof(error)));
	assert(text==nullptr && length==0);
	{ std::ofstream index(directory/"ck.test.index.bin"); index<<"{}"; }
	assert(!Sandbox_SaveCheckpoint("test",replacement.data(),replacement.size(),error,sizeof(error)));
	fs::remove_all(root);
	return 0;
}
