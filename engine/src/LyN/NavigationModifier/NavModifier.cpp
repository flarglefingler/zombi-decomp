#include "NavigationModifier/NavModifier.h"

#include "BigFile/Archive.h"
#include "Gear/Logging/Log.h"
#include "Navigation/EditorImplementation.h"
#include "Objects/Object.h"
#include "World/World.h"

namespace LyN::NavigationModifier {

std::unique_ptr<Modifier> Modifier::load(const LyN::BigFile::Library& library, u32 key,
                                         LyN::Navigation::EditorImplementation& editor) {
    auto bytes = library.read(key);
    if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", key));
    const LyN::Resource::Resource resource(std::move(*bytes));
    std::unique_ptr<Modifier> m(new Modifier(key, parse(resource), editor));
    if (m->file_.owner) {
        auto ownerBytes = library.read(m->file_.owner);
        if (!ownerBytes) throw Gear::LoadError(Gear::format(".nav owner %08X is absent", m->file_.owner));
        m->ownerTransform_ = LyN::Objects::parse(LyN::Resource::Resource(std::move(*ownerBytes))).transform.matrix();
    }

    if (m->file_.available) {
        // the Pilot blob through EditorInterface vt+0xC (after 0xBAC6F0)
        LyN::Resource::Reader r(resource.data());
        r.skip(m->file_.blobOffset);
        if (!editor.loadBlob(r, &m->ids_))
            Gear::logCoded("Pilot", Gear::Severity::Warning, 9015,
                           "navigation modifier $k%08X (%s): its Pilot blob stopped at a mesh refused", key,
                           library.nameOf(key).c_str());
    }

    return m;
}

std::vector<std::unique_ptr<Modifier>> Modifier::loadWorld(const LyN::BigFile::Library& library, u32 worldKey,
                                                           LyN::Navigation::EditorImplementation& editor,
                                                           bool deferAttach) {
    std::vector<std::unique_ptr<Modifier>> out;
    try {
        auto bytes = library.read(worldKey);
        if (!bytes) throw Gear::LoadError("not in the archives");
        const LyN::World::World world = LyN::World::parse(worldKey, LyN::Resource::Resource(std::move(*bytes)));
        for (const LyN::Resource::Ref& ref : world.refs) {
            auto mdf = library.read(ref.key);
            if (!mdf) continue;
            const LyN::Resource::Resource list(std::move(*mdf));
            if (list.tag() != "MDF_") continue;
            for (const LyN::Resource::Ref& m : list.refs()) {
                if ((m.role & 0xFFFF) != kClass) continue;
                try {
                    out.push_back(load(library, m.key, editor));
                } catch (const std::exception& e) {
                    Gear::logCoded("Pilot", Gear::Severity::Warning, 9016, "navigation modifier $k%08X (%s): %s", m.key,
                                   library.nameOf(m.key).c_str(), e.what());
                }
            }
        }
    } catch (const std::exception& e) {
        Gear::logCoded("Pilot", Gear::Severity::Warning, 9017, "world $k%08X (%s): %s", worldKey,
                       library.nameOf(worldKey).c_str(), e.what());
    }

    for (auto& m : out) m->afterLoading();
    if (!deferAttach)
        for (auto& m : out) m->attach();
    return out;
}

void Modifier::afterLoading() {
    // 0x769160 → 0x76A380
    loaded_ = true;
    if (file_.owner) editor_.place(ids_, ownerTransform_);  // 0x833CC0: the owner's matrix
    if (!file_.master) editor_.destroyStatic(ids_);
}

void Modifier::attach() {
    if (attached_) return;
    attached_ = true;

    // 0x7691C0: from version 16 the navlinks (0x76A570)
    if (file_.version > 15)
        for (navigation::LinkDescriptor d : file_.navlinks) {
            if (file_.owner) {
                const Gear::Vec3 origin = ownerTransform_.transformPoint({});
                for (auto& e : d.extremities) {
                    e.position = ownerTransform_.transformPoint(e.position);
                    e.position2 = ownerTransform_.transformPoint(e.position2);
                    e.normal = ownerTransform_.transformPoint(e.normal) - origin;
                }
            }

            editor_.navLinkAdd(d);
        }
    std::vector<u64> dropped;
    for (auto it = ids_.begin(); it != ids_.end();) {
        if (editor_.isValid(*it)) {
            ++it;
        } else {
            dropped.push_back(*it);
            it = ids_.erase(it);
        }
    }

    if (!dropped.empty()) editor_.release(dropped);
}

void Modifier::unload() {
    if (!ids_.empty()) editor_.release(ids_);
    ids_.clear();
}

}  // namespace LyN::NavigationModifier
