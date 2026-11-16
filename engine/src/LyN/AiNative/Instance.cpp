#include "AiNative/Instance.h"

#include "Gear/Logging/Log.h"
#include "Objects/Object.h"

namespace LyN::AiNative {

namespace {
std::vector<u8> readFile(const LyN::BigFile::Library& library, u32 key) {
    auto bytes = library.read(key);
    if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", key));
    return std::move(*bytes);
}
}  // namespace

Component readComponent(const LyN::BigFile::Library& library, u32 aiKey) {
    const LyN::Resource::Resource resource(readFile(library, aiKey));
    resource.expectTag("AI");
    LyN::Resource::Reader r(resource.data());

    // The modifier header (0x6ECC80, like the .dyn's): magic, version (3: two more bytes),
    // flags, type, id, prefab key
    if (r.readU32() != 0xC0DEC0DEu) throw Gear::LoadError(".ai: no modifier header");
    if (r.readU16() == 3) r.skip(2);
    Component c;
    c.headerFlags = r.readU32();
    r.skip(2 + 2 + 4);
    r.skip(4);
    c.className = r.readString();
    for (const LyN::Resource::Ref& ref : resource.refs())
        if (ref.role == 0) c.reflxKey = ref.key;
    if (!c.reflxKey) throw Gear::LoadError(Gear::format(".ai %08X: no .reflx", aiKey));

    return c;
}

std::optional<Component> findComponent(const LyN::BigFile::Library& library, u32 objectKey,
                                       std::string_view className) {
    const LyN::Objects::Object o = LyN::Objects::parse(LyN::Resource::Resource(readFile(library, objectKey)));
    for (const LyN::Resource::Ref* ref : o.components(LyN::Objects::kComponentAi)) {
        Component c = readComponent(library, ref->key);
        if (className.empty() || c.className == className) return c;
    }

    return std::nullopt;
}

}  // namespace LyN::AiNative
