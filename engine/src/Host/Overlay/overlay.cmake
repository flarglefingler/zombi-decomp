# ZOMBI's own text over the finished frame (docs/engine.md, The status overlay): the plain text
# renderer, the build's commit and the status overlay (ZD_OVERLAY). Ours, not the game's; it builds
# into ZOMBI only (never the engine library or librabbids), from engine/CMakeLists.txt's one
# include of this file. The retail game's developer menus' text (Host/DebugFeatures) draws with the
# same text renderer.
set(ZD_OVERLAY_DIR ${CMAKE_CURRENT_LIST_DIR})
set(ZD_OVERLAY_OBJC
  ${ZD_OVERLAY_DIR}/text_renderer.mm
  ${ZD_OVERLAY_DIR}/status_overlay_draw.mm
)
add_library(zd_overlay STATIC
  ${ZD_OVERLAY_DIR}/build_info.cpp
  ${ZD_OVERLAY_DIR}/status_overlay.cpp
  ${ZD_OVERLAY_OBJC}
)
# The build's commit for the first line, checked at every build and written only when it changed
# (build_info.cmake), into the build directory
set(ZD_OVERLAY_GENERATED ${CMAKE_BINARY_DIR}/overlay_generated)
add_custom_target(zd_overlay_build_info
  COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR} -DOUT=${ZD_OVERLAY_GENERATED}/overlay/build_info_generated.h
          -P ${ZD_OVERLAY_DIR}/build_info.cmake
  BYPRODUCTS ${ZD_OVERLAY_GENERATED}/overlay/build_info_generated.h
  COMMENT "" VERBATIM)
add_dependencies(zd_overlay zd_overlay_build_info)
set_source_files_properties(${ZD_OVERLAY_DIR}/build_info.cpp PROPERTIES INCLUDE_DIRECTORIES ${ZD_OVERLAY_GENERATED})
# The engine's include roots and src/Host; ZOMBI links the host's libraries (render, platform,
# play) whose code it calls
target_include_directories(zd_overlay PRIVATE ${CMAKE_SOURCE_DIR}/src/Host)
target_link_libraries(zd_overlay PRIVATE zd_engine "-framework AppKit" "-framework CoreText" "-framework Metal")
set_source_files_properties(${ZD_OVERLAY_OBJC} PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
target_link_libraries(ZOMBI PRIVATE zd_overlay)
