#include "sandbox.h"
#include <filesystem>
#include <fstream>
#include <cstdio>
#ifdef _WIN32
#include <windows.h>
#endif

namespace fs=std::filesystem;

static bool location(const char* key,fs::path* output)
{
	if (!key || !key[0] || SDL_strlen(key)>63) return false;
	for (const unsigned char* p=reinterpret_cast<const unsigned char*>(key);*p;p++)
		if (!((*p>='a' && *p<='z') || (*p>='A' && *p<='Z') || (*p>='0' && *p<='9') || *p=='_' || *p=='-' || *p=='.')) return false;
	const char* id=gSession.packaged ? gSession.package.id : "standalone";
	fs::path root;
	if (gSession.userDataRoot[0]) root=fs::path(gSession.userDataRoot)/id;
	else
	{
#ifdef __EMSCRIPTEN__
		root=fs::path("/UserData")/id;
#else
		char* directory=SDL_GetPrefPath("PangeaPorts",id);
		if (!directory) return false;
		root=directory; SDL_free(directory);
#endif
	}
	*output=root/(std::string(key)+".bin"); return true;
}

PangeaScriptStatus Sandbox_LoadPersistent(const char* key,unsigned char* bytes,int capacity,int* size)
{
	try
	{
		fs::path path;
		if (!bytes || !size || capacity<0 || !location(key,&path)) return PANGEA_SCRIPT_BAD_ARGUMENT;
		std::ifstream input(path,std::ios::binary|std::ios::ate); auto length=input.tellg();
		if (!input || length<0) return PANGEA_SCRIPT_FILE_NOT_FOUND;
		if (length>capacity) return PANGEA_SCRIPT_BUDGET_EXCEEDED;
		input.seekg(0); input.read(reinterpret_cast<char*>(bytes),length);
		if (!input) return PANGEA_SCRIPT_RUNTIME_ERROR;
		*size=int(length); return PANGEA_SCRIPT_OK;
	}
	catch (const std::exception&) { return PANGEA_SCRIPT_RUNTIME_ERROR; }
}

PangeaScriptStatus Sandbox_SavePersistent(const char* key,const unsigned char* bytes,int size)
{
	try
	{
		fs::path path;
		if (size<0 || size>65536 || (size && !bytes) || !location(key,&path)) return PANGEA_SCRIPT_BAD_ARGUMENT;
		fs::create_directories(path.parent_path());
		if (!size) { fs::remove(path); return PANGEA_SCRIPT_OK; }
		uintmax_t total=size;
		for (const auto& entry:fs::directory_iterator(path.parent_path()))
			if (entry.is_regular_file() && entry.path()!=path) total+=entry.file_size();
		if (total>1024*1024) return PANGEA_SCRIPT_BUDGET_EXCEEDED;
		fs::path temporary=path; temporary+=".tmp";
		{ std::ofstream output(temporary,std::ios::binary|std::ios::trunc); output.write(reinterpret_cast<const char*>(bytes),size); output.flush(); if (!output) return PANGEA_SCRIPT_RUNTIME_ERROR; }
#ifdef _WIN32
		bool renamed=MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=0;
#else
		bool renamed=std::rename(temporary.c_str(),path.c_str())==0;
#endif
		if (!renamed) { fs::remove(temporary); return PANGEA_SCRIPT_RUNTIME_ERROR; }
		return PANGEA_SCRIPT_OK;
	}
	catch (const std::exception&) { return PANGEA_SCRIPT_RUNTIME_ERROR; }
}
