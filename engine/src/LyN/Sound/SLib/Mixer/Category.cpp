#include "Sound/SLib/Mixer/Category.h"

#include <functional>

namespace LyN::Sound {

std::vector<Category> parseCategories(const LyN::Resource::Resource& resource) {
    resource.expectTag("SCA_");
    LyN::Resource::Reader r(resource.data());
    if (r.readU32() != 5) throw Gear::LoadError("category file version is not 5");
    const u32 roots = r.readU32();
    std::vector<Category> categories;
    std::function<void(u32, u32)> readNode = [&](u32 parent, u32 depth) {
        if (depth > 16 || categories.size() >= 256) throw Gear::LoadError("category tree exceeds limits");
        if (r.readU16() != 1) throw Gear::LoadError("category node version is not 1");
        r.readFixedString(64); // editor name, the key below is the run-time identity
        r.readU32();           // colour
        Category c;
        c.id = r.readU32();
        c.parent = parent;
        c.maximum = r.readU32();
        r.readU32();           // unused field
        c.perOwner = (r.readU32() & 1) != 0;
        r.readU32();           // unused field
        r.readU32();           // enabled in all shipped nodes
        c.stealEqual = r.readU32() != 0;
        const u32 children = r.readU32();
        categories.push_back(c);
        for (u32 i = 0; i < children; i++) readNode(c.id, depth + 1);
    };

    for (u32 i = 0; i < roots; i++) readNode(0, 0);
    if (r.remaining()) throw Gear::LoadError("category file has trailing data");
    return categories;
}

}  // namespace LyN::Sound
