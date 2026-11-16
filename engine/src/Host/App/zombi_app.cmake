# ZOMBI.app (docs/engine.md, The ZOMBI app): the one program that ships. Launched plainly it boots
# like the game (the logos, the start screen, the menu) with the developer console inside; with
# --headless first it runs the player without a window, for the regression checks. Included once
# from engine/CMakeLists.txt, after the host's libraries. The bundle:
#   Contents/MacOS/ZOMBI           the executable (main.cpp, viewer.cpp, Tools/Play/player.cpp)
#   Contents/Frameworks/           librabbids.dylib (the gamecode) and FFmpeg's three Bink dylibs
#   Contents/Resources/shaders/    the shader libraries (CMakeLists.txt, Shaders)
#   Contents/Resources/ZOMBI.icns  the icon, made from engine/assets/appIcon.png
#   Contents/Resources/Data        the game data, cloned once by `ninja zombi_data`, never by the build
set(ZD_APP ${CMAKE_BINARY_DIR}/ZOMBI.app)
set(ZD_APP_FRAMEWORKS ${ZD_APP}/Contents/Frameworks)
set(ZD_APP_RESOURCES ${ZD_APP}/Contents/Resources)
set(ZD_APP_SOURCES ${CMAKE_CURRENT_LIST_DIR})

# The icon: every size macOS asks for, from the user's 1024x1024 PNG (app_icon.cmake)
set(ZD_APP_ICON_SOURCE ${CMAKE_SOURCE_DIR}/assets/appIcon.png)
set(ZD_APP_ICON ${CMAKE_BINARY_DIR}/app_icon/ZOMBI.icns)
add_custom_command(OUTPUT ${ZD_APP_ICON}
  COMMAND ${CMAKE_COMMAND} -DSRC=${ZD_APP_ICON_SOURCE} -DOUT=${ZD_APP_ICON} -DWORK=${CMAKE_BINARY_DIR}/app_icon
          -P ${ZD_APP_SOURCES}/app_icon.cmake
  DEPENDS ${ZD_APP_ICON_SOURCE} ${ZD_APP_SOURCES}/app_icon.cmake
  COMMENT "Making ZOMBI.icns" VERBATIM)
set_source_files_properties(${ZD_APP_ICON} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)

add_executable(ZOMBI MACOSX_BUNDLE
  ${ZD_APP_SOURCES}/Main.cpp
  ${ZD_APP_SOURCES}/viewer.cpp
  ${ZD_APP_SOURCES}/bundle.cpp
  ${ZD_APP_SOURCES}/data_folder.cpp
  ${ZD_APP_SOURCES}/bench_stats.cpp
  ${ZD_APP_SOURCES}/bench_run.cpp
  ${CMAKE_SOURCE_DIR}/src/Host/Tools/Play/player.cpp
  ${ZD_APP_ICON}
)
target_link_libraries(ZOMBI PRIVATE zd_render zd_platform zd_play)
# The host's modules (app/, platform/, render/, tools/). The headless mode's reading of a continue
# slot's saved level state before the worlds load (Rabbids/Reflection/) comes through src, the engine's root.
target_include_directories(ZOMBI PRIVATE ${CMAKE_SOURCE_DIR}/src/Host)

# The minimum macOS: the one the build targets (CMAKE_OSX_DEPLOYMENT_TARGET, else the compiler's
# default, the SDK's DefaultDeploymentTarget)
if(CMAKE_OSX_DEPLOYMENT_TARGET)
  set(ZD_MACOS_MINIMUM ${CMAKE_OSX_DEPLOYMENT_TARGET})
else()
  execute_process(COMMAND xcrun --sdk macosx --show-sdk-path OUTPUT_VARIABLE sdkPath OUTPUT_STRIP_TRAILING_WHITESPACE)
  file(READ ${sdkPath}/SDKSettings.json sdkSettings)
  string(JSON ZD_MACOS_MINIMUM GET ${sdkSettings} DefaultDeploymentTarget)
endif()

# Info.plist.in's values. The executable finds its libraries in Contents/Frameworks only (no build
# directory paths), so the app runs wherever it's moved.
set_target_properties(ZOMBI PROPERTIES
  MACOSX_BUNDLE_INFO_PLIST ${ZD_APP_SOURCES}/Info.plist.in
  MACOSX_BUNDLE_BUNDLE_NAME ZOMBI
  MACOSX_BUNDLE_GUI_IDENTIFIER org.zdecomp.zombi
  MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
  MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
  MACOSX_BUNDLE_ICON_FILE ZOMBI.icns
  BUILD_WITH_INSTALL_RPATH ON
  INSTALL_RPATH "@executable_path/../Frameworks")

# The gamecode library is built straight into Contents/Frameworks (AiNative/library.cpp loads it from
# there); FFmpeg's dylibs are copied there when they change
set_target_properties(rabbids PROPERTIES LIBRARY_OUTPUT_DIRECTORY ${ZD_APP_FRAMEWORKS})
set(ZD_APP_FFMPEG)
foreach(lib ${ZD_FFMPEG_RUNTIME})
  add_custom_command(OUTPUT ${ZD_APP_FRAMEWORKS}/${lib}
    COMMAND ${CMAKE_COMMAND} -E copy ${ZD_FFMPEG_PREFIX}/lib/${lib} ${ZD_APP_FRAMEWORKS}/${lib}
    DEPENDS ${ZD_FFMPEG_PREFIX}/lib/${lib}
    COMMENT "Copying ${lib} into ZOMBI.app" VERBATIM)
  list(APPEND ZD_APP_FFMPEG ${ZD_APP_FRAMEWORKS}/${lib})
endforeach()
add_custom_target(zd_app_ffmpeg DEPENDS ${ZD_APP_FFMPEG})
add_dependencies(ZOMBI zd_app_ffmpeg)

# The game data (docs/engine.md, The game data): never part of the build. `ninja zombi_data`
# clones ZD_DATA_SOURCE into Contents/Resources/Data once (clone_data.cmake) and leaves a stamp;
# with the stamp there it does nothing.
set(ZD_DATA_SOURCE ${CMAKE_SOURCE_DIR}/../references/app_339230/depot_339231/Data
    CACHE PATH "The game's Data folder that `ninja zombi_data` clones into ZOMBI.app")
set(ZD_APP_DATA_STAMP ${ZD_APP_RESOURCES}/Data.stamp)
add_custom_command(OUTPUT ${ZD_APP_DATA_STAMP}
  COMMAND ${CMAKE_COMMAND} -DSRC=${ZD_DATA_SOURCE} -DDEST=${ZD_APP_RESOURCES}/Data -DSTAMP=${ZD_APP_DATA_STAMP}
          -P ${ZD_APP_SOURCES}/clone_data.cmake
  COMMENT "Cloning the game Data into ZOMBI.app" VERBATIM)
add_custom_target(zombi_data DEPENDS ${ZD_APP_DATA_STAMP})
