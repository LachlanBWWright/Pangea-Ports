#include "snapshot_codec.h"
#include "snapshot_store.h"
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <cstdio>
#include <string>

namespace {
constexpr size_t chunkBytes=60000, maximumBytes=1024*1024;
constexpr int maximumChunks=18;
struct Index { uint32_t generation=0; size_t length=0; int count=0; std::string checksum; };

bool fail(char* error,size_t capacity,const char* message)
{
	if (error && capacity) SDL_strlcpy(error,message,capacity);
	return false;
}

bool validKey(const char* key)
{
	if (!key || !key[0] || SDL_strlen(key)>40) return false;
	for (const unsigned char* p=reinterpret_cast<const unsigned char*>(key);*p;p++)
		if (!((*p>='a' && *p<='z') || (*p>='A' && *p<='Z') || (*p>='0' && *p<='9') || *p=='.' || *p=='_' || *p=='-')) return false;
	return true;
}

std::string checksum(const char* text,size_t length)
{
	uint64_t hash=UINT64_C(14695981039346656037);
	for (size_t i=0;i<length;i++) { hash^=static_cast<unsigned char>(text[i]); hash*=UINT64_C(1099511628211); }
	char encoded[17]; std::snprintf(encoded,sizeof(encoded),"%016llx",static_cast<unsigned long long>(hash));
	return encoded;
}

std::string chunkKey(const char* key,uint32_t generation,int chunk)
{
	char suffix[16]; std::snprintf(suffix,sizeof(suffix),".%08x.%02d",generation,chunk);
	return std::string("ck.")+key+suffix;
}

void removeChunks(const char* key,uint32_t generation,int count)
{
	for (int i=0;i<count;i++) Sandbox_SavePersistent(chunkKey(key,generation,i).c_str(),nullptr,0);
}

bool readIndex(const char* key,Index* index,bool* exists,char* error,size_t capacity)
{
	unsigned char bytes[4096]; int length=0;
	const auto status=Sandbox_LoadPersistent((std::string("ck.")+key+".index").c_str(),bytes,sizeof(bytes),&length);
	*exists=status!=PANGEA_SCRIPT_FILE_NOT_FOUND;
	if (!*exists) return true;
	if (status!=PANGEA_SCRIPT_OK) return fail(error,capacity,"Cannot read checkpoint index");
	bool tooDeep=false;
	auto value=SnapshotJSON::parse(bytes,bytes+length,[&](int depth,SnapshotJSON::parse_event_t,SnapshotJSON&) { if (depth>8) tooDeep=true; return depth<=8; },false);
	if (tooDeep || !value.is_object() || value.size()!=5 || !value.contains("version") || value["version"]!=1 ||
		!value.contains("generation") || !value["generation"].is_number_unsigned() ||
		!value.contains("length") || !value["length"].is_number_unsigned() ||
		!value.contains("count") || !value["count"].is_number_unsigned() ||
		!value.contains("checksum") || !value["checksum"].is_string()) return fail(error,capacity,"Invalid checkpoint index");
	const auto generation=value["generation"].get<uint64_t>(), size=value["length"].get<uint64_t>(), count=value["count"].get<uint64_t>();
	const auto digest=value["checksum"].get<std::string>();
	if (!generation || generation>UINT32_MAX || !size || size>maximumBytes || !count || count>maximumChunks ||
		count!=(size+chunkBytes-1)/chunkBytes || digest.size()!=16 || digest.find_first_not_of("0123456789abcdef")!=std::string::npos)
		return fail(error,capacity,"Invalid checkpoint index bounds");
	*index={static_cast<uint32_t>(generation),static_cast<size_t>(size),static_cast<int>(count),digest};
	return true;
}
}

bool Sandbox_SaveCheckpoint(const char* key,const char* text,size_t length,char* error,size_t capacity)
{
	if (!validKey(key) || !text || !length || length>maximumBytes) return fail(error,capacity,"Invalid checkpoint key or size");
	Index previous; bool exists=false;
	if (!readIndex(key,&previous,&exists,error,capacity)) return false;
	uint32_t generation=previous.generation+1;
	if (!generation) generation=1;
	// A crash after publishing the index may leave the previous generation behind.
	if (exists)
	{
		const uint32_t retired=previous.generation==1 ? UINT32_MAX : previous.generation-1;
		if (retired!=generation) removeChunks(key,retired,maximumChunks);
	}
	removeChunks(key,generation,maximumChunks);
	const int count=static_cast<int>((length+chunkBytes-1)/chunkBytes);
	for (int i=0;i<count;i++)
	{
		const size_t offset=static_cast<size_t>(i)*chunkBytes, size=SDL_min(chunkBytes,length-offset);
		if (Sandbox_SavePersistent(chunkKey(key,generation,i).c_str(),reinterpret_cast<const unsigned char*>(text+offset),static_cast<int>(size))!=PANGEA_SCRIPT_OK)
		{
			removeChunks(key,generation,count);
			return fail(error,capacity,"Checkpoint staging failed; previous checkpoint preserved");
		}
	}
	SnapshotJSON value={{"version",1},{"generation",generation},{"length",length},{"count",count},{"checksum",checksum(text,length)}};
	const auto encoded=value.dump(-1,' ',false,SnapshotJSON::error_handler_t::replace);
	if (Sandbox_SavePersistent((std::string("ck.")+key+".index").c_str(),reinterpret_cast<const unsigned char*>(encoded.data()),static_cast<int>(encoded.size()))!=PANGEA_SCRIPT_OK)
	{
		removeChunks(key,generation,count);
		return fail(error,capacity,"Checkpoint commit failed; previous checkpoint preserved");
	}
	if (exists) removeChunks(key,previous.generation,previous.count);
	return true;
}

bool Sandbox_LoadCheckpoint(const char* key,char** text,size_t* length,char* error,size_t capacity)
{
	if (text) *text=nullptr;
	if (length) *length=0;
	if (!validKey(key) || !text || !length) return fail(error,capacity,"Invalid checkpoint arguments");
	Index index; bool exists=false;
	if (!readIndex(key,&index,&exists,error,capacity)) return false;
	if (!exists) return fail(error,capacity,"Checkpoint not found");
	char* output=static_cast<char*>(std::malloc(index.length+1));
	if (!output) return fail(error,capacity,"Cannot allocate checkpoint");
	for (int i=0;i<index.count;i++)
	{
		const size_t offset=static_cast<size_t>(i)*chunkBytes, expected=SDL_min(chunkBytes,index.length-offset);
		int size=0;
		if (Sandbox_LoadPersistent(chunkKey(key,index.generation,i).c_str(),reinterpret_cast<unsigned char*>(output+offset),static_cast<int>(expected),&size)!=PANGEA_SCRIPT_OK || size!=static_cast<int>(expected))
		{ std::free(output); return fail(error,capacity,"Checkpoint chunk is missing or damaged"); }
	}
	if (checksum(output,index.length)!=index.checksum)
	{ std::free(output); return fail(error,capacity,"Checkpoint checksum mismatch"); }
	output[index.length]=0; *text=output; *length=index.length;
	return true;
}
