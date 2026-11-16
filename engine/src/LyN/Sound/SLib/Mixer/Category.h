#pragma once

#include <vector>

#include "Resource/ResourceContainer.h"

// SLib category tree (Categories.sca, loaded by SND_Category from default.cfg). The playing
// limit and steal path are 0x5CB200 / 0x5C90D0; each leaf also counts against its parents.
namespace LyN::Sound {

struct Category {
    u32 id = 0;
    u32 parent = 0;
    u32 maximum = 0;
    bool perOwner = false;   // category +8 bit 0 at 0x5CB200
    bool stealEqual = false; // category +0x14 at 0x5C90D0
};

std::vector<Category> parseCategories(const LyN::Resource::Resource& resource);

}  // namespace LyN::Sound
