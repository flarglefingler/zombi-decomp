# Windows: the one file that names this operating system's part of the host (docs/after-finishing/windows-linux-port.md; the
# layout rule is wave6-platform-layout.md). engine/CMakeLists.txt includes it once, under `if(WIN32)`, after every portable
# target of the host exists. Everything SDL3 does on its own (the window, audio, dialogs, the message box, the text
# renderer) is Sdl/SdlPlatform.cmake's; this file adds what is Windows's: the folders, the benchmark's process measurements,
# the libraries and the manifest. Compiled with mingw-w64 from macOS (engine/cmake/mingw-w64-x86_64.cmake); never run on Windows.
set(ZD_WINDOWS_DIR ${CMAKE_CURRENT_LIST_DIR}/Windows)
include(${CMAKE_CURRENT_LIST_DIR}/Sdl/SdlPlatform.cmake)

# Known Folders for the user's files, GetModuleFileNameW for the program's, the process times for the benchmark
target_sources(zd_platform PRIVATE ${ZD_WINDOWS_DIR}/Folders.cpp ${ZD_WINDOWS_DIR}/BenchStats.cpp ${ZD_WINDOWS_DIR}/Console.cpp)
target_link_libraries(zd_platform PUBLIC ole32 shell32 uuid psapi)
# The portable layer's own Windows calls (Gear/Core/Portable.cpp: the temp folder, the stack walk)
target_link_libraries(zd_core PUBLIC ole32 shell32 uuid dbghelp)

# The program's manifest, as a resource compiled by windres: UTF-8 as the ANSI code page, long paths, per-monitor DPI
target_sources(ZOMBI PRIVATE ${ZD_WINDOWS_DIR}/ZOMBI.rc)
set_source_files_properties(${ZD_WINDOWS_DIR}/ZOMBI.rc PROPERTIES OBJECT_DEPENDS "${ZD_WINDOWS_DIR}/ZOMBI.manifest;${ZD_WINDOWS_DIR}/ZOMBI.ico")

# ZOMBI.exe is a GUI-subsystem program (-mwindows): no black console window opens beside the game when it is started from
# Explorer. main() starts with Console.cpp's attachParentConsole, which gives it back the terminal it was started from (cmd,
# PowerShell, Wine's) for the tool modes (--list-switches, --headless, ...); the log goes to the log file as ever. The tools
# (zd_dump.exe, ...) keep the console subsystem. mingw-w64's start-up code calls main() in both subsystems.
set_target_properties(ZOMBI PROPERTIES WIN32_EXECUTABLE ON)
