# What Windows and Linux share of the platform layer: everything that is SDL3 alone (docs/after-finishing/windows-linux-port.md).
# Included by Platform/Windows.cmake and Platform/Linux.cmake once zd_platform, zd_overlay and ZOMBI exist. macOS shares none
# of these files but Sdl/SdlInput.cpp and Sdl/SdlFatalBox.cpp: its window is Cocoa and Metal (Platform/MacOS.cmake).
#
#   SdlWindow    the window and its frame loop; the renderer backend's Presenter draws into it
#   SdlApp       Platform.h's window functions over SdlWindow
#   SdlAudio     AudioOutput on an SDL3 audio stream (WASAPI, PipeWire, PulseAudio or ALSA, whichever SDL finds)
#   SdlFolderDialog   chooseFolder on SDL3's native folder dialog
#   SdlFatalBox  fatalBox on SDL3's simple message box
# plus the overlay's text on FreeType (Overlay/FreeType) and the placeholder shader chain until a backend brings its own.
set(ZD_SDL_PLATFORM_DIR ${CMAKE_CURRENT_LIST_DIR})
target_sources(zd_platform PRIVATE
  ${ZD_SDL_PLATFORM_DIR}/SdlWindow.cpp
  ${ZD_SDL_PLATFORM_DIR}/SdlApp.cpp
  ${ZD_SDL_PLATFORM_DIR}/SdlAudio.cpp
  ${ZD_SDL_PLATFORM_DIR}/SdlFolderDialog.cpp
  ${ZD_SDL_PLATFORM_DIR}/SdlFatalBox.cpp
)

include(${CMAKE_SOURCE_DIR}/src/Host/Overlay/FreeType/FreeType.cmake)

# The shaders: a placeholder chain unless a backend has defined its own (Sdl/NoShaderChain.cmake)
if(NOT ZD_VULKAN)
  include(${ZD_SDL_PLATFORM_DIR}/NoShaderChain.cmake)
endif()

# The renderer: until a backend of Windows's and Linux's own is wired in, the null one (Host/Tools/NullRenderer): every call a
# no-op, so the program links, opens its window and runs, and the headless checks run; ZD_NULL_RENDERER=OFF leaves the
# renderer to the backend's own file
option(ZD_NULL_RENDERER "Link the null renderer (no picture) instead of a GPU backend" ON)
if(ZD_NULL_RENDERER AND NOT ZD_VULKAN)
  include(${CMAKE_SOURCE_DIR}/src/Host/Tools/NullRenderer/NullRenderer.cmake)
endif()

# The libraries the program loads at run time sit beside it in app/: FFmpeg's (the gamecode library is built there already).
# The copy depends on the built file itself, so that an FFmpeg that is rebuilt (its configure line changed) replaces the copy
# in app/ (with only the target as the dependency, the first build's copy stayed for ever)
set(ZD_PACKAGE_FFMPEG)
foreach(lib ${ZD_FFMPEG_RUNTIME})
  add_custom_command(OUTPUT ${ZD_PACKAGE_DIR}/${lib}
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${ZD_FFMPEG_RUNTIME_DIR}/${lib} ${ZD_PACKAGE_DIR}/${lib}
    DEPENDS zd_ffmpeg ${ZD_FFMPEG_RUNTIME_DIR}/${lib}
    COMMENT "Copying ${lib} into app/" VERBATIM)
  list(APPEND ZD_PACKAGE_FFMPEG ${ZD_PACKAGE_DIR}/${lib})
endforeach()
add_custom_target(zd_package_ffmpeg DEPENDS ${ZD_PACKAGE_FFMPEG})
foreach(target ZOMBI zd_dump zd_scene zd_sound zd_physics zd_fire zd_nav zd_scr zd_bink)
  if(TARGET ${target})
    add_dependencies(${target} zd_package_ffmpeg)
  endif()
endforeach()
add_dependencies(ZOMBI rabbids)

# The game data (docs/engine.md, The game data): never part of the build. `ninja zombi_data` makes resources/Data in the package a
# link to ZD_DATA_SOURCE (a symbolic link; a junction on Windows), once: nothing is copied. Without the link, `--data <folder>`,
# a Data folder next to the program, or the first launch's folder picker serve as on macOS (App/DataFolder.h).
set(ZD_DATA_SOURCE ${CMAKE_SOURCE_DIR}/../references/app_339230/depot_339231/Data
    CACHE PATH "The game's Data folder that `ninja zombi_data` links into the package")
set(ZD_PACKAGE_DATA_STAMP ${ZD_PACKAGE_RESOURCES}/Data.stamp)
add_custom_command(OUTPUT ${ZD_PACKAGE_DATA_STAMP}
  COMMAND ${CMAKE_COMMAND} -DSRC=${ZD_DATA_SOURCE} -DDEST=${ZD_PACKAGE_RESOURCES}/Data -DSTAMP=${ZD_PACKAGE_DATA_STAMP}
          -P ${ZD_SDL_PLATFORM_DIR}/LinkData.cmake
  COMMENT "Linking the game Data into the package" VERBATIM)
add_custom_target(zombi_data DEPENDS ${ZD_PACKAGE_DATA_STAMP})

# The program's links: threads (the render thread, the loaders) and the loader of the gamecode library
find_package(Threads REQUIRED)
target_link_libraries(zd_engine PUBLIC Threads::Threads ${CMAKE_DL_LIBS})
