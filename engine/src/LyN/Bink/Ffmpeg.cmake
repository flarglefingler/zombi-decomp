# FFmpeg 9.0.2 is used only as the codec behind the PC Bink call layer. The release is
# fetched without source edits, and only the shipped Bink 1 demuxer and decoders are built.
include(ExternalProject)

set(ZD_FFMPEG_VERSION 9.0.2)
set(ZD_FFMPEG_PREFIX ${CMAKE_BINARY_DIR}/ffmpeg)

# What differs per operating system: the configure line's extra options, the files FFmpeg's build makes (the macOS
# dylibs, Linux's .so with their sonames, MinGW's DLLs with their import libraries) and the names the run-time libraries
# have (ZD_FFMPEG_RUNTIME: what the app's folder carries beside the executable). The names are those of the pinned
# release's major versions (libavformat 63, libavcodec 63, libavutil 61).
set(ZD_FFMPEG_MAJOR_avformat 63)
set(ZD_FFMPEG_MAJOR_avcodec 63)
set(ZD_FFMPEG_MAJOR_avutil 61)
set(ZD_FFMPEG_CONFIGURE_EXTRA)
if(APPLE)
  set(ZD_FFMPEG_CONFIGURE_EXTRA --install-name-dir=@rpath)
  set(ZD_FFMPEG_RUNTIME libavformat.63.dylib libavcodec.63.dylib libavutil.61.dylib)
  set(zdFfmpegByproducts
    ${ZD_FFMPEG_PREFIX}/lib/libavformat.dylib
    ${ZD_FFMPEG_PREFIX}/lib/libavcodec.dylib
    ${ZD_FFMPEG_PREFIX}/lib/libavutil.dylib
    ${ZD_FFMPEG_PREFIX}/lib/libavformat.63.dylib
    ${ZD_FFMPEG_PREFIX}/lib/libavcodec.63.dylib
    ${ZD_FFMPEG_PREFIX}/lib/libavutil.61.dylib)
  set(ZD_FFMPEG_RUNTIME_DIR ${ZD_FFMPEG_PREFIX}/lib)
elseif(WIN32)
  # Cross-compiled with mingw-w64 (engine/cmake/mingw-w64-x86_64.cmake) or built natively under MSYS2 (where the
  # compiler's own triplet is the target and no cross prefix is wanted). The DLLs are installed in bin/, their import
  # libraries in lib/.
  #
  # The DLLs are linked with -static-libgcc -static, like the program and the gamecode library (engine/cmake/mingw-w64-x86_64.cmake):
  # without it avutil-61.dll imports libwinpthread-1.dll (the GCC runtime it links in wants winpthreads; FFmpeg itself uses
  # Windows threads), a DLL a PC does not have, and ZOMBI.exe then fails to load: Windows says "libwinpthread-1.dll was not
  # found", Wine exits 53 and prints nothing. tools/package_windows.sh checks every import of the package.
  if(CMAKE_CROSSCOMPILING)
    get_filename_component(zdCompilerName "${CMAKE_C_COMPILER}" NAME)
    string(REGEX REPLACE "gcc(\\.exe)?$" "" zdCrossPrefix "${zdCompilerName}")
    set(ZD_FFMPEG_CONFIGURE_EXTRA --enable-cross-compile --target-os=mingw32 --arch=x86_64
                                  --cross-prefix=${zdCrossPrefix} --pkg-config=false
                                  "--extra-ldflags=-static-libgcc -static")
  else()
    set(ZD_FFMPEG_CONFIGURE_EXTRA --target-os=mingw32 "--extra-ldflags=-static-libgcc -static")
  endif()
  set(ZD_FFMPEG_RUNTIME avformat-63.dll avcodec-63.dll avutil-61.dll)
  set(zdFfmpegByproducts
    ${ZD_FFMPEG_PREFIX}/bin/avformat-63.dll
    ${ZD_FFMPEG_PREFIX}/bin/avcodec-63.dll
    ${ZD_FFMPEG_PREFIX}/bin/avutil-61.dll
    ${ZD_FFMPEG_PREFIX}/lib/libavformat.dll.a
    ${ZD_FFMPEG_PREFIX}/lib/libavcodec.dll.a
    ${ZD_FFMPEG_PREFIX}/lib/libavutil.dll.a)
  set(ZD_FFMPEG_RUNTIME_DIR ${ZD_FFMPEG_PREFIX}/bin)
