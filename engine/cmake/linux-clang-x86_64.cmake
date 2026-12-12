# Cross-compiling for 64-bit Linux (glibc, x86-64) from macOS with LLVM's clang and lld against a Debian 12 sysroot
# (docs/after-finishing/windows-linux-port.md). Nothing is installed by this file; the sysroot is made by
# tools/linux_cross_sysroot.sh from pinned Debian packages (checked by SHA-256), the compilers are Homebrew's (`brew install llvm lld`).
# A Linux machine builds natively with its own compiler and needs no toolchain file.
#
#   tools/linux_cross_sysroot.sh engine/build-linux-sysroot
#   cmake -S engine -B engine/build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release \
#         -DCMAKE_TOOLCHAIN_FILE=$PWD/engine/cmake/linux-clang-x86_64.cmake -DZD_LINUX_SYSROOT=$PWD/engine/build-linux-sysroot
#
# ZD_LLVM_ROOT picks the LLVM folder (default /opt/homebrew/opt/llvm), ZD_LINUX_GCC_VERSION the libstdc++ the sysroot carries
# (12: Debian 12's). The program is linked against the sysroot's libstdc++ and glibc 2.36: it runs on a Linux with glibc 2.36
# or newer. What this proves is that the sources compile and link for Linux, not that the result runs.
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR x86_64)

# The compiler checks CMake builds are separate projects: they read these too
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES ZD_LINUX_SYSROOT ZD_LLVM_ROOT ZD_LINUX_GCC_VERSION)
if(NOT DEFINED ZD_LINUX_SYSROOT)
  message(FATAL_ERROR "Set -DZD_LINUX_SYSROOT=<folder made by tools/linux_cross_sysroot.sh>")
endif()
if(NOT DEFINED ZD_LLVM_ROOT)
  set(ZD_LLVM_ROOT /opt/homebrew/opt/llvm)
endif()
if(NOT DEFINED ZD_LINUX_GCC_VERSION)
  set(ZD_LINUX_GCC_VERSION 12)
endif()

set(CMAKE_C_COMPILER ${ZD_LLVM_ROOT}/bin/clang)
set(CMAKE_CXX_COMPILER ${ZD_LLVM_ROOT}/bin/clang++)
set(CMAKE_AR ${ZD_LLVM_ROOT}/bin/llvm-ar CACHE FILEPATH "")
set(CMAKE_RANLIB ${ZD_LLVM_ROOT}/bin/llvm-ranlib CACHE FILEPATH "")
set(CMAKE_NM ${ZD_LLVM_ROOT}/bin/llvm-nm CACHE FILEPATH "")
set(CMAKE_STRIP ${ZD_LLVM_ROOT}/bin/llvm-strip CACHE FILEPATH "")

# The target, the sysroot and the libstdc++ the sysroot carries (the compiler is told where, so it looks nowhere on the Mac)
set(CMAKE_SYSROOT ${ZD_LINUX_SYSROOT})
set(zdLinuxFlags "--target=x86_64-linux-gnu --gcc-install-dir=${ZD_LINUX_SYSROOT}/usr/lib/gcc/x86_64-linux-gnu/${ZD_LINUX_GCC_VERSION}")
set(CMAKE_C_FLAGS_INIT "${zdLinuxFlags}")
set(CMAKE_CXX_FLAGS_INIT "${zdLinuxFlags}")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-fuse-ld=lld")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "-fuse-ld=lld")
set(CMAKE_MODULE_LINKER_FLAGS_INIT "-fuse-ld=lld")

# What FFmpeg's configure is told (LyN/Bink/Ffmpeg.cmake): the same target, sysroot and linker
set(ZD_LINUX_CROSS_FLAGS "${zdLinuxFlags} --sysroot=${ZD_LINUX_SYSROOT}")

# Programs (cmake's helpers, python) come from the build machine; libraries and headers only from the sysroot
set(CMAKE_FIND_ROOT_PATH ${ZD_LINUX_SYSROOT})
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
