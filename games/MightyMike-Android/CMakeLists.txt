cmake_minimum_required(VERSION 3.21)

set(GAME_TARGET				"MightyMike")
set(GAME_FULL_NAME			"Mighty Mike")
set(GAME_VERSION			"3.0.3")
set(GAME_IDENTIFIER			"io.jor.mightymike")
set(GAME_COPYRIGHT			"© 1995 Pangea Software, Inc., © 2025 Iliyas Jorio.")

set(GAME_DATADIR			"${CMAKE_SOURCE_DIR}/Data")
set(GAME_SRCDIR				"${CMAKE_SOURCE_DIR}/src")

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
option(PANGEA_GAME_TESTS "Build native scripting regression tests on Linux" OFF)
option(PANGEA_ENABLE_LEVEL_METADATA "Enable per-level metadata overrides" ON)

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
# Native WASM exceptions are NOT compatible with ASYNCIFY, which this game
# requires to yield the browser event loop from blocking C while-loops.
# The -fexceptions flag must be set globally (before add_subdirectory calls)
# so that all translation units — including Pomme — use the same ABI.
if(EMSCRIPTEN)
	add_compile_options(-fexceptions)
	add_link_options(-fexceptions)
endif()

#------------------------------------------------------------------------------
# FIND SDL
#------------------------------------------------------------------------------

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
endif()

#------------------------------------------------------------------------------
# DEPENDENCIES
#------------------------------------------------------------------------------

list(PREPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/../../shared/cmake")
add_subdirectory(extern/Pomme)

if(PANGEA_ENABLE_SCRIPTING)
	add_subdirectory("${CMAKE_SOURCE_DIR}/../../shared/script" "${CMAKE_BINARY_DIR}/PangeaScript")
endif()

# OpenGL is not available under Emscripten (WebGL) or Android (GLES3).
if(NOT EMSCRIPTEN AND NOT ANDROID)
	find_package(OpenGL REQUIRED)  # only actually required if we want to force GLRENDER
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
	${CMAKE_SOURCE_DIR}/../../shared/metadata/LevelMetadataJSON.h)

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
target_include_directories(${GAME_TARGET} PRIVATE ${CMAKE_SOURCE_DIR}/../../shared/android)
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
	# On Emscripten and Android we use SDL's renderer instead of desktop OpenGL.
	"$<$<AND:$<NOT:$<BOOL:${EMSCRIPTEN}>>,$<NOT:$<BOOL:${ANDROID}>>>:GLRENDER>"
	#NOVSYNC    # Mighty Mike only
)

target_compile_definitions(${GAME_TARGET} PRIVATE
	GL_SILENCE_DEPRECATION)

if(PANGEA_ENABLE_SCRIPTING)
	target_compile_definitions(${GAME_TARGET} PRIVATE PANGEA_ENABLE_SCRIPTING=1)
endif()
if(PANGEA_ENABLE_LEVEL_METADATA)
	target_compile_definitions(${GAME_TARGET} PRIVATE PANGEA_ENABLE_LEVEL_METADATA=1)
endif()

