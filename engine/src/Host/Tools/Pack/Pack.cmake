# zd_pack: the data optimiser (docs/after-finishing/data-optimiser.md). Included by engine/CMakeLists.txt and by the
# standalone engine/src/Host/Tools/Pack/CMakeLists.txt (its own build directory, e.g. engine/build-pack).
#   zd_datapack     the library (Host/DataPack) with the engine pieces it reads through: LyN/BigFile (the archives),
#                   LyN/Resource (the resource container) and LyN/K3D/Material (the materials' layers)
#   zd_pack         the command line
#   zd_pack_tests   the unit tests on synthetic archives
# Needs zstd, libFLAC, libvorbis/libogg and liblzma (xz; the .bfz target's LZMA archives) (pkg-config); astcenc is optional (ZD_ASTCENC_ROOT: Arm's astc-encoder
# source tree and its build tree side by side, as astc-encoder-src/ and astc-encoder-build/), and without it the mobile
# target is not available. In the engine's build the tool is optional: without the codecs it is skipped with a message
# (ZD_PACK_REQUIRED, set by the standalone build, makes them required).

set(ZD_PACK_SRC ${CMAKE_CURRENT_LIST_DIR}/../../..)
get_filename_component(ZD_PACK_SRC ${ZD_PACK_SRC} ABSOLUTE)

if(ZD_PACK_REQUIRED)
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(ZD_PACK_CODECS REQUIRED IMPORTED_TARGET libzstd flac vorbis vorbisenc vorbisfile ogg liblzma)
else()
  # A cross build would find the build machine's codecs (pkg-config knows no other), and the tool reads and writes with pread
  # and pwrite: it is a developer tool of macOS and Linux (docs/after-finishing/windows-linux-port.md)
  if(WIN32 OR CMAKE_CROSSCOMPILING)
    message(STATUS "zd_pack skipped: not built for Windows or in a cross build")
    return()
  endif()
  find_package(PkgConfig QUIET)
  if(PkgConfig_FOUND)
    pkg_check_modules(ZD_PACK_CODECS QUIET IMPORTED_TARGET libzstd flac vorbis vorbisenc vorbisfile ogg liblzma)
  endif()
  if(NOT ZD_PACK_CODECS_FOUND)
    message(STATUS "zd_pack skipped: it needs pkg-config, zstd, libFLAC, libvorbis and liblzma (brew install pkg-config zstd flac libvorbis xz)")
    return()
  endif()
endif()

if(NOT TARGET zd_core)
  add_library(zd_core STATIC ${ZD_PACK_SRC}/Gear/Logging/Log.cpp ${ZD_PACK_SRC}/Gear/Math/Random.cpp
    ${ZD_PACK_SRC}/Gear/Logging/DebugSwitches.cpp ${ZD_PACK_SRC}/Gear/Logging/DebugSwitchTable.cpp
    ${ZD_PACK_SRC}/Gear/Logging/Trace.cpp ${ZD_PACK_SRC}/Gear/Core/PerfReport.cpp)
  target_include_directories(zd_core PUBLIC ${ZD_PACK_SRC})
endif()

