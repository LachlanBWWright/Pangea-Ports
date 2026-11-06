cmake_minimum_required(VERSION 3.16)
project(PangeaEditorProbeTests LANGUAGES CXX)
enable_testing()

foreach(mode IN ITEMS enabled disabled default)
  add_executable(editor_probe_${mode} probe.cpp)
  target_compile_features(editor_probe_${mode} PRIVATE cxx_std_17)
  if(mode STREQUAL "enabled")
    target_compile_definitions(editor_probe_${mode} PRIVATE PANGEA_ENABLE_SCRIPTING=1)
  elseif(mode STREQUAL "disabled")
    target_compile_definitions(editor_probe_${mode} PRIVATE PANGEA_ENABLE_SCRIPTING=0)
  endif()
  add_test(NAME editor_probe_${mode}
    COMMAND ${CMAKE_COMMAND} -DEXECUTABLE=$<TARGET_FILE:editor_probe_${mode}>
      -DMODE=${mode} -P ${CMAKE_CURRENT_SOURCE_DIR}/verify.cmake)
endforeach()
