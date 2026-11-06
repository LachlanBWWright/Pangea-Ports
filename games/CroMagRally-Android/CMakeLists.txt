cmake_minimum_required(VERSION 3.21)

set(GAME_TARGET				"CroMagRally")
set(GAME_FULL_NAME			"Cro-Mag Rally")
set(GAME_VERSION			"3.0.2")
set(GAME_IDENTIFIER			"io.jor.cromagrally")
set(GAME_COPYRIGHT			"© 2000 Pangea Software, Inc., © 2025 Iliyas Jorio.")

set(GAME_DATADIR			"${CMAKE_SOURCE_DIR}/Data")
set(GAME_SRCDIR				"${CMAKE_SOURCE_DIR}/Source")

set(CMAKE_CXX_STANDARD		20)
set(CMAKE_C_STANDARD		17)

set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "Minimum OS X deployment version")  # Sync with LSMinimumSystemVersion in SDL3.framework's Info.plist
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Target macOS architectures")

project(${GAME_TARGET}
	VERSION ${GAME_VERSION}
	LANGUAGES C CXX)

include("${CMAKE_CURRENT_SOURCE_DIR}/../../shared/enemy_limits.cmake")

option(BUILD_SDL_FROM_SOURCE "Build SDL from source" OFF)
option(SDL_STATIC "Static link SDL" OFF)
option(PANGEA_SAFE_ITEM_LOADING "Skip invalid native item records instead of using strict alerts" OFF)
if(PANGEA_SAFE_ITEM_LOADING)
	add_compile_definitions(PANGEA_SAFE_ITEM_LOADING=1)
endif()
option(PANGEA_ENABLE_SCRIPTING "Enable Lua scripting support" OFF)
option(PANGEA_BUILD_SCRIPT_ADAPTER_TESTS "Build scripting adapter regression tests on Linux" OFF)
option(PANGEA_ENABLE_LEVEL_METADATA "Enable optional level metadata overrides" ON)

option(SANITIZE "Build with asan/ubsan" OFF)

if(WIN32 OR APPLE)
	# Don't warn
elseif(SANITIZE)
	message("Sanitizers enabled")
else()
	message("Sanitizers disabled (pass -DSANITIZE=1 to enable)")
endif()

#------------------------------------------------------------------------------
# GLOBAL OPTIONS (BEFORE ADDING SUBDIRECTORIES)
#------------------------------------------------------------------------------

if(MSVC)
	# This lets us detect that MSVC supports C++20 features via the __cplusplus macro
	# (See: https://docs.microsoft.com/en-us/cpp/build/reference/zc-cplusplus)
	add_compile_options(/Zc:__cplusplus)
	add_compile_definitions(UNICODE _UNICODE)

	set_property(DIRECTORY ${CMAKE_SOURCE_DIR} PROPERTY VS_STARTUP_PROJECT ${GAME_TARGET})
elseif(APPLE)
	# Let the game (and Pomme) find header files within extern/SDL3.framework
	set(CMAKE_XCODE_ATTRIBUTE_FRAMEWORK_SEARCH_PATHS extern)
	add_compile_options("-F${CMAKE_SOURCE_DIR}/extern")  # for non-xcode IDEs
endif()

set(POMME_NO_GRAPHICS	true)
set(POMME_NO_INPUT		true)
set(POMME_NO_MP3		true)
set(POMME_NO_QD3D		true)
set(POMME_NO_VIDEO		true)
add_compile_definitions(POMME_CASE_SENSITIVE_FSSPEC=1)

# Enable C++ exception support for Emscripten using the JS-based mechanism
# (-fexceptions) rather than native WASM exceptions (-fwasm-exceptions).
# The -fexceptions flag must be set globally (before add_subdirectory calls)
# so that all translation units — including Pomme — use the same ABI.
if(EMSCRIPTEN)
	add_compile_options(-fexceptions)
	add_link_options(-fexceptions)
endif()

#------------------------------------------------------------------------------
# FIND SDL
#------------------------------------------------------------------------------

