# The window's side of the retail game's own developer features (ZD_DEBUG; docs/debug_features.md):
# the developer pause's key, the menus' keys and the text the DLL's developer menus print. It builds into
# ZOMBI only. It draws with the developer console's TextRenderer (host/devconsole/text_renderer.mm),
# which moves here when the console is removed.
set(ZD_DEBUGFEATURES_DIR ${CMAKE_CURRENT_LIST_DIR})
add_library(zd_debugfeatures STATIC ${ZD_DEBUGFEATURES_DIR}/debug_features.mm)
target_include_directories(zd_debugfeatures PRIVATE ${CMAKE_SOURCE_DIR}/src/host)
target_link_libraries(zd_debugfeatures PRIVATE zd_engine zd_devconsole "-framework AppKit" "-framework Metal")
set_source_files_properties(${ZD_DEBUGFEATURES_DIR}/debug_features.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
target_link_libraries(ZOMBI PRIVATE zd_debugfeatures)
