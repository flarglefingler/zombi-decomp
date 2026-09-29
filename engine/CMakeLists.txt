cmake_minimum_required(VERSION 3.25)
project(zombi_engine LANGUAGES C CXX OBJCXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OBJCXX_STANDARD 20)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

add_compile_options(-Wall -Wextra -Wno-unused-parameter)

# Engine core: data formats and systems, no platform code. Mirrors LyN's modules.
add_library(zd_engine STATIC
  src/core/log.cpp
  src/big/lzo.cpp
  src/big/archive.cpp
  src/res/resource.cpp
  src/obj/object.cpp
  src/obj/group.cpp
  src/obj/zone.cpp
  src/wor/world.cpp
  src/wor/group.cpp
  src/k3d/texture.cpp
  src/k3d/material.cpp
  src/k3d/visual.cpp
  src/k3d/curve.cpp
  src/k3d/lensflare.cpp
  src/k3d/light.cpp
  src/k3d/lightmap.cpp
  src/k3d/scene.cpp
  src/snd/wave.cpp
  src/snd/set.cpp
  src/snd/smp.cpp
  src/snd/smx.cpp
  src/snd/attenuation.cpp
  src/snd/mixer.cpp
  src/snd/stream.cpp
  src/snd/system.cpp
  src/snd/kit.cpp
  src/snd/field.cpp
  src/snd/world.cpp
  src/vfx/par.cpp
  src/vfx/pam.cpp
  src/vfx/particles.cpp
)
target_include_directories(zd_engine PUBLIC src)

# Command-line tools for checking the engine against the Python tools.
add_executable(zd_dump src/tools/dump.cpp)
target_link_libraries(zd_dump PRIVATE zd_engine)
add_executable(zd_scene src/tools/scene.cpp)
target_link_libraries(zd_scene PRIVATE zd_engine)
add_executable(zd_sound src/tools/sound.cpp)
target_link_libraries(zd_sound PRIVATE zd_engine)

# Metal renderer and macOS platform layer.
add_library(zd_render STATIC src/render/metal/renderer.mm)
target_link_libraries(zd_render PUBLIC zd_engine "-framework Metal" "-framework CoreGraphics" "-framework ImageIO"
                      "-framework Foundation")
add_library(zd_platform STATIC src/platform/macos/app.mm src/platform/macos/audio.cpp)
target_link_libraries(zd_platform PUBLIC zd_engine "-framework AppKit" "-framework Metal" "-framework MetalKit"
                      "-framework QuartzCore" "-framework AudioToolbox" "-framework CoreAudio")
set_source_files_properties(src/render/metal/renderer.mm src/platform/macos/app.mm
                            PROPERTIES COMPILE_OPTIONS "-fobjc-arc")

# The viewer. Shaders are compiled at startup from the copy next to the executable.
add_executable(zd_viewer src/app/viewer.cpp)
target_link_libraries(zd_viewer PRIVATE zd_render zd_platform)
file(GLOB ZD_SHADERS CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/shaders/*.metal)
add_custom_target(zd_shaders ALL
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/shaders ${CMAKE_BINARY_DIR}/shaders
  SOURCES ${ZD_SHADERS})
add_dependencies(zd_viewer zd_shaders)
