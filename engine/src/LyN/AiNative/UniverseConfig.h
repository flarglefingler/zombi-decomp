#pragma once

#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>

#include "Abi/Reflection.h"
#include "AiNative/AiNativeModifier.h"
#include "BigFile/Archive.h"
#include "Gear/Types.h"
#include "K3D/Curve.h"

// UniverseConfig (header): the AI universe, default.cfg's AI keys, the .crv curve handles and the .reflx files.
//   Config           default.cfg's AI keys (the first library's name, the AI_UniverseData key), read by configRead
//   Curves           the .crv curves the gamecode's reflection data and the SCR scripts name, each loaded once
//   ReflectionFiles  the files an AI modifier's values come from: the instance's .reflx and its class's .rflxi defaults
//   Universe         the one AI modifier of the whole session, on no object (the class "<library>::Universe")
// Was: universe.h (Universe), config.h (Config), curves.h (Curves), reflection_files.h (ReflectionFiles).
// Docs: docs/gameplay/flow/campaign.md 1, docs/formats/reflection.md.
// Universe comes last in the header: it names the world's objects, which are only forward declared.

namespace LyN::AiNative {

// default.cfg's AI keys (0x460C90 reads a key): AI_LibrariesList's first library (up to ';', "rabbids"),
// whose classes the exe names "<library>::Universe" (0x61E020) and "<library>::FireLocalizer"
// (0x61E310), and AI_UniverseData, the universe's values. default.cfg is read by name (it isn't
// referenced by key: Sound/SLib/System/SLibSystem.cpp does the same).
struct Config {
    std::string library;
    u32 universe = 0;
};

// Throws core::LoadError without default.cfg.
Config configRead(const LyN::BigFile::Library& library);

// The .crv curves the gamecode's reflection data and the SCR scripts name, each loaded once (the
// world's, wor::Objects::curves): for ai::EngineInterface::curveGet (a stand-in for the engine
// resolving a .reflx's curve fields when it applies it), which the gamecode evaluates with
// MTH_FloatCurve (Math/Float.h), and for the SCR's curve natives (Math/MathNatives.h).
class Curves {
public:
    explicit Curves(const LyN::BigFile::Library& library) : library_(library) {}

    // Null for key 0 or a curve that can't be read (logged once).
    const LyN::K3D::Curve* get(u32 key);
    LyN::K3D::Curve* getMutable(u32 key) { return const_cast<LyN::K3D::Curve*>(get(key)); }

private:
    const LyN::BigFile::Library& library_;
    std::unordered_map<u32, std::unique_ptr<LyN::K3D::Curve>> cache_;
};

// The files an AI modifier's values come from: the instance's .reflx and its class's defaults,
// the .rflxi named after the class (rabbids::PlayableActor -> rabbids_PlayableActor.rflxi; [I]:
// how the engine finds a class's defaults isn't traced). The engine loads them and hands their
// data sections and reference tables to the gamecode's reader (Abi/Reflection.h, src/Rabbids/Reflection).
class ReflectionFiles {
public:
    // className: the instance's class ("rabbids::PlayableActor"). Throws core::LoadError if the
    // instance can't be read; a missing defaults file only logs.
    ReflectionFiles(const LyN::BigFile::Library& library, u32 reflxKey, std::string_view className);

    // A class's defaults alone as the instance's values: an instance made by its class's name, with
    // no .ai (the FIRe localizer's, 0x7081F0). Throws core::LoadError without the class's .rflxi.
    ReflectionFiles(const LyN::BigFile::Library& library, std::string_view className);
    ~ReflectionFiles();

    const reflx::Resource& instance() const;
    const reflx::Resource* defaults() const;  // null when the class has none

private:
    struct File;
    std::unique_ptr<File> instance_;
    std::unique_ptr<File> defaults_;
};

}  // namespace LyN::AiNative

namespace LyN::World {
class Objects;
}

// The AI universe: the one AI modifier of the whole session, on no object (the exe's ai::Manager
// +0x24, 0x61E020 at the boot's config processing, 0x6005A0): the class "<AI_LibrariesList>::
// Universe" ("rabbids::Universe") with default.cfg's AI_UniverseData (rabbids_Universe.ai,
// 0x5AD000C9) as its values ("Universe script model is invalid." without one, 0x45B830). Its load
// (0x61E650) makes the instance through the class registrator, then the modifier's vt+0x1C (the
// instance's vt+0x10) and vt+0xCC ([I] its vt+0x14, the gamecode's init); the world's frame applies
// it first in the object pass (0x601010 -> 0x61DDA0, wor::Objects::setUniverse).
// docs/gameplay/flow/campaign.md 1.
namespace LyN::AiNative {

// What Universe's constructor throws when the universe's model is not there or is the wrong class: the exe's "Universe
// script model is invalid." (0x45BBD5, the config processing 0x6005A0's result). A Gear::LoadError for every caller that
// catches that; the windowed boot shows it as the exe's Startup error box (Host/App/StartupError.h).
class UniverseInvalid : public Gear::LoadError {
public:
    using Gear::LoadError::LoadError;
};

class Universe {
public:
    // default.cfg read by name (it isn't referenced by key: Sound/SLib/System/SLibSystem.cpp does the same). Throws
    // UniverseInvalid without default.cfg's AI keys or the .ai, and core::LoadError without the gamecode's class.
    Universe(const LyN::BigFile::Library& library, const LyN::World::Objects& world);

    Modifier& modifier() { return *modifier_; }

    // vt+0x1C then vt+0xCC (0x61E650)
    void init();

private:
    std::unique_ptr<Modifier> modifier_;
};

}  // namespace LyN::AiNative
