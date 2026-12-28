# macOS: the one file that names this operating system's part of the host (docs/after-finishing/
# wave6-platform-layout.md): its sources, its frameworks and the .app bundle. engine/CMakeLists.txt
# includes it once, under `if(APPLE)`, after every portable target of the host exists, so the portable
# lists and App.cmake, Overlay.cmake and DebugFeatures.cmake name no framework. A new OS is another file
# like this one (Linux.cmake, Windows.cmake) with its own `if`; Platform/README.md lists what it must give.
set(ZD_MACOS_DIR ${CMAKE_CURRENT_LIST_DIR}/MacOS)

if(ZD_VULKAN)
  target_sources(zd_platform PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/Sdl/SdlApp.cpp ${CMAKE_CURRENT_LIST_DIR}/Sdl/SdlWindow.cpp
    ${CMAKE_CURRENT_LIST_DIR}/Sdl/SdlFatalBox.cpp ${ZD_MACOS_DIR}/FolderDialog.mm
    ${ZD_MACOS_DIR}/Audio.cpp ${ZD_MACOS_DIR}/Folders.cpp ${ZD_MACOS_DIR}/BenchStats.cpp)
  set_source_files_properties(${ZD_MACOS_DIR}/FolderDialog.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
  target_link_libraries(zd_platform PRIVATE "-framework AudioToolbox" "-framework CoreAudio" "-framework AppKit")
  include(${CMAKE_SOURCE_DIR}/src/Host/Overlay/FreeType/FreeType.cmake)
else()
# The platform layer: the window and its frame loop into a CAMetalLayer, the Cocoa folder picker, the fatal-error box, the
# CoreAudio output, the frame's autorelease pool, the app's and the user's folders, and the benchmark's
# process measurements (mach and libmalloc)
target_sources(zd_platform PRIVATE
  ${ZD_MACOS_DIR}/App.mm
  ${ZD_MACOS_DIR}/FolderDialog.mm
  ${CMAKE_CURRENT_LIST_DIR}/Sdl/SdlFatalBox.cpp
  ${ZD_MACOS_DIR}/Audio.cpp
  ${ZD_MACOS_DIR}/FramePool.mm
  ${ZD_MACOS_DIR}/WindowScale.mm
  ${ZD_MACOS_DIR}/Folders.cpp
  ${ZD_MACOS_DIR}/BenchStats.cpp
)
target_link_libraries(zd_platform PRIVATE "-framework Metal" "-framework QuartzCore" "-framework CoreGraphics"
                      "-framework AudioToolbox" "-framework CoreAudio" "-framework AppKit" "-framework Foundation")

# The renderer's one backend: Metal (Render/Metal). Its files share Renderer::Impl through
# Render/Metal/RendererImpl.h (docs/engine.md, Renderer). A second backend would be a folder beside it
# and its own list in the file of the OS it runs on.
set(ZD_METAL_DIR ${CMAKE_SOURCE_DIR}/src/Host/Render/Metal)
set(ZD_METAL_SOURCES
  ${ZD_METAL_DIR}/AmbientOcclusionBloom.mm
  ${ZD_METAL_DIR}/BenchSupport.mm
  ${ZD_METAL_DIR}/Debug.mm
  ${ZD_METAL_DIR}/Device.mm
  ${ZD_METAL_DIR}/Forward.mm
  ${ZD_METAL_DIR}/FinalShading.mm
  ${ZD_METAL_DIR}/FrameBuffers.mm
  ${ZD_METAL_DIR}/GpuProfiler.mm
  ${ZD_METAL_DIR}/MetalObjects.mm
  ${ZD_METAL_DIR}/Lights.mm
  ${ZD_METAL_DIR}/Particles.mm
  ${ZD_METAL_DIR}/PostEffects.mm
  ${ZD_METAL_DIR}/PostProcessing.mm
  ${ZD_METAL_DIR}/Projectors.mm
  ${ZD_METAL_DIR}/Renderer.mm
  ${ZD_METAL_DIR}/Resources.mm
  ${ZD_METAL_DIR}/Shadows.mm
  ${ZD_METAL_DIR}/UserInterface.mm
  ${ZD_METAL_DIR}/VisualItems.mm
)
if(ZD_VR)
  list(APPEND ZD_METAL_SOURCES ${ZD_METAL_DIR}/EyeViews.mm)
endif()
target_sources(zd_render PRIVATE ${ZD_METAL_SOURCES})

target_sources(zd_render PRIVATE ${ZD_METAL_DIR}/ImplLayout.cpp)
target_link_libraries(zd_render PUBLIC "-framework Metal" "-framework CoreGraphics" "-framework ImageIO"
                      "-framework Foundation")

# The overlay's text renderer: glyphs through AppKit and CoreText, drawn with a small Metal pipeline (its shader library,
# zd/overlay/text, is found in the app's Resources through zd_platform's resourcesDir)
target_sources(zd_overlay PRIVATE ${CMAKE_SOURCE_DIR}/src/Host/Overlay/MacOS/TextRenderer.mm)
target_link_libraries(zd_overlay PRIVATE "-framework AppKit" "-framework CoreText" "-framework Metal")

# Objective-C++ with automatic reference counting
set_source_files_properties(
  ${ZD_METAL_SOURCES}
  ${ZD_MACOS_DIR}/App.mm
  ${ZD_MACOS_DIR}/FolderDialog.mm
  ${ZD_MACOS_DIR}/FramePool.mm
  ${CMAKE_SOURCE_DIR}/src/Host/Overlay/MacOS/TextRenderer.mm
  ${ZD_MACOS_DIR}/WindowScale.mm
  PROPERTIES COMPILE_OPTIONS "-fobjc-arc")

if(ZD_VR)
  include(${CMAKE_SOURCE_DIR}/src/Host/VR/VR.cmake)
endif()

endif()

# ZOMBI.app (docs/engine.md, The ZOMBI app): the bundle around the App.cmake executable:
#   Contents/MacOS/ZOMBI           the executable (App/Main.cpp, App/Viewer.cpp, Tools/Play/player.cpp)
#   Contents/Frameworks/           librabbids.dylib (the gamecode) and FFmpeg's three Bink dylibs
#   Contents/Resources/shaders/    the shader libraries (CMakeLists.txt, Shaders)
#   Contents/Resources/ZOMBI.icns  the icon, made from engine/assets/appIcon.png
#   Contents/Resources/Data        the game data, cloned once by `ninja zombi_data`, never by the build
set(ZD_APP ${CMAKE_BINARY_DIR}/ZOMBI.app)
set(ZD_APP_FRAMEWORKS ${ZD_APP}/Contents/Frameworks)
set(ZD_APP_RESOURCES ${ZD_APP}/Contents/Resources)

# The icon: every size macOS asks for, from the user's 1024x1024 PNG (AppIcon.cmake)
set(ZD_APP_ICON_SOURCE ${CMAKE_SOURCE_DIR}/assets/appIcon.png)
set(ZD_APP_ICON ${CMAKE_BINARY_DIR}/app_icon/ZOMBI.icns)
add_custom_command(OUTPUT ${ZD_APP_ICON}
  COMMAND ${CMAKE_COMMAND} -DSRC=${ZD_APP_ICON_SOURCE} -DOUT=${ZD_APP_ICON} -DWORK=${CMAKE_BINARY_DIR}/app_icon
          -P ${ZD_MACOS_DIR}/AppIcon.cmake
  DEPENDS ${ZD_APP_ICON_SOURCE} ${ZD_MACOS_DIR}/AppIcon.cmake
  COMMENT "Making ZOMBI.icns" VERBATIM)
set_source_files_properties(${ZD_APP_ICON} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
target_sources(ZOMBI PRIVATE ${ZD_APP_ICON})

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
  MACOSX_BUNDLE ON
  MACOSX_BUNDLE_INFO_PLIST ${ZD_MACOS_DIR}/Info.plist.in
  MACOSX_BUNDLE_BUNDLE_NAME ZOMBI
  MACOSX_BUNDLE_GUI_IDENTIFIER org.zdecomp.zombi
  MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
  MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
  MACOSX_BUNDLE_ICON_FILE ZOMBI.icns
  BUILD_WITH_INSTALL_RPATH ON
  INSTALL_RPATH "@executable_path/../Frameworks")

# The gamecode library is built straight into Contents/Frameworks (AiNative/LibraryLoading.cpp loads it from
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
# clones ZD_DATA_SOURCE into Contents/Resources/Data once (CloneData.cmake) and leaves a stamp;
# with the stamp there it does nothing.
set(ZD_DATA_SOURCE ${CMAKE_SOURCE_DIR}/../references/app_339230/depot_339231/Data
    CACHE PATH "The game's Data folder that `ninja zombi_data` clones into ZOMBI.app")
set(ZD_APP_DATA_STAMP ${ZD_APP_RESOURCES}/Data.stamp)
add_custom_command(OUTPUT ${ZD_APP_DATA_STAMP}
  COMMAND ${CMAKE_COMMAND} -DSRC=${ZD_DATA_SOURCE} -DDEST=${ZD_APP_RESOURCES}/Data -DSTAMP=${ZD_APP_DATA_STAMP}
          -P ${ZD_MACOS_DIR}/CloneData.cmake
  COMMENT "Cloning the game Data into ZOMBI.app" VERBATIM)
add_custom_target(zombi_data DEPENDS ${ZD_APP_DATA_STAMP})

# The shader chain (HLSL to the .metallib files in Contents/Resources/shaders): the two functions that engine/shaders/
# Shaders.cmake calls, and the check that its compilers are installed
if(ZD_VULKAN)
  set(ZD_PACKAGE_RESOURCES ${ZD_APP_RESOURCES})
  find_library(ZD_MOLTENVK MoltenVK REQUIRED)
  add_custom_command(TARGET ZOMBI POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
    ${ZD_MOLTENVK} ${ZD_APP_FRAMEWORKS}/libMoltenVK.dylib VERBATIM)
else()
  include(${ZD_MACOS_DIR}/MetalShaders.cmake)
endif()
