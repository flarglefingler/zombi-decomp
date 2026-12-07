# The developer console (ZD_CONSOLE; docs/after-finishing/dev-console.md): a line of text in the window and in the
# headless mode that runs the commands of the DLL's own Cheat and Debug pages and the headless tools' options. Ours,
# not the game's; it builds into ZOMBI only. It draws with the overlay's TextRenderer (Host/Overlay/TextRenderer.h) and has no
# OS code of its own: it is portable.
set(ZD_CONSOLE_DIR ${CMAKE_CURRENT_LIST_DIR})
add_library(zd_console STATIC
  ${ZD_CONSOLE_DIR}/Console.cpp
  ${ZD_CONSOLE_DIR}/ConsolePanel.cpp
  ${ZD_CONSOLE_DIR}/InputLine.cpp
  ${ZD_CONSOLE_DIR}/CommandLine.cpp
  ${ZD_CONSOLE_DIR}/KeyText.cpp
  ${ZD_CONSOLE_DIR}/Commands.cpp
  ${ZD_CONSOLE_DIR}/ConsoleCommands.cpp
  ${ZD_CONSOLE_DIR}/GameCommands.cpp
  ${ZD_CONSOLE_DIR}/PlayerCommands.cpp)
target_include_directories(zd_console PRIVATE ${CMAKE_SOURCE_DIR}/src/Host)
target_link_libraries(zd_console PUBLIC zd_engine PRIVATE zd_overlay zd_play zd_render)
target_link_libraries(ZOMBI PRIVATE zd_console)
