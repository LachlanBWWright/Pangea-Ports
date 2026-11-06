if(PANGEA_ENABLE_SCRIPTING AND CMAKE_SYSTEM_NAME STREQUAL "Linux"
	AND (BUILD_TESTING OR PANGEA_BUILD_GAMEPLAY_TESTS OR PANGEA_BUILD_SCRIPT_TESTS
		OR PANGEA_BUILD_NATIVE_SCRIPT_TESTS OR PANGEA_BUILD_SCRIPT_ADAPTER_TESTS OR PANGEA_GAME_TESTS))
	enable_testing()
	add_executable(ScriptItemInterceptionTests "${CMAKE_CURRENT_LIST_DIR}/test_item_interception.c")
	target_include_directories(ScriptItemInterceptionTests PRIVATE "$<TARGET_PROPERTY:${GAME_TARGET},INCLUDE_DIRECTORIES>")
	target_compile_definitions(ScriptItemInterceptionTests PRIVATE
		"$<TARGET_PROPERTY:${GAME_TARGET},COMPILE_DEFINITIONS>"
		PANGEA_ENABLE_SCRIPTING=1
		"PANGEA_ITEM_HOOK_ADAPTER=\"${CMAKE_CURRENT_SOURCE_DIR}/${PANGEA_ITEM_HOOK_ADAPTER}\""
		${PANGEA_ITEM_HOOK_DEFINITIONS})
	target_compile_options(ScriptItemInterceptionTests PRIVATE -UNDEBUG -ffunction-sections -fdata-sections -Wno-multichar)
	target_link_options(ScriptItemInterceptionTests PRIVATE -Wl,--gc-sections)
	target_link_libraries(ScriptItemInterceptionTests PRIVATE Pomme m)
	if(TARGET SDL3::SDL3)
		target_link_libraries(ScriptItemInterceptionTests PRIVATE SDL3::SDL3)
	else()
		target_link_libraries(ScriptItemInterceptionTests PRIVATE SDL3::SDL3-static)
	endif()
	add_test(NAME script_item_interception COMMAND ScriptItemInterceptionTests)
endif()
