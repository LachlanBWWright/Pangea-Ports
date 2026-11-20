#include "pangea_engine.h"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <cstdio>

namespace fs=std::filesystem;

int main(int argc,char** argv)
{
	assert(argc==2);
	std::error_code error;
	fs::path original=fs::current_path(error);
	assert(!error);
	fs::path root=fs::absolute(argv[1],error);
	assert(!error);
	fs::create_directories(root/"package"/"nested",error);
	assert(!error);
	{ std::ofstream script(root/"package"/"entry.lua"); script<<"return {}"; assert(script.good()); }
	{ std::ofstream asset(root/"outside.bg3d"); asset<<"fixture"; assert(asset.good()); }
	char local[256],approved[1024]="",message[256];
	assert(PEAssets_PrepareEntry((root/"package"/"entry.lua").string().c_str(),local,sizeof(local),approved,sizeof(approved),message,sizeof(message)));
	assert(std::string(local)=="entry.lua");
	assert(PEAssets_PathAllowed("entry.lua",""));
	assert(!PEAssets_PathAllowed("../outside.bg3d",""));
	assert(!PEAssets_PathAllowed("nested/../../outside.bg3d",""));
	assert(PEAssets_PathAllowed("../outside.bg3d",(root/"outside.bg3d").string().c_str()));
	fs::create_symlink(root/"outside.bg3d",root/"package"/"escape.bg3d",error);
	if (!error) assert(!PEAssets_PathAllowed("escape.bg3d",""));
	else std::printf("Symlink check unavailable: %s\n",error.message().c_str());
	fs::create_symlink(root/"outside.bg3d",root/"package"/"escape.ter.rsrc",error);
	if (!error) assert(!PEAssets_ResourcePathAllowed("escape.ter",""));
	assert(PEAssets_ResourcePathAllowed("nested/local.ter",""));
	fs::current_path(root/"package"/"nested",error); assert(!error);
	assert(PEAssets_ResourcePathAllowedInRoot((root/"package"/"local.ter").string().c_str(),(root/"package").string().c_str()));
	assert(!PEAssets_ResourcePathAllowedInRoot((root/"outside.bg3d").string().c_str(),(root/"package").string().c_str()));
	if (fs::is_symlink(root/"package"/"escape.ter.rsrc",error))
		assert(!PEAssets_ResourcePathAllowedInRoot((root/"package"/"escape.ter").string().c_str(),(root/"package").string().c_str()));
	fs::current_path(original,error); assert(!error);
	fs::remove_all(root,error); assert(!error);
	puts("Package root, traversal, symlink and explicit asset permissions passed");
	return 0;
}
