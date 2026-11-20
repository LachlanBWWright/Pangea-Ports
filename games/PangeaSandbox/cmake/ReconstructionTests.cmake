if(NOT BUILD_TESTING OR EMSCRIPTEN)
  return()
endif()

function(pangea_host_test target source)
  add_executable(${target} ${source})
  target_link_libraries(${target} PRIVATE PangeaSandboxHost)
  target_compile_options(${target} PRIVATE $<IF:$<C_COMPILER_ID:MSVC>,/UNDEBUG,-UNDEBUG>)
  if(MSVC)
    target_link_options(${target} PRIVATE /OPT:REF)
  elseif(APPLE)
    target_link_options(${target} PRIVATE -Wl,-dead_strip)
  else()
    target_link_options(${target} PRIVATE -Wl,--gc-sections)
  endif()
endfunction()

add_test(NAME PangeaSandboxFoundation COMMAND PangeaSandbox --headless --frames 3
  --package "${CMAKE_CURRENT_SOURCE_DIR}/Data/Packages/Foundation/package.json")
add_executable(PangeaScriptBudgetTests Tests/script_budgets.c)
target_link_libraries(PangeaScriptBudgetTests PRIVATE PangeaScript)
add_test(NAME PangeaSandboxScriptBudgets COMMAND PangeaScriptBudgetTests)

pangea_host_test(PangeaCollisionBehaviourTests Tests/collision_behaviour.c)
add_test(NAME PangeaSandboxCollisionBehaviour COMMAND PangeaCollisionBehaviourTests "${CMAKE_CURRENT_SOURCE_DIR}/Tests/collision_behaviour.lua")
pangea_host_test(PangeaShapeQueryTests Tests/query_shapes.c)
add_test(NAME PangeaSandboxShapeQueries COMMAND PangeaShapeQueryTests)
pangea_host_test(PangeaReconstructionTests Tests/reconstruction.cpp)
if(EXISTS "${PANGEA_SANDBOX_TEST_DATA_ROOT}/games/nanosaur2/models/global.bg3d")
foreach(profile nanosaur bugdom bugdom2 ottomatic cromagrally nanosaur2 billyfrontier)
  add_test(NAME PangeaReconstruct_${profile} COMMAND PangeaReconstructionTests
    "${CMAKE_CURRENT_SOURCE_DIR}" "${profile}"
    "${PANGEA_SANDBOX_TEST_DATA_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}/reconstruction-${profile}")
  set_tests_properties(PangeaReconstruct_${profile} PROPERTIES ENVIRONMENT "SDL_AUDIO_DRIVER=dummy;SDL_VIDEO_DRIVER=dummy")
  set_tests_properties(PangeaReconstruct_${profile} PROPERTIES FIXTURES_SETUP reconstruction_${profile})
  add_test(NAME PangeaReconstructBinary_${profile} COMMAND PangeaSandbox --headless --frames 3
    --package "${CMAKE_CURRENT_BINARY_DIR}/reconstruction-${profile}/package.json")
  set_tests_properties(PangeaReconstructBinary_${profile} PROPERTIES FIXTURES_REQUIRED reconstruction_${profile}
    ENVIRONMENT "SDL_AUDIO_DRIVER=dummy;SDL_VIDEO_DRIVER=dummy")
endforeach()
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND EXISTS "${PANGEA_SANDBOX_TEST_DATA_ROOT}/games/ottomatic/skeletons/BrainAlien.bg3d")
  pangea_host_test(PangeaSnapshotAllocationTests Tests/snapshot_model.cpp)
  target_compile_definitions(PangeaSnapshotAllocationTests PRIVATE PANGEA_CHECKPOINT_ALLOCATION_TEST=1)
  target_link_options(PangeaSnapshotAllocationTests PRIVATE -Wl,--wrap=calloc,--wrap=malloc,--wrap=Sandbox_AnimationPrepare)
  add_test(NAME PangeaSandboxSnapshotAllocation COMMAND PangeaSnapshotAllocationTests
    "${CMAKE_CURRENT_SOURCE_DIR}/Data/Packages/Workshop"
    "${PANGEA_SANDBOX_TEST_DATA_ROOT}/games/ottomatic/skeletons/BrainAlien.bg3d"
    "${PANGEA_SANDBOX_TEST_DATA_ROOT}/games/ottomatic/skeletons/BrainAlien.skeleton.rsrc"
    "${CMAKE_CURRENT_BINARY_DIR}/allocation-snapshot-fixture")
endif()

