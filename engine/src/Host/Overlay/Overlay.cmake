# ZOMBI's own text over the finished frame (docs/engine.md, The status overlay): the plain text
# renderer, the build's commit and the status overlay (ZD_OVERLAY). Ours, not the game's; it builds
# into ZOMBI only (never the engine library or librabbids), from engine/CMakeLists.txt's one
# include of this file. The retail game's developer menus' text (Host/DebugFeatures) draws with the
# same text renderer. The portable sources are here; the text renderer's own source (glyphs through the
# OS's font API and a Metal pipeline whose shader is shaders/zd/overlay/text.hlsl) is the OS's, listed in Platform/MacOS.cmake.
set(ZD_OVERLAY_DIR ${CMAKE_CURRENT_LIST_DIR})
add_library(zd_overlay STATIC
  ${ZD_OVERLAY_DIR}/BuildInfo.cpp
  ${ZD_OVERLAY_DIR}/CoopHud.cpp
  ${ZD_OVERLAY_DIR}/NameTagPlace.cpp
  ${ZD_OVERLAY_DIR}/StatusOverlay.cpp
)
# The build's commit for the first line, checked at every build and written only when it changed
# (BuildInfo.cmake), into the build directory
set(ZD_OVERLAY_GENERATED ${CMAKE_BINARY_DIR}/overlay_generated)
add_custom_target(zd_overlay_build_info
  COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR} -DOUT=${ZD_OVERLAY_GENERATED}/overlay/build_info_generated.h
          -P ${ZD_OVERLAY_DIR}/BuildInfo.cmake
  BYPRODUCTS ${ZD_OVERLAY_GENERATED}/overlay/build_info_generated.h
  COMMENT "" VERBATIM)
add_dependencies(zd_overlay zd_overlay_build_info)
set_source_files_properties(${ZD_OVERLAY_DIR}/BuildInfo.cpp PROPERTIES INCLUDE_DIRECTORIES ${ZD_OVERLAY_GENERATED})
# The engine's include roots and src/Host; ZOMBI links the host's libraries (render, platform,
# play) whose code it calls
target_include_directories(zd_overlay PRIVATE ${CMAKE_SOURCE_DIR}/src/Host)
target_link_libraries(zd_overlay PRIVATE zd_engine)
target_link_libraries(ZOMBI PRIVATE zd_overlay)
