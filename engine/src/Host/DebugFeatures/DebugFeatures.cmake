# The window's side of the retail game's own developer features (ZD_DEBUG; docs/debug_features.md):
# the developer pause's key, the menus' keys and the text the DLL's developer menus print. It builds into
# ZOMBI only. It draws with the overlay's TextRenderer (Host/Overlay/TextRenderer.h). It has no OS code
# of its own: it is portable.
set(ZD_DEBUGFEATURES_DIR ${CMAKE_CURRENT_LIST_DIR})
add_library(zd_debugfeatures STATIC ${ZD_DEBUGFEATURES_DIR}/DebugFeatures.cpp)
target_include_directories(zd_debugfeatures PRIVATE ${CMAKE_SOURCE_DIR}/src/Host)
target_link_libraries(zd_debugfeatures PRIVATE zd_engine zd_overlay zd_exe_options)
target_link_libraries(ZOMBI PRIVATE zd_debugfeatures)
