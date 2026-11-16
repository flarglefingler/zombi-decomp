#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Abi/AiModel.h"
#include "BigFile/Archive.h"

namespace LyN::AiNative {
class ClassRegistrator;
}

// The FIR modifier's text localizer (its +0x20, 0x710380 / 0x7103D0): what FIRe's Localizer.getText
// gets (fire::Manager::setLocalizeHandler). With the gamecode's FireLocalizer made on its AI
// modifier (+0x18), that instance's localizer answers (0x708280: its vt+0x3C, then vt+4, Abi/FIRe.h);
// else the exe looks the id's hash up in its own text lists (0x7101B0's other branch: [I] not
// mirrored, no text) and logs "%s NOT FOUND".
namespace LyN::FIRe {

class Localizer {
public:
    Localizer();
    ~Localizer();

    // 0x710380 -> 0x61DEC0 (at the FIR modifier's init, 0x71B250, its type 1): the class
    // "<AI_LibrariesList's first>::FireLocalizer" (0x61E310) made on an AI modifier (0x708130,
    // 0x7081F0) with its class's defaults. [I] The engine makes the FIRe manager by name at the
    // session's start (T35); this follows the gamecode's start. Logs and keeps none on failure.
    void create(const LyN::AiNative::ClassRegistrator& classes, const LyN::BigFile::Library& library);

    // 0x7103D0's lookup: the text of the reference (the first argument), none without one
    std::optional<std::string> localize(const std::vector<std::string>& args) const;

private:
    std::unique_ptr<ai::Model> model_;
};

}  // namespace LyN::FIRe
