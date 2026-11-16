#pragma once

#include <string>

#include "BigFile/Archive.h"

// default.cfg's AI keys (0x460C90 reads a key): AI_LibrariesList's first library (up to ';', "rabbids"),
// whose classes the exe names "<library>::Universe" (0x61E020) and "<library>::FireLocalizer"
// (0x61E310), and AI_UniverseData, the universe's values. default.cfg is read by name (it isn't
// referenced by key: Sound/SLib/System/SLibSystem.cpp does the same).
namespace LyN::AiNative {

struct Config {
    std::string library;
    u32 universe = 0;
};

// Throws core::LoadError without default.cfg.
Config configRead(const LyN::BigFile::Library& library);

}  // namespace LyN::AiNative
