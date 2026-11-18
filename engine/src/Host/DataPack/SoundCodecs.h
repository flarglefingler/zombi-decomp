#pragma once

#include <span>
#include <vector>

#include "Gear/Types.h"

// The sound payload codecs of the data pack (data-optimiser.md 5.3). Both take and give interleaved little-endian
// 16-bit PCM, as a .son's `data` chunk holds it.
//   FLAC    lossless (libFLAC, level 8), with a seek table of one point per second, so a byte range of the PCM
//           decodes from the nearest seek point (flacDecodeRange: what a ranged read of a streamed wave needs).
//   Vorbis  lossy, the optional evaluation flag (libvorbis in an Ogg stream); never the default.
// Ours.

namespace Host::DataPack {

struct PcmFormat {
    u32 channels = 0;
    u32 sampleRate = 0;
};

std::vector<u8> flacEncode(std::span<const u8> pcm, const PcmFormat& format);  // throws Gear::LoadError

// `pcmSize` is the original payload size; the output is exactly that many bytes. Throws Gear::LoadError.
std::vector<u8> flacDecode(std::span<const u8> stream, size_t pcmSize);

// `size` bytes of the PCM from byte `offset` (both inside the payload). Throws Gear::LoadError.
std::vector<u8> flacDecodeRange(std::span<const u8> stream, size_t pcmSize, size_t offset, size_t size);

// `quality` is Vorbis's VBR quality, -0.1 to 1.0. Throws Gear::LoadError.
std::vector<u8> vorbisEncode(std::span<const u8> pcm, const PcmFormat& format, float quality);

// Decodes to exactly `pcmSize` bytes (cut or padded with silence). Throws Gear::LoadError.
std::vector<u8> vorbisDecode(std::span<const u8> stream, size_t pcmSize);

}  // namespace Host::DataPack
