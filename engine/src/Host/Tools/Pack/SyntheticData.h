#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "Gear/Types.h"

// Small synthetic inputs for zd_pack_tests: .bfz archives the engine's LyN::BigFile::Archive reads (the header, file
// table, name slots and one chunk-table block of tools/zombi/bfz.py, with every chunk an LZO1X block of literals and the
// end marker), and the resource files the packer looks into (a .tdt with a full mip chain, a .tex naming it, a lightmap
// list or UI file naming the .tex, a RIFF/WAVE .son). Nothing here comes from the game's data.
// Ours.

namespace Host::Tools {

struct SyntheticFile {
    u32 key = 0;
    std::string name;
    std::vector<u8> bytes;
};

void writeSyntheticArchive(const std::filesystem::path& path, const std::vector<SyntheticFile>& files);

// A resource file: the 0x20-byte header with `tag`, the data section, then a reference table naming `references`
std::vector<u8> syntheticResource(const char* tag, const std::vector<u8>& data, const std::vector<u32>& references);

// A .tdt of `format` (an exe code), width x height, a full chain down to 1 pixel, pixels from a seed
std::vector<u8> syntheticTexture(u8 format, u32 width, u32 height, u32 seed);

// A .son: RIFF/WAVE with a "LySE" chunk and PCM16, `frames` sample frames of a tone per channel
std::vector<u8> syntheticWave(u32 channels, u32 sampleRate, u32 frames);

// Compressible bytes (a pattern with noise) and incompressible ones, from a seed
std::vector<u8> syntheticBytes(size_t size, u32 seed, bool compressible);

}  // namespace Host::Tools
