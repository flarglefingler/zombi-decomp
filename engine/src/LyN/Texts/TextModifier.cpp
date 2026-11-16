#include "Texts/TextModifier.h"

#include <algorithm>

#include "Resource/ResourceContainer.h"

namespace LyN::Texts {

std::unique_ptr<Modifier> Modifier::load(const LyN::BigFile::Library& library, u32 txtKey, u32 objectKey) {
    auto bytes = library.read(txtKey);
    if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", txtKey));
    const LyN::Resource::Resource r(std::move(*bytes));
    r.expectTag("TXT");
    std::vector<LyN::Resource::Ref> refs;
    for (const LyN::Resource::Ref& ref : r.refs())
        if (ref.flags == 0x10000001u) refs.push_back(ref);
    std::stable_sort(refs.begin(), refs.end(),
                     [](const LyN::Resource::Ref& a, const LyN::Resource::Ref& b) { return a.role < b.role; });
    std::vector<u32> files;
    for (const LyN::Resource::Ref& ref : refs) files.push_back(ref.key);

    return std::make_unique<Modifier>(std::move(files), txtKey, objectKey);
}

}  // namespace LyN::Texts
