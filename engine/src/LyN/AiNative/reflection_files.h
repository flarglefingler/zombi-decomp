#pragma once

#include <memory>
#include <string_view>

#include "Abi/Reflection.h"
#include "BigFile/Archive.h"

// The files an AI modifier's values come from: the instance's .reflx and its class's defaults,
// the .rflxi named after the class (rabbids::PlayableActor -> rabbids_PlayableActor.rflxi; [I]:
// how the engine finds a class's defaults isn't traced). The engine loads them and hands their
// data sections and reference tables to the gamecode's reader (Abi/Reflection.h, src/Rabbids/Reflection).
namespace LyN::AiNative {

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
    std::unique_ptr<File> instance_, defaults_;
};

}  // namespace LyN::AiNative
