#ifndef PANGEA_EDITOR_DATA_ROOT_H
#define PANGEA_EDITOR_DATA_ROOT_H

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>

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
			std::puts("1");
			return 0;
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
