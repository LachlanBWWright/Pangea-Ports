add_executable(Bugdom2ScriptGameplayTests test_script_gameplay.c)
add_executable(Bugdom2ScriptDialogTests test_script_dialog_arbitration.c)
add_executable(Bugdom2ScriptNativeItemTests test_script_native_items.c)
add_executable(Bugdom2ScriptNativeCatalogTests test_script_native_catalog.c)
add_executable(Bugdom2ScriptAnimationTests test_script_animations.c)
add_executable(Bugdom2ScriptGeometryTests test_script_world_geometry.c)
add_executable(Bugdom2ScriptSplineDeletionTests test_script_spline_deletion.c)

foreach(test_target IN ITEMS
	Bugdom2ScriptGameplayTests
	Bugdom2ScriptDialogTests
	Bugdom2ScriptNativeItemTests
	Bugdom2ScriptNativeCatalogTests
	Bugdom2ScriptAnimationTests
	Bugdom2ScriptGeometryTests
	Bugdom2ScriptSplineDeletionTests)
	target_include_directories(${test_target} PRIVATE
		$<TARGET_PROPERTY:${GAME_TARGET},INCLUDE_DIRECTORIES>
		${CMAKE_SOURCE_DIR}/extern/Pomme/src)
	target_compile_definitions(${test_target} PRIVATE
		$<TARGET_PROPERTY:${GAME_TARGET},COMPILE_DEFINITIONS>)
	target_compile_options(${test_target} PRIVATE
		-UNDEBUG
		-Wall -Wextra -Werror -Wno-multichar -Wno-unknown-pragmas
		-ffunction-sections -fdata-sections)
	target_link_options(${test_target} PRIVATE -Wl,--gc-sections)
	if(SDL_STATIC)
		target_link_libraries(${test_target} PRIVATE SDL3::SDL3-static m)
	else()
		target_link_libraries(${test_target} PRIVATE SDL3::SDL3 m)
	endif()
	add_test(NAME ${test_target} COMMAND ${test_target})
	set_tests_properties(${test_target} PROPERTIES TIMEOUT 15)
endforeach()
