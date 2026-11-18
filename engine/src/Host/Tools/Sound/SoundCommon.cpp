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

namespace Host::Tools {

void writeWav(const std::string& path, const std::vector<i16>& pcm, u32 channels, u32 rate) {
    std::ofstream f(path, std::ios::binary);
    auto u32le = [&](u32 v) { f.write(reinterpret_cast<const char*>(&v), 4); };
    auto u16le = [&](u16 v) { f.write(reinterpret_cast<const char*>(&v), 2); };
    const u32 bytes = u32(pcm.size() * 2);

    f.write("RIFF", 4);
    u32le(36 + bytes);
    f.write("WAVEfmt ", 8);
    u32le(16);
    u16le(1);
    u16le(u16(channels));
    u32le(rate);
    u32le(rate * channels * 2);
    u16le(u16(channels * 2));
    u16le(16);
    f.write("data", 4);
    u32le(bytes);
    f.write(reinterpret_cast<const char*>(pcm.data()), bytes);
}

u32 findByName(const LyN::BigFile::Library& lib, std::string name, const std::string& ext) {
    auto lower = [](std::string s) {
        for (char& c : s) c = char(std::tolower(u8(c)));
        return s;
    };

    name = lower(name);
    for (const auto& a : lib.archives()) {
        for (const LyN::BigFile::Entry& e : a->entries()) {
            const std::string n = lower(e.name);
            if (n == name || n == name + ext) return e.key;
        }
    }

    return 0;
}

std::vector<Gear::Vec3> parsePath(const std::string& s) {
    std::vector<Gear::Vec3> out;
    std::stringstream in(s);
    std::string item;
    while (std::getline(in, item, ';')) {
        Gear::Vec3 v;
        if (std::sscanf(item.c_str(), "%f,%f,%f", &v.x, &v.y, &v.z) == 3) out.push_back(v);
    }

    return out;
}

// "Material=Carpet", "4=30", "MC_State=1" -> (variable id, value)
bool parseSwitch(const LyN::Sound::SwitchVariables& vars, const std::string& arg, u32& var, u32& value) {
    const size_t eq = arg.find('=');
    if (eq == std::string::npos) return false;
    const std::string a = arg.substr(0, eq), b = arg.substr(eq + 1);
    char* end = nullptr;
    const LyN::Sound::SwitchVariables::Variable* v = nullptr;
    const unsigned long n = std::strtoul(a.c_str(), &end, 0);

    if (end && *end == 0) {
        v = vars.find(u32(n));
    } else {
        for (const auto& x : vars.variables) {
            if (x.name == a) v = &x;
        }
    }

    if (!v) return false;
    var = v->id;
    const unsigned long m = std::strtoul(b.c_str(), &end, 0);
    if (end && *end == 0) {
        value = u32(m);
        return true;
    }

    for (size_t i = 0; i < v->valueNames.size(); i++) {
        if (v->valueNames[i] == b) {
            value = v->values[i];
            return true;
        }
    }

    return false;
}

bool parsePair(const std::string& arg, u32& a, f32& b) {
    const size_t eq = arg.find('=');
    if (eq == std::string::npos) return false;
    a = u32(std::strtoul(arg.substr(0, eq).c_str(), nullptr, 0));
    b = std::strtof(arg.substr(eq + 1).c_str(), nullptr);

    return true;
}

}  // namespace Host::Tools