add_executable(PangeaCameraTests Tests/camera.c Source/camera.c)
target_link_libraries(PangeaCameraTests PRIVATE PangeaEngine SDL3::SDL3)
target_include_directories(PangeaCameraTests PRIVATE Source)
add_test(NAME PangeaSandboxCameras COMMAND PangeaCameraTests)
add_executable(PangeaAttachmentTests Tests/attachments.c Source/attachments.c)
target_link_libraries(PangeaAttachmentTests PRIVATE PangeaEngine SDL3::SDL3)
target_include_directories(PangeaAttachmentTests PRIVATE Source ../../shared/script)
add_test(NAME PangeaSandboxAttachments COMMAND PangeaAttachmentTests)
add_executable(PangeaGeometryLayersTests Tests/geometry_layers.c)
target_link_libraries(PangeaGeometryLayersTests PRIVATE PangeaEngine)
add_test(NAME PangeaSandboxGeometryLayers COMMAND PangeaGeometryLayersTests)
add_executable(PangeaAnimationEventTests Tests/animation_events.c)
target_link_libraries(PangeaAnimationEventTests PRIVATE PangeaEngine)
add_test(NAME PangeaSandboxAnimationEvents COMMAND PangeaAnimationEventTests)
pangea_host_test(PangeaGeometryParseTests Tests/geometry_parse.c)
add_test(NAME PangeaSandboxGeometryParsing COMMAND PangeaGeometryParseTests)
pangea_host_test(PangeaPresentationPackageTests Tests/presentation_package.cpp)
add_test(NAME PangeaSandboxPresentationAssets COMMAND PangeaPresentationPackageTests "${CMAKE_CURRENT_BINARY_DIR}/presentation-fixture")
pangea_host_test(PangeaPresentationRenderTests Tests/presentation_render.c)
add_test(NAME PangeaSandboxPresentationRendering COMMAND PangeaPresentationRenderTests "${CMAKE_CURRENT_BINARY_DIR}/presentation-render.tga")
set_tests_properties(PangeaSandboxPresentationRendering PROPERTIES ENVIRONMENT "SDL_VIDEO_DRIVER=offscreen;SDL_SHUTDOWN_DBUS_ON_QUIT=1" SKIP_RETURN_CODE 77)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../../originals/nanosaur2/Data/Sprites/fonts/font.png")
  add_test(NAME PangeaSandboxOriginalFont COMMAND PangeaPresentationPackageTests
    "${CMAKE_CURRENT_BINARY_DIR}/presentation-original-font"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../originals/nanosaur2/Data/Sprites/fonts/font.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../originals/nanosaur2/Data/Sprites/fonts/font.txt")
endif()
pangea_host_test(PangeaSnapshotExtensionTests Tests/snapshot_extensions.cpp)
target_include_directories(PangeaSnapshotExtensionTests PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/PangeaEngine/dependencies")
add_test(NAME PangeaSandboxSnapshotExtensions COMMAND PangeaSnapshotExtensionTests
  "${CMAKE_CURRENT_SOURCE_DIR}/Data/Packages/Workshop" "${CMAKE_CURRENT_BINARY_DIR}/snapshot-extensions-fixture")
pangea_host_test(PangeaSnapshotGeometryTests Tests/snapshot_geometry.cpp)
target_include_directories(PangeaSnapshotGeometryTests PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/PangeaEngine/dependencies")
add_test(NAME PangeaSandboxSnapshotGeometry COMMAND PangeaSnapshotGeometryTests)
add_executable(PangeaGeometryTextureTests Tests/geometry_texture.c)
target_link_libraries(PangeaGeometryTextureTests PRIVATE PangeaEngine)
add_test(NAME PangeaSandboxGeometryTextures COMMAND PangeaGeometryTextureTests "${CMAKE_CURRENT_BINARY_DIR}/geometry-texture.tga")
add_executable(PangeaPackageLimitsTests Tests/package_limits.cpp)
target_link_libraries(PangeaPackageLimitsTests PRIVATE PangeaEngine)
add_test(NAME PangeaSandboxPackageLimits COMMAND PangeaPackageLimitsTests "${CMAKE_CURRENT_BINARY_DIR}/package-limits-fixture")
add_executable(PangeaPresentationTests Tests/presentation.c Source/presentation.c)
target_link_libraries(PangeaPresentationTests PRIVATE PangeaEngine)
target_include_directories(PangeaPresentationTests PRIVATE Source)
add_test(NAME PangeaSandboxPresentation COMMAND PangeaPresentationTests "${CMAKE_CURRENT_BINARY_DIR}/presentation-test.tga")
add_executable(PangeaWorldDataTests Tests/world_data.c)
target_link_libraries(PangeaWorldDataTests PRIVATE PangeaEngine)
add_test(NAME PangeaSandboxWorldData COMMAND PangeaWorldDataTests)
add_executable(PangeaWorldImportTests Tests/world_import.c)
target_link_libraries(PangeaWorldImportTests PRIVATE PangeaEngine PangeaLua)
foreach(target PangeaScriptBudgetTests PangeaCameraTests PangeaAttachmentTests
    PangeaGeometryLayersTests PangeaAnimationEventTests PangeaGeometryTextureTests
    PangeaPackageLimitsTests PangeaPresentationTests PangeaWorldDataTests PangeaWorldImportTests)
  target_compile_options(${target} PRIVATE $<IF:$<C_COMPILER_ID:MSVC>,/UNDEBUG,-UNDEBUG>)
endforeach()
if(EXISTS "${PANGEA_SANDBOX_TEST_DATA_ROOT}/games/nanosaur2/models/global.bg3d")
  add_test(NAME PangeaSandboxWorldImports COMMAND PangeaWorldImportTests
    "${CMAKE_CURRENT_SOURCE_DIR}/Tests/world_import.lua" "${PANGEA_SANDBOX_TEST_DATA_ROOT}/../..")
endif()
foreach(module geometry limits presentation query_shapes)
  add_test(NAME PangeaSandboxLua_${module} COMMAND PangeaSandbox --headless --frames 3
    --script "${CMAKE_CURRENT_SOURCE_DIR}/Tests/${module}.lua")
endforeach()
add_test(NAME PangeaSandboxBuiltinModules COMMAND PangeaSandbox --headless --frames 3
  --script "${CMAKE_CURRENT_SOURCE_DIR}/Tests/builtin_modules.lua")
