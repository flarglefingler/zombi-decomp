#pragma once

#include <optional>
#include <span>

#include "DataPack/SoundCodecs.h"
#include "Gear/Types.h"

// Where the PCM of a .son lies (docs/formats/sound.md, Waves): the 0x20-byte resource header, then a RIFF/WAVE file
// with "LySE", "fmt " (PCM, or EXTENSIBLE with a PCM subtype) and "data" chunks. The pack stores the bytes before the
// payload and after it raw, and the payload through a sound codec (data-optimiser.md 5.3).
// Ours.

namespace Host::DataPack {

struct WaveLayout {
    PcmFormat format;
    size_t pcmOffset = 0;  // in the .son file
    size_t pcmSize = 0;
};

// nullopt unless the file is a resource-wrapped RIFF/WAVE of 16-bit PCM whose payload is whole sample frames.
std::optional<WaveLayout> parseWaveLayout(std::span<const u8> file);

}  // namespace Host::DataPack
