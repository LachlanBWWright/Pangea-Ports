#ifndef PANGEA_EDITOR_DATA_ROOT_H
#define PANGEA_EDITOR_DATA_ROOT_H

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>

#if defined(PANGEA_ENABLE_SCRIPTING) && PANGEA_ENABLE_SCRIPTING
#include "script/pangea_script.h"
#endif

namespace PangeaEditor
{
inline std::filesystem::path dataRoot;

// Run before SDL and asset discovery so compatibility probes need no display.
inline int Configure(int argc, char** argv)
{
#ifndef __EMSCRIPTEN__
	for (int i = 1; i < argc; i++)
	{
		if (std::strcmp(argv[i], "--editor-data-root-version") == 0)
		{
#if defined(PANGEA_ENABLE_SCRIPTING) && PANGEA_ENABLE_SCRIPTING && PANGEA_SCRIPT_CONTRACT_VERSION == 2
			std::puts("2");
			return 0;
#else
			std::fputs("This build does not include editor Lua scripting contract version 2\n", stderr);
			return 2;
#endif
		}
		if (std::strcmp(argv[i], "--data-dir") != 0) continue;
		if (++i >= argc)
		{
			std::fputs("--data-dir requires a Data directory\n", stderr);
			return 2;
		}
		std::error_code error;
		dataRoot = std::filesystem::canonical(argv[i], error);
		if (error || dataRoot.filename() != "Data"
			|| !std::filesystem::is_regular_file(dataRoot / "System/gamecontrollerdb.txt", error))
		{
			std::fputs("--data-dir must name a complete Data directory\n", stderr);
			return 2;
		}
		// Lua uses Data/Scripts relative to cwd; native loaders use gDataSpec.
		std::filesystem::current_path(dataRoot.parent_path(), error);
		if (error)
		{
			std::fputs("Cannot enter isolated game directory\n", stderr);
			return 2;
		}
	}
#else
	(void) argc;
	(void) argv;
#endif
	return -1;
}
}

#endif
