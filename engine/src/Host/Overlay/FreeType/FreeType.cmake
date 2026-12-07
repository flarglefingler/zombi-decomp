# The overlay's text renderer on FreeType, for Windows and Linux (docs/after-finishing/windows-linux-port.md): FreeType fetched at a
# pinned release and built statically (nothing is installed), a freely redistributable font fetched at a pinned release and
# embedded in the program as a byte array, and Overlay/FreeType/TextRenderer.cpp added to zd_overlay. Included by
# Platform/Sdl/SdlPlatform.cmake once zd_overlay exists. macOS draws its text through CoreText instead (Overlay/MacOS).
include(FetchContent)

# FreeType 2.14.1 (the FreeType License, FTL, or the GPLv2: this project takes the FTL; THIRD_PARTY_NOTICES.md). The release
# tarball of the FreeType project (its savannah download area, then SourceForge's mirror of the same file).
FetchContent_Declare(freetype
  URL https://download.savannah.gnu.org/releases/freetype/freetype-2.14.1.tar.xz
      https://sourceforge.net/projects/freetype/files/freetype2/2.14.1/freetype-2.14.1.tar.xz/download
  URL_HASH SHA256=32427e8c471ac095853212a37aef816c60b42052d4d9e48230bab3bdf2936ccc
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  SYSTEM)

# Only the outline loader and the rasteriser: no zlib, bzip2, PNG, HarfBuzz or Brotli (the font is a plain TrueType)
set(FT_DISABLE_ZLIB ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BZIP2 ON CACHE BOOL "" FORCE)
set(FT_DISABLE_PNG ON CACHE BOOL "" FORCE)
set(FT_DISABLE_HARFBUZZ ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BROTLI ON CACHE BOOL "" FORCE)
set(FT_ENABLE_ERROR_STRINGS OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF)
# FreeType builds with its own warning flags, not the engine's -Wall -Wextra
get_directory_property(zdCompileOptions COMPILE_OPTIONS)
set_directory_properties(PROPERTIES COMPILE_OPTIONS "")
FetchContent_MakeAvailable(freetype)
set_directory_properties(PROPERTIES COMPILE_OPTIONS "${zdCompileOptions}")

# DejaVu Sans Mono (version 2.37): Bitstream Vera's licence with public-domain changes, free to embed and redistribute
# (THIRD_PARTY_NOTICES.md); a monospace face with the arrows, comparisons, Greek letters, sub- and superscripts, triangles
# and the full block the overlay's atlas lists (Overlay/TextCharacters.h). Not a Microsoft or Apple font, and not a game file.
FetchContent_Declare(dejavu
  URL https://github.com/dejavu-fonts/dejavu-fonts/releases/download/version_2_37/dejavu-fonts-ttf-2.37.tar.bz2
  URL_HASH SHA256=fa9ca4d13871dd122f61258a80d01751d603b4d3ee14095d65453b4e846e17d7
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(dejavu)

# The font as a C array in the program (EmbedFont.cmake), written at build time into the build folder
set(ZD_FONT_FILE ${dejavu_SOURCE_DIR}/ttf/DejaVuSansMono.ttf)
set(ZD_FONT_SOURCE ${CMAKE_BINARY_DIR}/overlay_generated/FontData.cpp)
add_custom_command(OUTPUT ${ZD_FONT_SOURCE}
  COMMAND ${CMAKE_COMMAND} -DFONT=${ZD_FONT_FILE} -DOUT=${ZD_FONT_SOURCE} -P ${CMAKE_CURRENT_LIST_DIR}/EmbedFont.cmake
  DEPENDS ${ZD_FONT_FILE} ${CMAKE_CURRENT_LIST_DIR}/EmbedFont.cmake
  COMMENT "Embedding the overlay's font" VERBATIM)

target_sources(zd_overlay PRIVATE ${CMAKE_CURRENT_LIST_DIR}/TextRenderer.cpp ${ZD_FONT_SOURCE})
target_include_directories(zd_overlay PRIVATE ${CMAKE_SOURCE_DIR}/src/Host)
target_link_libraries(zd_overlay PRIVATE freetype)
