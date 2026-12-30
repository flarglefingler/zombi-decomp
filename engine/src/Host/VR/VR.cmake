# VR (docs/after-finishing/vr.md): the game's 3D view in a headset through OpenXR. Ours, not the game's; included from
# Platform/MacOS.cmake when ZD_VR is on. The Khronos loader is fetched at a pinned release and linked statically; it opens
# the headset's runtime (OXRSys on macOS) at run time.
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
# for the program's, and `catch (const std::exception&)` no longer catches: a missing texture ends the run
get_target_property(zdLoaderOptions openxr_loader COMPILE_OPTIONS)
if(zdLoaderOptions)
  list(FILTER zdLoaderOptions EXCLUDE REGEX "fno-rtti")
  set_target_properties(openxr_loader PROPERTIES COMPILE_OPTIONS "${zdLoaderOptions}")
endif()

add_library(zd_vr STATIC ${CMAKE_CURRENT_LIST_DIR}/EyeCamera.cpp ${CMAKE_CURRENT_LIST_DIR}/HeadAim.cpp ${CMAKE_CURRENT_LIST_DIR}/RestingHeight.cpp ${CMAKE_CURRENT_LIST_DIR}/Shove.cpp ${CMAKE_CURRENT_LIST_DIR}/EyeResolution.cpp ${CMAKE_CURRENT_LIST_DIR}/Swing.cpp ${CMAKE_CURRENT_LIST_DIR}/Toss.cpp ${CMAKE_CURRENT_LIST_DIR}/RecentreTwist.cpp
  ${CMAKE_CURRENT_LIST_DIR}/Controllers.cpp ${CMAKE_CURRENT_LIST_DIR}/EyeOverlay.mm ${CMAKE_CURRENT_LIST_DIR}/Headset.mm)
target_include_directories(zd_vr PRIVATE ${CMAKE_SOURCE_DIR}/src/Host)
target_link_libraries(zd_vr PRIVATE zd_engine zd_render zd_platform openxr_loader "-framework Metal" "-framework Foundation"
  "-framework CoreGraphics" "-framework ImageIO")
set_source_files_properties(${CMAKE_CURRENT_LIST_DIR}/Controllers.cpp PROPERTIES COMPILE_OPTIONS "-Wno-missing-field-initializers")
set_source_files_properties(${CMAKE_CURRENT_LIST_DIR}/EyeOverlay.mm ${CMAKE_CURRENT_LIST_DIR}/Headset.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc;-Wno-missing-field-initializers")
target_link_libraries(ZOMBI PRIVATE zd_vr)

# The controllers' art, into the app's Resources/vr
set(ZD_VR_ASSETS ${CMAKE_SOURCE_DIR}/assets/vr/quest2_controllers.mesh ${CMAKE_SOURCE_DIR}/assets/vr/quest2_controllers.png)
set_source_files_properties(${ZD_VR_ASSETS} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/vr)
target_sources(ZOMBI PRIVATE ${ZD_VR_ASSETS})
