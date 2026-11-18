// What the sound tool's commands share: the WAV writer, the lookup of a resource by name, and the parsers of the
// command-line arguments (a path of points, "variable=value" pairs). The commands themselves are in Sound.cpp and the
// files next to it; their declarations are in SoundCommon.h. Specified in docs/formats/sound.md (verification tools).
// Was: sound.cpp (the helpers at the top of the old whole source).

#include "Tools/Sound/SoundCommon.h"

#include <algorithm>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>
#include "Gear/Logging/Fatal.h"
#include "Gear/Logging/Log.h"
#include "K3D/Scene.h"
#include "Sound/SLib/Resources/ChainSource.h"
#include "Sound/SLib/Mixer/AuxBus.h"
#include "Sound/SnkKit.h"
#include "Sound/SLib/Resources/Set.h"
#include "Sound/SoundWorld.h"
#include "Sound/SLib/System/PropagationWorld.h"
#include "Tools/Sound/SoundMixerChecks.h"
#include "Tools/Sound/SoundVoiceChecks.h"
#include "Sound/SnlModifier.h"
#include "World/WorldGroup.h"
#include "Math/Trmatrix.h"
#include "Zones/Zone.h"
#include "Gear/Logging/DebugSwitches.h"

namespace {

// The WAV header's sizes. The RIFF size field counts everything after itself: the "WAVE" tag (4 bytes), the fmt chunk
// (8 bytes of header and 16 of body) and the data chunk's header (8 bytes), then the samples. That is 36 bytes
// besides the samples.
constexpr u32 kWavRiffBytesBesidesSamples = 36;
constexpr u32 kWavFormatChunkBodyBytes = 16;

// The fmt chunk: format tag 1 is plain PCM; the samples are 16 bits (2 bytes)
constexpr u16 kWavFormatPcm = 1;
constexpr u16 kWavBitsPerSample = 16;
constexpr u32 kWavBytesPerSample = 2;

}  // namespace

namespace Host::Tools {

void writeWav(const std::string& path, const std::vector<i16>& pcm, u32 channels, u32 rate) {
    std::ofstream file(path, std::ios::binary);
    auto writeU32 = [&](u32 value) { file.write(reinterpret_cast<const char*>(&value), 4); };
    auto writeU16 = [&](u16 value) { file.write(reinterpret_cast<const char*>(&value), 2); };
    const u32 bytes = u32(pcm.size() * kWavBytesPerSample);

    file.write("RIFF", 4);
    writeU32(kWavRiffBytesBesidesSamples + bytes);
    file.write("WAVEfmt ", 8);
    writeU32(kWavFormatChunkBodyBytes);
    writeU16(kWavFormatPcm);
    writeU16(u16(channels));
    writeU32(rate);
    writeU32(rate * channels * kWavBytesPerSample);
    writeU16(u16(channels * kWavBytesPerSample));
    writeU16(kWavBitsPerSample);
    file.write("data", 4);
    writeU32(bytes);
    file.write(reinterpret_cast<const char*>(pcm.data()), bytes);
}

u32 findByName(const LyN::BigFile::Library& library, std::string name, const std::string& extension) {
    auto lower = [](std::string text) {
        for (char& character : text) character = char(std::tolower(u8(character)));
        return text;
    };

    name = lower(name);
    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            const std::string entryName = lower(entry.name);
            if (entryName == name || entryName == name + extension) return entry.key;
        }
    }

    return 0;
}

std::vector<Gear::Vec3> parsePath(const std::string& path) {
    std::vector<Gear::Vec3> points;
    std::stringstream stream(path);
    std::string item;
    while (std::getline(stream, item, ';')) {
        Gear::Vec3 point;
        if (std::sscanf(item.c_str(), "%f,%f,%f", &point.x, &point.y, &point.z) == 3) points.push_back(point);
    }

    return points;
}

// "Material=Carpet", "4=30", "MC_State=1" -> (variable id, value)
bool parseSwitch(const LyN::Sound::SwitchVariables& variables, const std::string& argument, u32& variableId,
                 u32& value) {
    const size_t equals = argument.find('=');
    if (equals == std::string::npos) return false;
    const std::string variableText = argument.substr(0, equals);
    const std::string valueText = argument.substr(equals + 1);
    char* end = nullptr;
    const LyN::Sound::SwitchVariables::Variable* variable = nullptr;
    const unsigned long variableNumber = std::strtoul(variableText.c_str(), &end, 0);

    if (end && *end == 0) {
        variable = variables.find(u32(variableNumber));
    } else {
        for (const auto& candidate : variables.variables) {
            if (candidate.name == variableText) variable = &candidate;
        }
    }

    if (!variable) return false;
    variableId = variable->id;
    const unsigned long valueNumber = std::strtoul(valueText.c_str(), &end, 0);
    if (end && *end == 0) {
        value = u32(valueNumber);
        return true;
    }

    for (size_t i = 0; i < variable->valueNames.size(); i++) {
        if (variable->valueNames[i] == valueText) {
            value = variable->values[i];
            return true;
        }
    }

    return false;
}

bool parsePair(const std::string& argument, u32& index, f32& value) {
    const size_t equals = argument.find('=');
    if (equals == std::string::npos) return false;
    index = u32(std::strtoul(argument.substr(0, equals).c_str(), nullptr, 0));
    value = std::strtof(argument.substr(equals + 1).c_str(), nullptr);

    return true;
}

}  // namespace Host::Tools
