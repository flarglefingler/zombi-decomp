# zd_viewer's developer console (docs/devconsole.md): ours, not the game's. It builds into zd_viewer
# only (never the engine library or librabbids), from engine/CMakeLists.txt's one include of this
# file; deleting the folder, that include and the viewer's "devconsole:" calls removes it.
set(ZD_DEVCONSOLE_DIR ${CMAKE_CURRENT_LIST_DIR})
set(ZD_DEVCONSOLE_OBJC
  ${ZD_DEVCONSOLE_DIR}/text_renderer.mm
  ${ZD_DEVCONSOLE_DIR}/view.mm
  ${ZD_DEVCONSOLE_DIR}/handler.mm
)
add_library(zd_devconsole STATIC
  ${ZD_DEVCONSOLE_DIR}/registry.cpp
  ${ZD_DEVCONSOLE_DIR}/parser.cpp
  ${ZD_DEVCONSOLE_DIR}/log_capture.cpp
  ${ZD_DEVCONSOLE_DIR}/launch.cpp
  ${ZD_DEVCONSOLE_DIR}/console.cpp
  ${ZD_DEVCONSOLE_DIR}/console_commands.cpp
  ${ZD_DEVCONSOLE_DIR}/env_vars.cpp
  ${ZD_DEVCONSOLE_DIR}/level_commands.cpp
  ${ZD_DEVCONSOLE_DIR}/input_line.cpp
  ${ZD_DEVCONSOLE_DIR}/overlay.cpp
  ${ZD_DEVCONSOLE_DIR}/render_commands.cpp
  ${ZD_DEVCONSOLE_DIR}/game_commands.cpp
  ${ZD_DEVCONSOLE_DIR}/build_info.cpp
  ${ZD_DEVCONSOLE_DIR}/devconsole.cpp
  ${ZD_DEVCONSOLE_OBJC}
)
# The build's commit for the overlay, checked at every build and written only when it changed
# (build_info.cmake), into the build directory
set(ZD_DEVCONSOLE_GENERATED ${CMAKE_BINARY_DIR}/devconsole_generated)
add_custom_target(zd_devconsole_build_info
  COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR} -DOUT=${ZD_DEVCONSOLE_GENERATED}/devconsole/build_info_generated.h
          -P ${ZD_DEVCONSOLE_DIR}/build_info.cmake
  BYPRODUCTS ${ZD_DEVCONSOLE_GENERATED}/devconsole/build_info_generated.h
  COMMENT "" VERBATIM)
add_dependencies(zd_devconsole zd_devconsole_build_info)
set_source_files_properties(${ZD_DEVCONSOLE_DIR}/build_info.cpp PROPERTIES INCLUDE_DIRECTORIES ${ZD_DEVCONSOLE_GENERATED})
# The engine's include roots and src/host; zd_viewer links the host's libraries (render, platform,
# play) whose code it calls
target_include_directories(zd_devconsole PRIVATE ${CMAKE_SOURCE_DIR}/src/host)
target_link_libraries(zd_devconsole PRIVATE zd_engine "-framework AppKit" "-framework CoreText" "-framework Metal")
set_source_files_properties(${ZD_DEVCONSOLE_OBJC} PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
target_link_libraries(zd_viewer PRIVATE zd_devconsole)
