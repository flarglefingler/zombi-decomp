# VR (docs/after-finishing/vr.md): the game's 3D view in a headset through OpenXR. Ours, not the game's; included from
# engine/CMakeLists.txt when ZD_VR is on. The Khronos loader is fetched at a pinned release and linked statically; it opens
# the headset's runtime (OXRSys on macOS, the one registered on Windows) at run time.
include(FetchContent)
set(ZD_OPENXR_VERSION 1.1.67)
FetchContent_Declare(OpenXR
  URL https://github.com/KhronosGroup/OpenXR-SDK/archive/refs/tags/release-${ZD_OPENXR_VERSION}.tar.gz
  URL_HASH SHA256=5c12aa576ca484eea11cc2b3b7b76f33d6e61289e31e933ba674ace882ee4534
  SYSTEM)
set(DYNAMIC_LOADER OFF CACHE BOOL "" FORCE)
get_directory_property(ZD_COMPILE_OPTIONS COMPILE_OPTIONS)
set_directory_properties(PROPERTIES COMPILE_OPTIONS "")
FetchContent_MakeAvailable(OpenXR)
set_directory_properties(PROPERTIES COMPILE_OPTIONS "${ZD_COMPILE_OPTIONS}")
# The loader turns RTTI off for itself. Linked statically its copies of the standard exceptions' type information then stand in
# for the program's, and `catch (const std::exception&)` no longer catches: a missing texture ends the run. Its warnings are
# errors, and mingw-w64's headers give some
get_target_property(zdLoaderOptions openxr_loader COMPILE_OPTIONS)
if(zdLoaderOptions)
  list(FILTER zdLoaderOptions EXCLUDE REGEX "fno-rtti|Werror")
  set_target_properties(openxr_loader PROPERTIES COMPILE_OPTIONS "${zdLoaderOptions}")
endif()

set(ZD_VR_DIR ${CMAKE_CURRENT_LIST_DIR})
add_library(zd_vr STATIC ${ZD_VR_DIR}/Headset.cpp ${ZD_VR_DIR}/EyeCamera.cpp ${ZD_VR_DIR}/EyeResolution.cpp
  ${ZD_VR_DIR}/HeadAim.cpp ${ZD_VR_DIR}/RestingHeight.cpp ${ZD_VR_DIR}/Shove.cpp ${ZD_VR_DIR}/SpeedCheck.cpp ${ZD_VR_DIR}/Swing.cpp ${ZD_VR_DIR}/Toss.cpp
  ${ZD_VR_DIR}/RecentreTwist.cpp ${ZD_VR_DIR}/Controllers.cpp)
target_include_directories(zd_vr PRIVATE ${CMAKE_SOURCE_DIR}/src/Host)
target_link_libraries(zd_vr PRIVATE zd_engine zd_render zd_platform openxr_loader SDL3::SDL3-static)
set_source_files_properties(${ZD_VR_DIR}/Headset.cpp ${ZD_VR_DIR}/Controllers.cpp PROPERTIES
  COMPILE_OPTIONS "-Wno-missing-field-initializers")
target_link_libraries(ZOMBI PRIVATE zd_vr)

# The backend's half. EyeOverlay.mm is one source for both, as the renderer's passes are (Render/Vulkan/Passes/Translate.py)
if(ZD_VULKAN)
  file(MAKE_DIRECTORY ${passDir}/VR)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${ZD_VR_DIR}/EyeOverlay.mm)
  execute_process(COMMAND ${Python3_EXECUTABLE} ${zdVulkanDir}/Passes/Translate.py
    ${ZD_VR_DIR} ${passDir}/VR EyeOverlay.mm COMMAND_ERROR_IS_FATAL ANY)
  target_sources(zd_vr PRIVATE ${passDir}/VR/EyeOverlay.cpp ${ZD_VR_DIR}/Vulkan/HeadsetGraphics.cpp)
  target_link_libraries(zd_vr PRIVATE zd_render_vulkan)
else()
  target_sources(zd_vr PRIVATE ${ZD_VR_DIR}/EyeOverlay.mm ${ZD_VR_DIR}/Metal/HeadsetGraphics.mm)
  set_source_files_properties(${ZD_VR_DIR}/EyeOverlay.mm ${ZD_VR_DIR}/Metal/HeadsetGraphics.mm PROPERTIES
    COMPILE_OPTIONS "-fobjc-arc;-Wno-missing-field-initializers")
  target_link_libraries(zd_vr PRIVATE "-framework Metal" "-framework Foundation")
endif()

# The controllers' art, into the resources' vr folder
set(ZD_VR_ASSETS ${CMAKE_SOURCE_DIR}/assets/vr/quest2_controllers.mesh ${CMAKE_SOURCE_DIR}/assets/vr/quest2_controllers.png)
if(APPLE)
  set_source_files_properties(${ZD_VR_ASSETS} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/vr)
  target_sources(ZOMBI PRIVATE ${ZD_VR_ASSETS})
else()
  add_custom_command(TARGET ZOMBI POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory ${ZD_PACKAGE_RESOURCES}/vr
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${ZD_VR_ASSETS} ${ZD_PACKAGE_RESOURCES}/vr VERBATIM)
endif()