add_library(zd_datapack STATIC
  ${ZD_PACK_SRC}/Host/DataPack/AstcEncode.cpp
  ${ZD_PACK_SRC}/Host/DataPack/AstcTexture.cpp
  ${ZD_PACK_SRC}/Host/DataPack/BfzPacker.cpp
  ${ZD_PACK_SRC}/Host/DataPack/BfzReader.cpp
  ${ZD_PACK_SRC}/Host/DataPack/BfzSoundChunk.cpp
  ${ZD_PACK_SRC}/Host/DataPack/BfzVerifier.cpp
  ${ZD_PACK_SRC}/Host/DataPack/BfzWriter.cpp
  ${ZD_PACK_SRC}/Host/DataPack/BlockDecode.cpp
  ${ZD_PACK_SRC}/Host/DataPack/Hashing.cpp
  ${ZD_PACK_SRC}/Host/DataPack/LzmaChunk.cpp
  ${ZD_PACK_SRC}/Host/DataPack/LzoEncode.cpp
  ${ZD_PACK_SRC}/Host/DataPack/Packer.cpp
  ${ZD_PACK_SRC}/Host/DataPack/PackIndex.cpp
  ${ZD_PACK_SRC}/Host/DataPack/PackReader.cpp
  ${ZD_PACK_SRC}/Host/DataPack/ParallelFor.cpp
  ${ZD_PACK_SRC}/Host/DataPack/SoundCodecs.cpp
  ${ZD_PACK_SRC}/Host/DataPack/SourceScan.cpp
  ${ZD_PACK_SRC}/Host/DataPack/Statistics.cpp
  ${ZD_PACK_SRC}/Host/DataPack/TextureLayout.cpp
  ${ZD_PACK_SRC}/Host/DataPack/TexturePolicy.cpp
  ${ZD_PACK_SRC}/Host/DataPack/Verifier.cpp
  ${ZD_PACK_SRC}/Host/DataPack/WaveLayout.cpp
  ${ZD_PACK_SRC}/Host/DataPack/ZstdFrames.cpp
  ${ZD_PACK_SRC}/LyN/BigFile/Archive.cpp
  ${ZD_PACK_SRC}/LyN/BigFile/ChunkCache.cpp
  ${ZD_PACK_SRC}/LyN/BigFile/Lzo.cpp
  ${ZD_PACK_SRC}/LyN/Resource/ResourceContainer.cpp
  ${ZD_PACK_SRC}/LyN/K3D/Material.cpp)
target_include_directories(zd_datapack PUBLIC ${ZD_PACK_SRC} ${ZD_PACK_SRC}/LyN ${ZD_PACK_SRC}/Host)
target_link_libraries(zd_datapack PUBLIC zd_core PkgConfig::ZD_PACK_CODECS)

if(APPLE)
  set(ZD_ASTCENC_ROOT "$ENV{HOME}/.cache/zdecomp" CACHE PATH "where astc-encoder-src/ and astc-encoder-build/ are")
  set(ZD_ASTCENC_LIBRARY_NAME astcenc-neon-static)
  if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64")
    set(ZD_ASTCENC_LIBRARY_NAME astcenc-avx2-static)
  endif()
  find_path(ZD_ASTCENC_INCLUDE_DIR astcenc.h PATHS ${ZD_ASTCENC_ROOT}/astc-encoder-src/Source NO_DEFAULT_PATH)
  find_library(ZD_ASTCENC_LIBRARY ${ZD_ASTCENC_LIBRARY_NAME} PATHS ${ZD_ASTCENC_ROOT}/astc-encoder-build/Source
    NO_DEFAULT_PATH)
endif()

if(ZD_ASTCENC_INCLUDE_DIR AND ZD_ASTCENC_LIBRARY)
  message(STATUS "zd_pack: astcenc found (${ZD_ASTCENC_LIBRARY}); the mobile target is available")
  target_compile_definitions(zd_datapack PRIVATE ZD_HAVE_ASTCENC=1)
  target_include_directories(zd_datapack PRIVATE ${ZD_ASTCENC_INCLUDE_DIR})
  target_link_libraries(zd_datapack PRIVATE ${ZD_ASTCENC_LIBRARY})
else()
  message(STATUS "zd_pack: astcenc not found (ZD_ASTCENC_ROOT); the mobile target is not available")
endif()

add_executable(zd_pack ${ZD_PACK_SRC}/Host/Tools/Pack/Pack.cpp ${ZD_PACK_SRC}/Host/Tools/Pack/AstcSample.cpp
  ${ZD_PACK_SRC}/Host/Tools/Pack/CodecSample.cpp)
target_link_libraries(zd_pack PRIVATE zd_datapack)

add_executable(zd_pack_tests ${ZD_PACK_SRC}/Host/Tools/Pack/PackTests.cpp ${ZD_PACK_SRC}/Host/Tools/Pack/SyntheticData.cpp)
target_link_libraries(zd_pack_tests PRIVATE zd_datapack)
