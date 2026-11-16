# FFmpeg 9.0.2 is used only as the codec behind the PC Bink call layer. The release is
# fetched without source edits, and only the shipped Bink 1 demuxer and decoders are built.
include(ExternalProject)

set(ZD_FFMPEG_VERSION 9.0.2)
set(ZD_FFMPEG_PREFIX ${CMAKE_BINARY_DIR}/ffmpeg)
ExternalProject_Add(zd_ffmpeg
  URL https://ffmpeg.org/releases/ffmpeg-${ZD_FFMPEG_VERSION}.tar.xz
  URL_HASH SHA256=8c3850283eb25fa026482078a04051e0be17347b09ef81a0849bec15a96e002e
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  PREFIX ${CMAKE_BINARY_DIR}/ffmpeg-build
  CONFIGURE_COMMAND <SOURCE_DIR>/configure
    --prefix=${ZD_FFMPEG_PREFIX}
    --install-name-dir=@rpath
    --disable-everything
    --disable-avdevice --disable-avfilter --disable-swscale --disable-swresample
    --enable-avformat --enable-avcodec --enable-avutil
    --enable-demuxer=bink
    --enable-decoder=bink,binkaudio_rdft,binkaudio_dct
    --enable-shared --disable-static
    --disable-programs --disable-doc --disable-network --disable-autodetect --disable-iconv
  BUILD_COMMAND make -j8
  INSTALL_COMMAND make install
  BUILD_BYPRODUCTS
    ${ZD_FFMPEG_PREFIX}/lib/libavformat.dylib
    ${ZD_FFMPEG_PREFIX}/lib/libavcodec.dylib
    ${ZD_FFMPEG_PREFIX}/lib/libavutil.dylib
    ${ZD_FFMPEG_PREFIX}/lib/libavformat.63.dylib
    ${ZD_FFMPEG_PREFIX}/lib/libavcodec.63.dylib
    ${ZD_FFMPEG_PREFIX}/lib/libavutil.61.dylib)

# The dylibs the executables load at run time (their install names), which ZOMBI.app copies into
# its Contents/Frameworks
set(ZD_FFMPEG_RUNTIME libavformat.63.dylib libavcodec.63.dylib libavutil.61.dylib)

foreach(part avformat avcodec avutil)
  add_library(zd_ffmpeg_${part} SHARED IMPORTED GLOBAL)
  set_target_properties(zd_ffmpeg_${part} PROPERTIES
    IMPORTED_LOCATION ${ZD_FFMPEG_PREFIX}/lib/lib${part}.dylib)
  add_dependencies(zd_ffmpeg_${part} zd_ffmpeg)
endforeach()
