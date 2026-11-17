#pragma once

#include <memory>
#include <vector>

#include "BigFile/Archive.h"
#include "Objects/ObjectModifier.h"

// The text modifier (component class 8, .txt, tag TXT): the text files (.txd) an object owns, in
// order (the rank TeXTs::DialogSDK's vt+0x20 takes, 0x6E2680: the modifier's +0x2C list, count +0x30).
// InteractiveText.obj (in the kit world _kit_fixe) owns Interaction Prompt.txd, whose entries the
// interactive templates' prompts name (rabbids::StringStruct).
namespace LyN::Texts {

constexpr u32 kComponent = 8;

class Modifier final : public LyN::Objects::Modifier {
public:
    Modifier(std::vector<u32> files, u32 fileKey, u32 objectKey)
        : LyN::Objects::Modifier(kComponent, fileKey, objectKey), files_(std::move(files)) {}

    // Reads the .txt: after the modifier header, its text files are its references with flag
    // 0x10000001, in the order of their place in the data [I: the loader isn't traced]. Throws
    // core::LoadError.
    static std::unique_ptr<Modifier> load(const LyN::BigFile::Library& library, u32 txtKey, u32 objectKey);

    std::unique_ptr<LyN::Objects::Modifier> copy() const override { return std::make_unique<Modifier>(*this); }
    const std::vector<u32>& files() const { return files_; }

private:
    std::vector<u32> files_;
};

}  // namespace LyN::Texts