if(NOT MSVC)
	target_compile_options(${GAME_TARGET} PRIVATE
		# Skip -fexceptions for Emscripten: the global -fexceptions flag set
		# above already provides C++ exception support for all targets.
		$<$<NOT:$<BOOL:${EMSCRIPTEN}>>:-fexceptions>
		-Wall
		-Wextra
		-Wshadow
		-Werror=return-type
		-Wno-multichar
		-Wno-unknown-pragmas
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
if(NOT APPLE AND NOT WIN32)
	target_link_libraries(${GAME_TARGET} PRIVATE m)
endif()

# Link SDL
if(EMSCRIPTEN)
	# Emscripten builds always use the static SDL3 library
	target_link_libraries(${GAME_TARGET} PRIVATE SDL3::SDL3-static)
elseif(NOT SDL_STATIC)
	target_link_libraries(${GAME_TARGET} PRIVATE SDL3::SDL3)
else()
	target_link_libraries(${GAME_TARGET} PRIVATE SDL3::SDL3-static)
endif()

# Link core dependencies
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
	add_executable(MightyMikeFramebufferTest EXCLUDE_FROM_ALL
		../../tests/test_mighty_framebuffer.c
		${GAME_SRCDIR}/Heart/FramebufferFilter.c
		${GAME_SRCDIR}/Heart/FilterThreads.c)
	target_include_directories(MightyMikeFramebufferTest PRIVATE ${GAME_SRCDIR}/Headers)
	if(SDL_STATIC)
		target_link_libraries(MightyMikeFramebufferTest PRIVATE SDL3::SDL3-static)
	else()
		target_link_libraries(MightyMikeFramebufferTest PRIVATE SDL3::SDL3)
	endif()
	target_link_libraries(MightyMikeFramebufferTest PRIVATE Pomme)
endif()

if(EMSCRIPTEN OR ANDROID)
	# Emscripten provides its own OpenGL ES / WebGL layer; no system GL needed.
	# Android links GLES3 below.
	target_link_libraries(${GAME_TARGET} PRIVATE Pomme)
else()
	target_link_libraries(${GAME_TARGET} PRIVATE Pomme OpenGL::GL)
endif()

# Android-specific libraries
if(ANDROID)
	target_link_libraries(${GAME_TARGET} PRIVATE GLESv3 EGL android log)
endif()

if(PANGEA_ENABLE_SCRIPTING)
	target_link_libraries(${GAME_TARGET} PRIVATE PangeaScript)
	include("${CMAKE_CURRENT_SOURCE_DIR}/../../shared/script/data_dependencies.cmake")
endif()

set(PANGEA_ITEM_HOOK_ADAPTER src/Scripting/ScriptBindings.c)
set(PANGEA_ITEM_HOOK_DEFINITIONS PANGEA_ITEM_HOOK_GAME=8)
include(../../shared/script/item_interception_tests.cmake)

if(PANGEA_GAME_TESTS AND PANGEA_ENABLE_SCRIPTING AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
	enable_testing()
	add_executable(MikeScriptDispatchTests tests/test_script_dispatch.c src/Drivers/ObjectManager.c)
	target_compile_definitions(MikeScriptDispatchTests PRIVATE PANGEA_ENABLE_SCRIPTING=1)
	target_compile_options(MikeScriptDispatchTests PRIVATE -ffunction-sections -fdata-sections -UNDEBUG)
	target_link_options(MikeScriptDispatchTests PRIVATE -Wl,--gc-sections)
	target_include_directories(MikeScriptDispatchTests PRIVATE src/Headers src/Scripting ../../shared/script)
	target_link_libraries(MikeScriptDispatchTests PRIVATE Pomme SDL3::SDL3 m)
	add_test(NAME mike_script_dispatch COMMAND MikeScriptDispatchTests)
	add_executable(MikeScriptMechanicsTests tests/test_script_mechanics.c src/Scripting/ScriptMechanics.c src/MeAndMo/MyGuy2.c)
	target_compile_definitions(MikeScriptMechanicsTests PRIVATE PANGEA_ENABLE_SCRIPTING=1)
	target_compile_options(MikeScriptMechanicsTests PRIVATE -ffunction-sections -fdata-sections -UNDEBUG)
	target_link_options(MikeScriptMechanicsTests PRIVATE -Wl,--gc-sections)
	target_include_directories(MikeScriptMechanicsTests PRIVATE src/Headers src/Scripting ../../shared/script)
	target_link_libraries(MikeScriptMechanicsTests PRIVATE Pomme SDL3::SDL3 m)
	add_test(NAME mike_script_mechanics COMMAND MikeScriptMechanicsTests)
	add_executable(MikeScriptWorldGeometryTests tests/test_script_world_geometry.c)
	target_compile_definitions(MikeScriptWorldGeometryTests PRIVATE PANGEA_ENABLE_SCRIPTING=1)
	target_compile_options(MikeScriptWorldGeometryTests PRIVATE -UNDEBUG)
	target_include_directories(MikeScriptWorldGeometryTests PRIVATE src/Headers src/Scripting ../../shared/script)
	target_link_libraries(MikeScriptWorldGeometryTests PRIVATE PangeaScript Pomme SDL3::SDL3 m)
	add_test(NAME mike_script_world_geometry COMMAND MikeScriptWorldGeometryTests)
	add_executable(MikeScriptCustomObjectsTests tests/test_script_custom_objects.c)
	target_compile_definitions(MikeScriptCustomObjectsTests PRIVATE PANGEA_ENABLE_SCRIPTING=1)
	target_compile_options(MikeScriptCustomObjectsTests PRIVATE -UNDEBUG)
	target_include_directories(MikeScriptCustomObjectsTests PRIVATE src/Headers src/Scripting ../../shared/script)
	target_link_libraries(MikeScriptCustomObjectsTests PRIVATE Pomme SDL3::SDL3 m)
	add_test(NAME mike_script_custom_objects COMMAND MikeScriptCustomObjectsTests)
endif()

# Add required frameworks for KillMacMouseAcceleration
if(PANGEA_GAME_TESTS AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
	enable_testing()
	add_executable(MikeShapesCorpusTests tests/test_shapes_corpus.c)
	target_compile_options(MikeShapesCorpusTests PRIVATE -ffunction-sections -fdata-sections -UNDEBUG)
	target_link_options(MikeShapesCorpusTests PRIVATE -Wl,--gc-sections)
	target_include_directories(MikeShapesCorpusTests PRIVATE src/Headers)
	target_link_libraries(MikeShapesCorpusTests PRIVATE Pomme SDL3::SDL3 m)
	if(SANITIZE)
		target_compile_options(MikeShapesCorpusTests PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
		target_link_options(MikeShapesCorpusTests PRIVATE -fsanitize=address,undefined)
	endif()
	add_test(NAME mike_shapes_corpus COMMAND MikeShapesCorpusTests "${GAME_DATADIR}/Shapes/main.shapes")
	add_executable(MikeAreaIntroTests tests/test_area_intro.c src/Heart/AreaIntro.c)
	target_compile_options(MikeAreaIntroTests PRIVATE -UNDEBUG)
	target_include_directories(MikeAreaIntroTests PRIVATE src/Headers)
	target_link_libraries(MikeAreaIntroTests PRIVATE Pomme SDL3::SDL3)
	add_test(NAME mike_area_intro COMMAND MikeAreaIntroTests)
	add_executable(MikeEnemyLimitsTests tests/test_enemy_limits.c src/Enemies/Candy/Enemy_GummyBear.c)
	target_compile_options(MikeEnemyLimitsTests PRIVATE -ffunction-sections -fdata-sections -UNDEBUG)
	target_link_options(MikeEnemyLimitsTests PRIVATE -Wl,--gc-sections)
	target_include_directories(MikeEnemyLimitsTests PRIVATE src/Headers)
	target_link_libraries(MikeEnemyLimitsTests PRIVATE Pomme SDL3::SDL3)
	add_test(NAME mike_enemy_limits COMMAND MikeEnemyLimitsTests)
	foreach(rule_variant IN ITEMS Enabled Disabled)
		set(rule_target MikeScriptRules${rule_variant}Tests)
		add_executable(${rule_target} tests/test_script_rules.c src/Misc/Bonus.c)
		if(rule_variant STREQUAL "Enabled")
			target_compile_definitions(${rule_target} PRIVATE PANGEA_ENABLE_SCRIPTING=1)
		endif()
		target_compile_options(${rule_target} PRIVATE -ffunction-sections -fdata-sections -UNDEBUG)
		target_link_options(${rule_target} PRIVATE -Wl,--gc-sections)
		target_include_directories(${rule_target} PRIVATE src/Headers src/Scripting ../../shared/script ../../shared/metadata)
		target_link_libraries(${rule_target} PRIVATE Pomme SDL3::SDL3)
		add_test(NAME mike_script_rules_${rule_variant} COMMAND ${rule_target})
	endforeach()
endif()

if(APPLE)
	target_link_libraries(${GAME_TARGET} PRIVATE "-framework Foundation" "-framework IOKit")
endif()

#------------------------------------------------------------------------------
# EMSCRIPTEN-SPECIFIC SETTINGS
#------------------------------------------------------------------------------

if(EMSCRIPTEN)
	# Output .js + .wasm
	set_target_properties(${GAME_TARGET} PROPERTIES SUFFIX ".js")

	# Force single-threaded rendering: Emscripten thread support requires
	# serving with COOP/COEP headers; we avoid that complexity here by
	# clamping the render thread count to 1 at compile time.
	target_compile_definitions(${GAME_TARGET} PRIVATE EMSCRIPTEN_SINGLE_THREAD=1)

	# Emscripten link flags:
	#   ALLOW_MEMORY_GROWTH  – let the heap grow as needed
	#   INITIAL_MEMORY       – 32 MB initial heap; the default 16 MB is too small
	#                          because the embedded Data/ folder alone is ~15 MB
	#   ASYNCIFY             – allows blocking C loops to yield back to the browser's
	#                          event loop; required because the game uses tight
	#                          while/do-while loops with SDL_Delay() instead of a
	#                          callback-based main loop
	#   ASYNCIFY_STACK_SIZE  – increase stack for asyncify (default 4096 is too small
	#                          for complex game loops with nested calls)
	#   DISABLE_EXCEPTION_CATCHING – enable JS-based C++ exception support (compatible
	#                          with ASYNCIFY; unlike -fwasm-exceptions which is NOT)
	#   EXPORTED_RUNTIME_METHODS / EXPORTED_FUNCTIONS – expose ccall/cwrap and
	#     our cheat/boot helpers to JavaScript
	#   --embed-file – pack the game's Data folder into the wasm binary
	target_link_options(${GAME_TARGET} PRIVATE
		-sALLOW_MEMORY_GROWTH=1
		-sINITIAL_MEMORY=33554432
		-sMAXIMUM_MEMORY=512mb
		-sASYNCIFY=1
		-sASYNCIFY_STACK_SIZE=65536
		"-sASYNCIFY_IMPORTS=['SDL_Delay','emscripten_sleep']"
		-sDISABLE_EXCEPTION_CATCHING=0
		"-sEXPORTED_RUNTIME_METHODS=['ccall','cwrap','callMain','FS']"
		"-lidbfs.js"
		"--pre-js=${CMAKE_SOURCE_DIR}/packaging/pangea_persistence.js"
		"$<$<BOOL:${PANGEA_ENABLE_SCRIPTING}>:SHELL:-sEXPORTED_FUNCTIONS=['_main','_Boot_SetDirectLevel','_Boot_SetCustomMapPath','_MightyMike_RequestQuit','_Cheat_SetFenceCollision','_Cheat_GetFenceCollision','_MikeScript_SelectMapItemForReplacementJS','_MikeScript_GetSelectedMapItemFieldJS','_MikeScript_ProbeSelectedMapReplacementJS','_MikeScript_ProbeSaveLoadJS','_PangeaScript_IsEnabled','_PangeaScript_SetStartupScript','_PangeaScript_SetConfigPath','_PangeaScript_LoadLevelConfig','_PangeaScript_ProbeScriptedObjectJS','_PangeaScript_Reload','_PangeaScript_GetLastError','_PangeaScript_GetErrorCount','_PangeaScript_GetStatusEnabled','_PangeaScript_GetStatusConfigLoaded','_PangeaScript_GetStatusBundleLoaded','_PangeaScript_GetStatusActiveScriptPath','_PangeaScript_GetStatusLastError','_PangeaScript_GetStatusErrorCount','_PangeaScript_GetStatusBudgetExceededCount','_PangeaScript_GetStatusHooksCalledCount','_PangeaScript_GetStatusScriptsDisabled','_PangeaScript_GetStatusLifecycleTraceJSON']>"
		"$<$<NOT:$<BOOL:${PANGEA_ENABLE_SCRIPTING}>>:SHELL:-sEXPORTED_FUNCTIONS=['_main','_Boot_SetDirectLevel','_Boot_SetCustomMapPath','_MightyMike_RequestQuit','_Cheat_SetFenceCollision','_Cheat_GetFenceCollision']>"
		"--embed-file=${GAME_DATADIR}@/Data"
		-sWASM=1
		-sUSE_WEBGL2=1
		-sMIN_WEBGL_VERSION=2
		-sGL_ENABLE_GET_PROC_ADDRESS=1
	)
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
