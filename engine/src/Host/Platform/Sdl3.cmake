# SDL3 (docs/engine.md, Build and run): the host's window, input, frame loop and gamepads. CMake
# downloads the pinned release the first time a build directory is configured and builds it
# statically into the viewer, so nothing is installed. A local copy of the same release can stand
# in: -DFETCHCONTENT_SOURCE_DIR_SDL3=<its folder>.
include(FetchContent)
set(ZD_SDL_VERSION 3.4.16)
FetchContent_Declare(SDL3
  URL https://github.com/libsdl-org/SDL/releases/download/release-${ZD_SDL_VERSION}/SDL3-${ZD_SDL_VERSION}.tar.gz
  URL_HASH SHA256=7322236cd12090c3eb40b9728be4d49c76f66ad17d04369584d4ecad5cf77c68
  SYSTEM)
# A static library with only what the host uses: the video (Cocoa, Metal) and the joystick and
# gamepad API. The sound stays on CoreAudio (Platform/MacOS/Audio.cpp).
set(SDL_SHARED OFF)
set(SDL_STATIC ON)
set(SDL_TEST_LIBRARY OFF)
set(SDL_TESTS OFF)
set(SDL_EXAMPLES OFF)
set(SDL_INSTALL OFF)
foreach(part AUDIO GPU RENDER CAMERA HAPTIC POWER DIALOG TRAY OPENGL OPENGLES VULKAN)
  set(SDL_${part} OFF)
endforeach()
# The Vulkan backend (ZD_VULKAN) needs SDL_Vulkan_*: the loader is opened at run time, the surface made over the window
if(ZD_VULKAN)
  set(SDL_VULKAN ON)
endif()
# SDL builds with its own warning flags, not the engine's -Wall -Wextra
get_directory_property(ZD_COMPILE_OPTIONS COMPILE_OPTIONS)
set_directory_properties(PROPERTIES COMPILE_OPTIONS "")
FetchContent_MakeAvailable(SDL3)
set_directory_properties(PROPERTIES COMPILE_OPTIONS "${ZD_COMPILE_OPTIONS}")
