# The ZOMBI program (docs/engine.md, The ZOMBI app): the one executable that ships. Launched plainly it
# boots like the game (the logos, the start screen, the menu), with the developer console (ZD_CONSOLE) only when
# asked; with --headless first it runs the player without a window, for the regression checks. Included once from
# engine/CMakeLists.txt, after the host's libraries. This file is the portable part (the sources and
# the libraries); the .app bundle that wraps it on macOS (Info.plist, the icon, Contents/Frameworks,
# the cloned game Data) is Platform/MacOS.cmake.
add_executable(ZOMBI
  ${CMAKE_CURRENT_LIST_DIR}/Main.cpp
  ${CMAKE_CURRENT_LIST_DIR}/Viewer.cpp
  ${CMAKE_CURRENT_LIST_DIR}/DataFolder.cpp
  ${CMAKE_CURRENT_LIST_DIR}/AspectSetting.cpp
  ${CMAKE_CURRENT_LIST_DIR}/StartupError.cpp
  ${CMAKE_CURRENT_LIST_DIR}/Bench.cpp
  ${ZD_HEADLESS_SOURCES}
)
target_link_libraries(ZOMBI PRIVATE zd_render zd_platform zd_play)
# The host's modules (app/, platform/, render/, tools/). The headless mode's reading of a continue
# slot's saved level state before the worlds load (Rabbids/Reflection/) comes through src, the engine's root.
target_include_directories(ZOMBI PRIVATE ${CMAKE_SOURCE_DIR}/src/Host)
