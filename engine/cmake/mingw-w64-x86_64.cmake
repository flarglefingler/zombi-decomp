# Cross-compiling for 64-bit Windows with the mingw-w64 GCC toolchain (docs/after-finishing/windows-linux-port.md).
# On this Mac the compilers are Homebrew's (`brew install mingw-w64`, /opt/homebrew/bin/x86_64-w64-mingw32-*); a
# Linux host with the distribution's `mingw-w64` package spells them the same. MSYS2 on Windows has its own native
# compilers and needs no toolchain file. Nothing is installed by this file.
#
#   cmake -S engine -B engine/build-win -G Ninja -DCMAKE_BUILD_TYPE=Release \
#         -DCMAKE_TOOLCHAIN_FILE=engine/cmake/mingw-w64-x86_64.cmake
#
# ZD_MINGW_PREFIX picks another triplet's prefix (x86_64-w64-mingw32 by default), ZD_MINGW_ROOT the folder holding the
# compilers when it is not on PATH.
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)

if(NOT DEFINED ZD_MINGW_PREFIX)
  set(ZD_MINGW_PREFIX x86_64-w64-mingw32)
endif()
if(NOT DEFINED ZD_MINGW_ROOT AND EXISTS /opt/homebrew/bin/${ZD_MINGW_PREFIX}-gcc)
  set(ZD_MINGW_ROOT /opt/homebrew/bin)
endif()
if(DEFINED ZD_MINGW_ROOT)
  set(zdMingwBin ${ZD_MINGW_ROOT}/)
endif()

set(CMAKE_C_COMPILER ${zdMingwBin}${ZD_MINGW_PREFIX}-gcc)
set(CMAKE_CXX_COMPILER ${zdMingwBin}${ZD_MINGW_PREFIX}-g++)
set(CMAKE_RC_COMPILER ${zdMingwBin}${ZD_MINGW_PREFIX}-windres)
set(CMAKE_AR ${zdMingwBin}${ZD_MINGW_PREFIX}-ar CACHE FILEPATH "")
set(CMAKE_RANLIB ${zdMingwBin}${ZD_MINGW_PREFIX}-ranlib CACHE FILEPATH "")

# Programs (cmake's helpers, python) come from the build machine; libraries and headers only from the target's sysroot
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

# The runtime libraries travel with the program, so a tester's machine needs no MinGW install: libgcc, libstdc++ and
# winpthreads linked statically
set(CMAKE_EXE_LINKER_FLAGS_INIT "-static-libgcc -static-libstdc++ -static")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "-static-libgcc -static-libstdc++ -static")