if(EMSCRIPTEN)
	# Emscripten does not bundle an SDL3 port. We build SDL3 from source.
	# The SDL3 source must be present at extern/SDL3-<version>/ or the path
	# specified by SDL3_DIR on the command line.
	message("Emscripten build: building SDL3 from source (static)")

	if(NOT DEFINED SDL3_DIR OR NOT EXISTS "${SDL3_DIR}/CMakeLists.txt")
		# Auto-detect SDL3 source in extern/
		file(GLOB _sdl3_src_dirs "${CMAKE_SOURCE_DIR}/extern/SDL3-*")
		list(LENGTH _sdl3_src_dirs _sdl3_count)
		if(_sdl3_count GREATER 0)
			list(GET _sdl3_src_dirs 0 _sdl3_src)
		else()
			message(FATAL_ERROR
				"SDL3 source not found in extern/. "
				"Download SDL3 source (e.g. SDL3-3.2.4) into extern/ or pass -DSDL3_DIR=<path>.")
		endif()
		unset(_sdl3_src_dirs)
		unset(_sdl3_count)
	else()
		set(_sdl3_src "${SDL3_DIR}")
	endif()
	message("SDL3 source: ${_sdl3_src}")
	set(SDL3_DIR "${_sdl3_src}" CACHE PATH "SDL3 source directory" FORCE)

	set(SDL_STATIC ON CACHE BOOL "" FORCE)
	set(SDL_SHARED OFF CACHE BOOL "" FORCE)
	add_subdirectory("${_sdl3_src}" "${CMAKE_BINARY_DIR}/SDL3" EXCLUDE_FROM_ALL)
	unset(_sdl3_src)

	# Reuse existing targets without replacing the SDL source path on regeneration.
	list(PREPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
else()
	# If SDL3_DIR wasn't specified, discover if the user put some prebuilt SDL3
	# package in the 'extern' directory
	if(NOT DEFINED SDL3_DIR)
		if(APPLE)
			set(_sdl3_maybe "${CMAKE_SOURCE_DIR}/extern/SDL3.framework/Resources/CMake")
		elseif(WIN32)
			set(_sdl3_maybe "${CMAKE_SOURCE_DIR}/extern/SDL3/cmake")
		endif()

		if(DEFINED _sdl3_maybe AND EXISTS "${_sdl3_maybe}")
			set(SDL3_DIR "${_sdl3_maybe}")
			message("Looking for SDL3 in: ${_sdl3_maybe}")
		else()
			message("Couldn't find pre-built SDL3 package in: ${_sdl3_maybe}")
		endif()
		unset(_sdl3_maybe)
	endif()

	if(NOT BUILD_SDL_FROM_SOURCE)
		find_package(SDL3 CONFIG REQUIRED)
		message("Found pre-built SDL3")
	else()
		if(NOT DEFINED SDL3_DIR)
			set(SDL3_DIR "${CMAKE_SOURCE_DIR}/extern/SDL")
		endif()
		message("Building SDL3 from source: " ${SDL3_DIR})
		add_subdirectory("${SDL3_DIR}" EXCLUDE_FROM_ALL)
		# SDL3 writes SDL3Config.cmake into its binary directory during configure.
		# Update SDL3_DIR so subsequent find_package(SDL3) calls (e.g. in Pomme) can find it.
		file(RELATIVE_PATH _sdl3_relpath "${CMAKE_SOURCE_DIR}" "${SDL3_DIR}")
		set(SDL3_DIR "${CMAKE_BINARY_DIR}/${_sdl3_relpath}" CACHE PATH "" FORCE)
		# Android toolchain sets CMAKE_FIND_ROOT_PATH_MODE_PACKAGE=ONLY. set(CACHE FORCE)
		# does NOT update the local variable, so use explicit binary path.
		list(APPEND CMAKE_FIND_ROOT_PATH "${CMAKE_BINARY_DIR}/${_sdl3_relpath}")
		unset(_sdl3_relpath)
	endif()
endif()

#------------------------------------------------------------------------------
# DEPENDENCIES
#------------------------------------------------------------------------------

add_subdirectory(extern/Pomme)
if(PANGEA_ENABLE_SCRIPTING)
	add_subdirectory("${CMAKE_SOURCE_DIR}/../../shared/script" "${CMAKE_BINARY_DIR}/PangeaScript")
endif()

if(NOT EMSCRIPTEN AND NOT ANDROID)
	find_package(OpenGL REQUIRED)
endif()

#------------------------------------------------------------------------------
# EXECUTABLE TARGET
#------------------------------------------------------------------------------

# Write header file containing version info
configure_file(${GAME_SRCDIR}/Headers/version.h.in ${GAME_SRCDIR}/Headers/version.h)

# Glob all source files
file(GLOB_RECURSE GAME_SOURCES CONFIGURE_DEPENDS ${GAME_SRCDIR}/*.c ${GAME_SRCDIR}/*.cpp ${GAME_SRCDIR}/*.h)
if(NOT PANGEA_ENABLE_SCRIPTING)
	list(FILTER GAME_SOURCES EXCLUDE REGEX "/Scripting/")
endif()
set(GAME_LOCAL_SOURCES ${GAME_SOURCES})
list(APPEND GAME_SOURCES
	${CMAKE_SOURCE_DIR}/../../shared/metadata/LevelMetadataJSON.c
	${CMAKE_SOURCE_DIR}/../../shared/metadata/LevelMetadataJSON.h
	${CMAKE_SOURCE_DIR}/../../shared/render/RenderPolicy.c
	${CMAKE_SOURCE_DIR}/../../shared/render/RenderPolicy.h
	${CMAKE_SOURCE_DIR}/../../shared/render/RenderGeometry.c
	${CMAKE_SOURCE_DIR}/../../shared/render/RenderGeometry.h)

# Make source groups match file tree
source_group(TREE ${GAME_SRCDIR} PREFIX "" FILES ${GAME_LOCAL_SOURCES})
source_group("Shared/Metadata" FILES
	${CMAKE_SOURCE_DIR}/../../shared/metadata/LevelMetadataJSON.c
	${CMAKE_SOURCE_DIR}/../../shared/metadata/LevelMetadataJSON.h)

if(WIN32)
	# Windows resource file
	configure_file(${CMAKE_SOURCE_DIR}/packaging/win32.rc.in ${CMAKE_SOURCE_DIR}/packaging/${GAME_TARGET}.exe.rc)
	list(APPEND GAME_SOURCES ${CMAKE_SOURCE_DIR}/packaging/${GAME_TARGET}.exe.rc)
elseif(APPLE)
	list(APPEND GAME_SOURCES ${CMAKE_SOURCE_DIR}/packaging/${GAME_TARGET}.icns)
	set_source_files_properties(${CMAKE_SOURCE_DIR}/packaging/${GAME_TARGET}.icns PROPERTIES MACOSX_PACKAGE_LOCATION "Resources")
endif()

if(ANDROID)
	add_library(${GAME_TARGET} SHARED ${GAME_SOURCES})
else()
	add_executable(${GAME_TARGET} ${GAME_SOURCES})
endif()

target_include_directories(${GAME_TARGET} PRIVATE ${GAME_SRCDIR}/Headers)
target_include_directories(${GAME_TARGET} PRIVATE ${CMAKE_SOURCE_DIR}/../../shared/metadata)
target_include_directories(${GAME_TARGET} PRIVATE ${CMAKE_SOURCE_DIR}/../../shared/render)
if(PANGEA_ENABLE_SCRIPTING)
	target_include_directories(${GAME_TARGET} PRIVATE
		${GAME_SRCDIR}/Scripting
		${CMAKE_SOURCE_DIR}/../../shared/script
	)
endif()

#------------------------------------------------------------------------------
# COMPILER/LINKER OPTIONS
#------------------------------------------------------------------------------

add_compile_definitions(
	"$<$<CONFIG:DEBUG>:_DEBUG>"
)

target_compile_definitions(${GAME_TARGET} PRIVATE
	HQ_TERRAIN=1
	ENABLE_LOADING_SCREEN=0
	GL_SILENCE_DEPRECATION)

if(PANGEA_ENABLE_SCRIPTING)
	target_compile_definitions(${GAME_TARGET} PRIVATE PANGEA_ENABLE_SCRIPTING=1)
endif()

if(PANGEA_ENABLE_LEVEL_METADATA)
	target_compile_definitions(${GAME_TARGET} PRIVATE PANGEA_ENABLE_LEVEL_METADATA=1)
endif()

if(NOT MSVC)
	target_compile_options(${GAME_TARGET} PRIVATE
		-fexceptions
		-Wall
		-Wextra
		-Wshadow
		-Werror=return-type
		$<$<COMPILE_LANGUAGE:C>:-Werror=incompatible-pointer-types>
		-Wno-multichar
		-Wno-unknown-pragmas
		-Wno-unused-parameter
		-Wstrict-aliasing=2
	)

	# Sanitizers in debug mode (Linux only)
	# When using a debugger, you should export LSAN_OPTIONS=detect_leaks=0
	if(SANITIZE)
		target_compile_options(${GAME_TARGET} PRIVATE
			-fsanitize=alignment
			-fsanitize=address
			-fsanitize=leak
			-fsanitize=undefined
			-fno-omit-frame-pointer
		)
	endif()
else()
	target_compile_definitions(${GAME_TARGET} PRIVATE
		WIN32_LEAN_AND_MEAN
		NOGDI				# don't clash with Mac function names
		NOUSER				# don't clash with Mac function names
	)

	target_compile_options(${GAME_TARGET} PRIVATE
		/EHs	# synchronous exceptions; also, extern "C" functions may throw exceptions
		/W4
		/wd4068 # ignore unrecognized pragmas
		/wd4100 # unreferenced formal parameters
		/wd4200 # nonstandard extension (zero-sized array in struct/union)
		/wd4201 # nonstandard extension (nameless struct)
		/wd4244 # conversion from double to float
		/wd4305 # truncation from double to float
		/wd5105 # see https://developercommunity.visualstudio.com/t/1249671
		/MP		# multiprocessor build
		/Zi		# output info to PDB
	)

	# Let executable be debugged with PDB, even in Release builds
	target_link_options(${GAME_TARGET} PRIVATE /DEBUG)

	# Enable console for debug builds
	set_target_properties(${GAME_TARGET} PROPERTIES LINK_FLAGS_DEBUG "/SUBSYSTEM:CONSOLE")
	set_target_properties(${GAME_TARGET} PROPERTIES COMPILE_DEFINITIONS_DEBUG "_CONSOLE")
endif()

#------------------------------------------------------------------------------
# LINK LIBRARIES
#------------------------------------------------------------------------------

# Link sanitizers first
if(SANITIZE)
	target_link_libraries(${GAME_TARGET} PRIVATE asan ubsan)
endif()

# Explicitly link math lib on Linux
if(NOT APPLE AND NOT WIN32 AND NOT EMSCRIPTEN)
	target_link_libraries(${GAME_TARGET} PRIVATE m)
endif()

# Link SDL
if(EMSCRIPTEN)
	# SDL3 provided via USE_SDL=3 in compile/link flags (no CMake target)
elseif(NOT SDL_STATIC)
	target_link_libraries(${GAME_TARGET} PRIVATE SDL3::SDL3)
else()
	target_link_libraries(${GAME_TARGET} PRIVATE SDL3::SDL3-static)
endif()

# Link core dependencies
if(EMSCRIPTEN OR ANDROID)
	target_link_libraries(${GAME_TARGET} PRIVATE Pomme)
else()
	target_link_libraries(${GAME_TARGET} PRIVATE Pomme OpenGL::GL)
endif()
if(PANGEA_ENABLE_SCRIPTING)
	target_link_libraries(${GAME_TARGET} PRIVATE PangeaScript)
	include("${CMAKE_CURRENT_SOURCE_DIR}/../../shared/script/data_dependencies.cmake")
endif()

set(PANGEA_ITEM_HOOK_ADAPTER Source/Scripting/ScriptBindings.c)
set(PANGEA_ITEM_HOOK_DEFINITIONS PANGEA_ITEM_HOOK_GAME=7)
include(../../shared/script/item_interception_tests.cmake)

if(PANGEA_BUILD_SCRIPT_ADAPTER_TESTS AND PANGEA_ENABLE_SCRIPTING AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
	enable_testing()
	add_executable(CroMagScriptGameplayTest tests/script_gameplay_test.c)
	target_compile_definitions(CroMagScriptGameplayTest PRIVATE PANGEA_ENABLE_SCRIPTING=1)
	target_include_directories(CroMagScriptGameplayTest PRIVATE
		$<TARGET_PROPERTY:${GAME_TARGET},INCLUDE_DIRECTORIES>
		${CMAKE_SOURCE_DIR}/extern/Pomme/src)
	target_compile_options(CroMagScriptGameplayTest PRIVATE -ffunction-sections -fdata-sections -UNDEBUG)
	target_link_options(CroMagScriptGameplayTest PRIVATE -Wl,--gc-sections)
	if(TARGET SDL3::SDL3)
		target_link_libraries(CroMagScriptGameplayTest PRIVATE SDL3::SDL3 m)
	else()
		target_link_libraries(CroMagScriptGameplayTest PRIVATE SDL3::SDL3-static m)
	endif()
	add_test(NAME CroMagScriptGameplayTest COMMAND CroMagScriptGameplayTest)
	add_executable(CroMagScriptObjectDispatchTest tests/script_object_dispatch_test.c)
	target_compile_definitions(CroMagScriptObjectDispatchTest PRIVATE PANGEA_ENABLE_SCRIPTING=1)
	target_include_directories(CroMagScriptObjectDispatchTest PRIVATE
		$<TARGET_PROPERTY:${GAME_TARGET},INCLUDE_DIRECTORIES>
		${CMAKE_SOURCE_DIR}/extern/Pomme/src)
	target_compile_options(CroMagScriptObjectDispatchTest PRIVATE -ffunction-sections -fdata-sections -UNDEBUG -fsanitize=address)
	target_link_options(CroMagScriptObjectDispatchTest PRIVATE -Wl,--gc-sections -fsanitize=address)
	if(TARGET SDL3::SDL3)
		target_link_libraries(CroMagScriptObjectDispatchTest PRIVATE SDL3::SDL3 m)
	else()
		target_link_libraries(CroMagScriptObjectDispatchTest PRIVATE SDL3::SDL3-static m)
	endif()
	add_test(NAME CroMagScriptObjectDispatchTest COMMAND CroMagScriptObjectDispatchTest)
	add_executable(CroMagScriptAssetBridgeTest tests/script_asset_bridge_test.c)
	target_compile_definitions(CroMagScriptAssetBridgeTest PRIVATE PANGEA_ENABLE_SCRIPTING=1)
	target_include_directories(CroMagScriptAssetBridgeTest PRIVATE
		$<TARGET_PROPERTY:${GAME_TARGET},INCLUDE_DIRECTORIES>
		${CMAKE_SOURCE_DIR}/extern/Pomme/src)
	target_compile_options(CroMagScriptAssetBridgeTest PRIVATE -ffunction-sections -fdata-sections -UNDEBUG)
	target_link_options(CroMagScriptAssetBridgeTest PRIVATE -Wl,--gc-sections)
	if(TARGET SDL3::SDL3)
		target_link_libraries(CroMagScriptAssetBridgeTest PRIVATE SDL3::SDL3 m)
	else()
		target_link_libraries(CroMagScriptAssetBridgeTest PRIVATE SDL3::SDL3-static m)
	endif()
	add_test(NAME CroMagScriptAssetBridgeTest COMMAND CroMagScriptAssetBridgeTest)
	add_executable(CroMagScriptCustomVisualTest tests/script_custom_visual_test.c)
	target_compile_definitions(CroMagScriptCustomVisualTest PRIVATE PANGEA_ENABLE_SCRIPTING=1)
	target_include_directories(CroMagScriptCustomVisualTest PRIVATE
		$<TARGET_PROPERTY:${GAME_TARGET},INCLUDE_DIRECTORIES>
		${CMAKE_SOURCE_DIR}/extern/Pomme/src)
	target_compile_options(CroMagScriptCustomVisualTest PRIVATE -ffunction-sections -fdata-sections -UNDEBUG)
	target_link_options(CroMagScriptCustomVisualTest PRIVATE -Wl,--gc-sections)
	if(TARGET SDL3::SDL3)
		target_link_libraries(CroMagScriptCustomVisualTest PRIVATE SDL3::SDL3 m)
	else()
		target_link_libraries(CroMagScriptCustomVisualTest PRIVATE SDL3::SDL3-static m)
	endif()
	add_test(NAME CroMagScriptCustomVisualTest COMMAND CroMagScriptCustomVisualTest)
	add_executable(CroMagScriptNativeSpawnTest tests/script_native_spawn_test.c)
	target_compile_definitions(CroMagScriptNativeSpawnTest PRIVATE PANGEA_ENABLE_SCRIPTING=1)
	target_include_directories(CroMagScriptNativeSpawnTest PRIVATE
		$<TARGET_PROPERTY:${GAME_TARGET},INCLUDE_DIRECTORIES>
		${CMAKE_SOURCE_DIR}/extern/Pomme/src)
	target_compile_options(CroMagScriptNativeSpawnTest PRIVATE -UNDEBUG)
	if(TARGET SDL3::SDL3)
		target_link_libraries(CroMagScriptNativeSpawnTest PRIVATE SDL3::SDL3 m)
	else()
		target_link_libraries(CroMagScriptNativeSpawnTest PRIVATE SDL3::SDL3-static m)
	endif()
	add_test(NAME CroMagScriptNativeSpawnTest COMMAND CroMagScriptNativeSpawnTest)
endif()

# Android-specific libraries
if(ANDROID)
	target_link_libraries(${GAME_TARGET} PRIVATE GLESv3 EGL android log)
endif()

# Add required frameworks for KillMacMouseAcceleration
if(APPLE)
	target_link_libraries(${GAME_TARGET} PRIVATE "-framework Foundation" "-framework IOKit")
endif()

#------------------------------------------------------------------------------
# PLATFORM-SPECIFIC PROPERTIES
#------------------------------------------------------------------------------

set_target_properties(${GAME_TARGET} PROPERTIES
	#--------------------------------------------------------------------------
	# MSVC/WIN32
	#--------------------------------------------------------------------------

	WIN32_EXECUTABLE					TRUE					# GUI application instead of console application
	VS_DEBUGGER_WORKING_DIRECTORY		"${CMAKE_SOURCE_DIR}"
	VS_DPI_AWARE						"PerMonitor"

	#--------------------------------------------------------------------------
	# APPLE
	#--------------------------------------------------------------------------

	# Build it as an .app bundle
	MACOSX_BUNDLE						TRUE

	# Set framework search path to (App bundle)/Contents/Frameworks so the game can use its embedded SDL3.framework
	XCODE_ATTRIBUTE_LD_RUNPATH_SEARCH_PATHS "@executable_path/../Frameworks"

	# Explicitly turn off code signing, otherwise downloaded app will be quarantined forever
	XCODE_ATTRIBUTE_CODE_SIGN_IDENTITY ""

	# Set up Info.plist values
	MACOSX_BUNDLE_ICON_FILE				"${GAME_TARGET}.icns"	# CFBundleIconFile
	MACOSX_BUNDLE_EXECUTABLE_NAME		${GAME_TARGET}			# CFBundleExecutable - executable name inside the bundle
	MACOSX_BUNDLE_SHORT_VERSION_STRING	${GAME_VERSION}			# CFBundleShortVersionString
	MACOSX_BUNDLE_COPYRIGHT				${GAME_COPYRIGHT}		# NSHumanReadableCopyright (supersedes CFBundleGetInfoString (MACOSX_BUNDLE_INFO_STRING))
	MACOSX_BUNDLE_BUNDLE_NAME			${GAME_FULL_NAME}		# CFBundleName - user-visible short name for the bundle, up to 15 characters
	MACOSX_BUNDLE_GUI_IDENTIFIER		${GAME_IDENTIFIER}		# CFBundleIdentifier - unique bundle ID in reverse-DNS format

	# If CODE_SIGN_IDENTITY is NOT empty: tell Xcode to codesign the app properly
	# Otherwise, if it's empty: explicitly turn off code signing, otherwise downloaded app will be quarantined forever
	XCODE_ATTRIBUTE_CODE_SIGN_IDENTITY "${CODE_SIGN_IDENTITY}"
	XCODE_ATTRIBUTE_CODE_SIGN_IDENTITY[variant=Debug] ""		# don't bother signing debug build

	# Bundle ID required for code signing - must match CFBundleIdentifier otherwise xcode will complain
	XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER ${GAME_IDENTIFIER}

	# Don't bother with universal builds when we're working on the debug version
	XCODE_ATTRIBUTE_ONLY_ACTIVE_ARCH[variant=Debug] "YES"

	XCODE_EMBED_FRAMEWORKS							"extern/SDL3.framework"
	XCODE_EMBED_FRAMEWORKS_CODE_SIGN_ON_COPY		"YES"		# frameworks must be signed by the same developer as the binary
	XCODE_EMBED_FRAMEWORKS_REMOVE_HEADERS_ON_COPY	"YES"		# not strictly necessary, but that's cleaner
	XCODE_ATTRIBUTE_COPY_PHASE_STRIP[variant=Debug]	"NO"		# avoid "skipping copy phase strip" warning while working on Debug config

	# The following is to pass notarization requirements
	XCODE_ATTRIBUTE_ENABLE_HARDENED_RUNTIME			"YES"
	XCODE_ATTRIBUTE_CODE_SIGN_INJECT_BASE_ENTITLEMENTS "NO"
	XCODE_ATTRIBUTE_OTHER_CODE_SIGN_FLAGS			"--options=runtime --timestamp"
)

#------------------------------------------------------------------------------
# POST-BUILD (COPY ASSETS, ETC.)
#------------------------------------------------------------------------------

if(APPLE)
	set(GAME_DATA_TARGET_LOCATION "$<TARGET_FILE_DIR:${GAME_TARGET}>/../Resources")
else()
	set(GAME_DATA_TARGET_LOCATION "$<TARGET_FILE_DIR:${GAME_TARGET}>/Data")
endif()

add_custom_command(TARGET ${GAME_TARGET} POST_BUILD
	COMMAND ${CMAKE_COMMAND} -E copy_directory "${GAME_DATADIR}" "${GAME_DATA_TARGET_LOCATION}")

if(APPLE)
	set(INFO_PLIST "${GAME_DATA_TARGET_LOCATION}/../Info.plist")

	add_custom_command(TARGET ${GAME_TARGET} POST_BUILD
		# Copy extra resources to app bundle
		COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/packaging/mainmenu.nib ${GAME_DATA_TARGET_LOCATION}/mainmenu.nib

		# Info.plist: high-DPI support, Game Mode, honor mainmenu.nib
		COMMAND plutil -replace NSHighResolutionCapable -bool true ${INFO_PLIST}
		COMMAND plutil -replace LSApplicationCategoryType -string "public.app-category.games" ${INFO_PLIST}
		COMMAND plutil -replace NSMainNibFile -string "mainmenu" ${INFO_PLIST}
	)
endif()

# Windows-specific libraries
if(WIN32)
	# Copy SDL3 DLLs to output folder on Windows for convenience
	add_custom_command(TARGET ${GAME_TARGET} POST_BUILD
		COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_RUNTIME_DLLS:${GAME_TARGET}> $<TARGET_FILE_DIR:${GAME_TARGET}>)

	# When installing (cmake --install), copy Visual Studio redistributable DLLs to install location
	include(InstallRequiredSystemLibraries)
endif()

# Copy documentation to output folder
configure_file(${CMAKE_SOURCE_DIR}/packaging/ReadMe.txt.in ${CMAKE_CURRENT_BINARY_DIR}/ReadMe.txt)

#------------------------------------------------------------------------------
# EMSCRIPTEN / WEBASSEMBLY
#------------------------------------------------------------------------------

if(EMSCRIPTEN)
	set(WASM_SHELL_FILE "${CMAKE_SOURCE_DIR}/packaging/emscripten/shell.html")

	# Emscripten output: produce .html + .js + .wasm
	set_target_properties(${GAME_TARGET} PROPERTIES SUFFIX ".html")

	target_link_options(${GAME_TARGET} PRIVATE
		# Full OpenGL ES 2.0 emulation via our custom compat layer (modern_gl.c,
		# vertex_array_compat.c, state_compat.c) instead of LEGACY_GL_EMULATION.
		# LEGACY_GL_EMULATION has vertex-positioning bugs in Emscripten 3.x.
		-sFULL_ES2=1
		# WebGL 2 for better compatibility; UNSIGNED_INT index buffers are natively
		# supported in WebGL 2 (no OES_element_index_uint extension needed).
		-sMAX_WEBGL_VERSION=2
		-sMIN_WEBGL_VERSION=1
		# Asyncify: allows blocking C loops (game main loop, SDL_Delay, etc.)
		# to yield to the browser event loop so frames can be composited.
		-sASYNCIFY=1
		-sASYNCIFY_STACK_SIZE=65536
		# Memory: start at 256 MB, allow growth
		-sINITIAL_MEMORY=268435456
		-sALLOW_MEMORY_GROWTH=1
		# Preload entire Data directory into the virtual filesystem
		"--preload-file=${GAME_DATADIR}@/Data"
		# Export cheat-interface functions so JS can call them
		"$<$<BOOL:${PANGEA_ENABLE_SCRIPTING}>:-sEXPORTED_FUNCTIONS=_main,_WASM_SetFenceCollision,_WASM_GetFenceCollision,_PangeaGame_SetNetworkMatchConfig,_PangeaGame_StartNetworkMatch,_PangeaNet_IsEnabled,_PangeaNet_IsHost,_PangeaNet_GetLocalPlayerIndex,_PangeaNet_GetPlayerCount,_PangeaNet_SendReliable,_PangeaNet_SendUnreliable,_PangeaNet_PollMessage,_PangeaNet_NowMilliseconds,_PangeaNet_ReportDesync,_PangeaNet_ReportMatchEnded,_PangeaGame_DebugGetFrameNumber,_PangeaGame_DebugGetLocalPlayerIndex,_PangeaGame_DebugGetPlayerCount,_PangeaGame_DebugIsNetworkMatchRunning,_PangeaGame_DebugHasDesync,_PangeaGame_DebugGetLastSyncHash,_PangeaGame_DebugGetLastMatchEndReason,_PangeaGame_DebugHasMatchResult,_PangeaGame_DebugGetPlayerPosition,_PangeaGame_DebugSetInputScript,_CroMag_RequestQuit,_CroMagScript_ProbeRaceCompletionJS,_CroMagScript_ProbeRaceProgressJS,_CroMagScript_ProbeTerrainReplacementJS,_CroMagScript_ProbePickupSuppressionJS,_PangeaScript_IsEnabled,_PangeaScript_SetStartupScript,_PangeaScript_Reload,_PangeaScript_GetLastError,_PangeaScript_GetErrorCount,_PangeaScript_GetStatusEnabled,_PangeaScript_GetStatusConfigLoaded,_PangeaScript_GetStatusBundleLoaded,_PangeaScript_GetStatusActiveScriptPath,_PangeaScript_GetStatusLastError,_PangeaScript_GetStatusErrorCount,_PangeaScript_GetStatusBudgetExceededCount,_PangeaScript_GetStatusHooksCalledCount,_PangeaScript_GetStatusScriptsDisabled,_PangeaScript_GetStatusLifecycleTraceJSON>"
		"$<$<NOT:$<BOOL:${PANGEA_ENABLE_SCRIPTING}>>:-sEXPORTED_FUNCTIONS=_main,_WASM_SetFenceCollision,_WASM_GetFenceCollision,_CroMag_RequestQuit,_PangeaGame_SetNetworkMatchConfig,_PangeaGame_StartNetworkMatch,_PangeaNet_IsEnabled,_PangeaNet_IsHost,_PangeaNet_GetLocalPlayerIndex,_PangeaNet_GetPlayerCount,_PangeaNet_SendReliable,_PangeaNet_SendUnreliable,_PangeaNet_PollMessage,_PangeaNet_NowMilliseconds,_PangeaNet_ReportDesync,_PangeaNet_ReportMatchEnded,_PangeaGame_DebugGetFrameNumber,_PangeaGame_DebugGetLocalPlayerIndex,_PangeaGame_DebugGetPlayerCount,_PangeaGame_DebugIsNetworkMatchRunning,_PangeaGame_DebugHasDesync,_PangeaGame_DebugGetLastSyncHash,_PangeaGame_DebugGetLastMatchEndReason,_PangeaGame_DebugHasMatchResult,_PangeaGame_DebugGetPlayerPosition,_PangeaGame_DebugSetInputScript>"
		-sEXPORTED_RUNTIME_METHODS=ccall,cwrap,FS,setCanvasSize
		-lidbfs.js
		# Custom HTML shell page
		"--shell-file=${WASM_SHELL_FILE}"
		# C++ exceptions via emulated implementation (game relies on exceptions)
		-sDISABLE_EXCEPTION_CATCHING=0
	)
endif()
