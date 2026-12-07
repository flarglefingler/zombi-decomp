# Linux: the one file that names this operating system's part of the host (docs/after-finishing/windows-linux-port.md; the
# layout rule is wave6-platform-layout.md). engine/CMakeLists.txt includes it once, under `elseif(UNIX)` (macOS has taken
# its own branch before). Everything SDL3 does on its own (the window, audio, dialogs, the message box, the text renderer) is
# Sdl/SdlPlatform.cmake's; this file adds what is Linux's: the folders (XDG) and the benchmark's /proc and getrusage reads.
# See the document for what was compiled and what was only syntax-checked.
set(ZD_LINUX_DIR ${CMAKE_CURRENT_LIST_DIR}/Linux)
include(${CMAKE_CURRENT_LIST_DIR}/Sdl/SdlPlatform.cmake)

target_sources(zd_platform PRIVATE ${ZD_LINUX_DIR}/Folders.cpp ${ZD_LINUX_DIR}/BenchStats.cpp)