else()
  # Linux: built natively with the system's compiler, or cross-compiled with clang against a sysroot
  # (engine/cmake/linux-clang-x86_64.cmake sets ZD_LINUX_CROSS_FLAGS)
  if(CMAKE_CROSSCOMPILING)
    set(ZD_FFMPEG_CONFIGURE_EXTRA --enable-cross-compile --target-os=linux --arch=x86_64 --cc=${CMAKE_C_COMPILER}
                                  --ar=${CMAKE_AR} --ranlib=${CMAKE_RANLIB} --nm=${CMAKE_NM} --strip=${CMAKE_STRIP}
                                  --pkg-config=false "--extra-cflags=${ZD_LINUX_CROSS_FLAGS}"
                                  "--extra-ldflags=${ZD_LINUX_CROSS_FLAGS} -fuse-ld=lld")
  endif()
  set(ZD_FFMPEG_RUNTIME libavformat.so.63 libavcodec.so.63 libavutil.so.61)
  set(zdFfmpegByproducts
    ${ZD_FFMPEG_PREFIX}/lib/libavformat.so
    ${ZD_FFMPEG_PREFIX}/lib/libavcodec.so
    ${ZD_FFMPEG_PREFIX}/lib/libavutil.so
    ${ZD_FFMPEG_PREFIX}/lib/libavformat.so.63
    ${ZD_FFMPEG_PREFIX}/lib/libavcodec.so.63
    ${ZD_FFMPEG_PREFIX}/lib/libavutil.so.61)
  set(ZD_FFMPEG_RUNTIME_DIR ${ZD_FFMPEG_PREFIX}/lib)
endif()

# The x86 assembly needs nasm (or yasm); without one FFmpeg is built with its C code only (the Bink decoders are not
# the hot path of a frame)
if(NOT APPLE)
  find_program(ZD_NASM NAMES nasm yasm)
  if(NOT ZD_NASM)
    list(APPEND ZD_FFMPEG_CONFIGURE_EXTRA --disable-x86asm)
  endif()
endif()

ExternalProject_Add(zd_ffmpeg
  URL https://ffmpeg.org/releases/ffmpeg-${ZD_FFMPEG_VERSION}.tar.xz
  URL_HASH SHA256=8c3850283eb25fa026482078a04051e0be17347b09ef81a0849bec15a96e002e
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  PREFIX ${CMAKE_BINARY_DIR}/ffmpeg-build
  CONFIGURE_COMMAND <SOURCE_DIR>/configure
    --prefix=${ZD_FFMPEG_PREFIX}
    ${ZD_FFMPEG_CONFIGURE_EXTRA}
    --disable-everything
    --disable-avdevice --disable-avfilter --disable-swscale --disable-swresample
    --enable-avformat --enable-avcodec --enable-avutil
    --enable-demuxer=bink
    --enable-decoder=bink,binkaudio_rdft,binkaudio_dct
    --enable-shared --disable-static
    --disable-programs --disable-doc --disable-network --disable-autodetect --disable-iconv
  # The byproducts are what the install writes, and CMake gives them to the build step: the install runs in it, or a
  # first build copies the libraries before they are there
  BUILD_COMMAND make -j8
  COMMAND make install
  INSTALL_COMMAND ""
  BUILD_BYPRODUCTS ${zdFfmpegByproducts})

# The libraries the executables link and load at run time
foreach(part avformat avcodec avutil)
  add_library(zd_ffmpeg_${part} SHARED IMPORTED GLOBAL)
  if(WIN32)
    # (IMPORTED_LOCATION is the DLL, IMPORTED_IMPLIB the library the link reads)
    set(zdFfmpegDll ${ZD_FFMPEG_PREFIX}/bin/${part}-${ZD_FFMPEG_MAJOR_${part}}.dll)
    set_target_properties(zd_ffmpeg_${part} PROPERTIES
      IMPORTED_LOCATION ${zdFfmpegDll}
      IMPORTED_IMPLIB ${ZD_FFMPEG_PREFIX}/lib/lib${part}.dll.a)
  else()
    set_target_properties(zd_ffmpeg_${part} PROPERTIES
      IMPORTED_LOCATION ${ZD_FFMPEG_PREFIX}/lib/lib${part}${CMAKE_SHARED_LIBRARY_SUFFIX})
  endif()
  add_dependencies(zd_ffmpeg_${part} zd_ffmpeg)
endforeach()
