#pragma once

#include <filesystem>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

#include "Gear/Core/Types.h"

// Waves (.son, tag SON, version 0; SLib type 10): the 0x20-byte resource header followed by a
// complete RIFF/WAVE file of little-endian PCM16. Chunks: "LySE" (export settings, no reader
// found), "fmt " (PCM or EXTENSIBLE with a PCM subtype and channel mask 0), "fact" (sample
// count, then "LyN " and a u32), optional "cue " (standard cue points) and "data".
// 32 kHz mono or stereo, a few multichannel music stems. Format notes: docs/formats/sound.md.
namespace LyN::Sound {

struct CuePoint {
    u32 id = 0;
    u32 position = 0;      // dwPosition: in samples at the file's rate
    u32 sampleOffset = 0;  // dwSampleOffset: the same point at 48 kHz (authoring rate)
};

struct WaveFormat {
    u16 formatTag = 0;     // 1 PCM, 0xFFFE EXTENSIBLE
    u16 channels = 0;
    u32 sampleRate = 0;
    u16 bitsPerSample = 0;
    u16 blockAlign = 0;
    u32 channelMask = 0;   // EXTENSIBLE only; 0 on every file (stems, not surround)
    u32 frameCount = 0;    // "fact": frames (samples per channel)
    u32 lyseValue = 0;     // "LySE" third u32 (0x7F on VO, 0x3F on most music; meaning unknown)
    u32 dataOffset = 0;    // byte offset of the PCM from the start of the file (header included)
    u32 dataSize = 0;      // bytes of PCM
    std::vector<CuePoint> cues;

    u32 frames() const { return blockAlign ? dataSize / blockAlign : 0; }
    bool playable() const { return (formatTag == 1 || formatTag == 0xFFFE) && bitsPerSample == 16 && channels > 0; }
};

// Parses the header of a .son. `file` may stop right after the data chunk's size field (as
// in SoundHeaders.bin); the PCM itself isn't needed. nullopt if it isn't a SON/RIFF file.
std::optional<WaveFormat> parseWaveHeader(std::span<const u8> file);

// Data/SoundHeaders.bin (loader 0x5D15F0): every .son's header, so a voice can be set up
// without touching the archive that holds the wave (SndStream archives are only streamed).
//   u32 count; count x { u32 key; u32 size; u8 header[size] }
// `header` is the file up to and including the data chunk's size field; file size is always
// header size + data size.
class SoundHeaders {
public:
    bool load(const std::filesystem::path& path);  // false if missing or malformed
    const WaveFormat* find(u32 key) const;
    size_t size() const { return formats_.size(); }

private:
    std::unordered_map<u32, WaveFormat> formats_;
};

}  // namespace LyN::Sound
