#include "ai/instance.h"

#include "core/log.h"
#include "obj/object.h"

namespace ai {

namespace {
std::vector<u8> readFile(const big::Library& library, u32 key) {
    auto bytes = library.read(key);
    if (!bytes) throw core::LoadError(core::format("%08X: not in the archives", key));
    return std::move(*bytes);
}
}  // namespace

Component readComponent(const big::Library& library, u32 aiKey) {
    const res::Resource resource(readFile(library, aiKey));
    resource.expectTag("AI");
    res::Reader r(resource.data());
    // The modifier header (0x6ECC80, like the .dyn's): magic, version (3: two more bytes),
    // flags, type, id, prefab key
    if (r.readU32() != 0xC0DEC0DEu) throw core::LoadError(".ai: no modifier header");
    if (r.readU16() == 3) r.skip(2);
    r.skip(4 + 2 + 2 + 4);
    r.skip(4);
    Component c;
    c.className = r.readString();
    for (const res::Ref& ref : resource.refs())
        if (ref.role == 0) c.reflxKey = ref.key;
    if (!c.reflxKey) throw core::LoadError(core::format(".ai %08X: no .reflx", aiKey));
    return c;
}

std::optional<Component> findComponent(const big::Library& library, u32 objectKey, std::string_view className) {
    const obj::Object o = obj::parse(res::Resource(readFile(library, objectKey)));
    for (const res::Ref* ref : o.components(obj::kComponentAi)) {
        Component c = readComponent(library, ref->key);
        if (className.empty() || c.className == className) return c;
    }
    return std::nullopt;
}

std::unique_ptr<Reflected> loadInstance(const big::Library& library, u32 objectKey, std::string_view className) {
    const std::optional<Component> c = findComponent(library, objectKey, className);
    if (!c)
        throw core::LoadError(core::format("%s: no %s gamecode instance", library.nameOf(objectKey).c_str(),
                                           className.empty() ? "" : std::string(className).c_str()));
    return std::make_unique<Reflected>(library, c->reflxKey, c->className);
}

}  // namespace ai
