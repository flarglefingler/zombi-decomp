#include "Actions/ActionKit.h"

#include "Gear/Logging/Log.h"

namespace LyN::Actions {

u32 Kit::trackListKey(const LyN::EdgeAnimation::Animation* animation) const {
    for (const auto& [key, t] : trackLists_)
        if (t && t->hasAnimation() && &t->animation() == animation) return key;
    return 0;
}

std::shared_ptr<const Kit> Kit::load(const LyN::BigFile::Library& library, u32 ackKey) {
    auto read = [&](u32 key) {
        auto bytes = library.read(key);
        if (!bytes) throw Gear::LoadError(Gear::format("%08X: not in the archives", key));
        return LyN::Resource::Resource(std::move(*bytes));
    };

    const LyN::Resource::Resource ack = read(ackKey);
    ack.expectTag("ACK");

    // version >= 4: u32 numActions; the actions are the first numActions entries of the reference
    // table, each loaded (0x807460) into the slot its role names. (Version 0 kits, a table of 0x200
    // entries in the data, don't occur.)
    if (ack.version() < 4) throw Gear::LoadError(Gear::format("ACK version %u isn't read", ack.version()));
    LyN::Resource::Reader r(ack.data());
    const u32 numActions = r.readU32();
    auto kit = std::make_shared<Kit>();

    auto trackList = [&](u32 key) -> const LyN::EdgeAnimation::AnimationTrackList* {
        if (!key) return nullptr;
        auto it = kit->trackLists_.find(key);
        if (it == kit->trackLists_.end()) {
            std::unique_ptr<LyN::EdgeAnimation::AnimationTrackList> t;
            try {
                t = std::make_unique<LyN::EdgeAnimation::AnimationTrackList>(
                    LyN::EdgeAnimation::AnimationTrackList::load(read(key)));
            } catch (const std::exception& e) {
                Gear::logCoded("ACT", Gear::Severity::Warning, 9001, "action kit %s: %s", library.nameOf(key).c_str(),
                               e.what());
            }
            it = kit->trackLists_.emplace(key, std::move(t)).first;
        }
        return it->second.get();
    };
    for (u32 i = 0; i < numActions && i < ack.refs().size(); i++) {
        const LyN::Resource::Ref& ref = ack.refs()[i];
        if (ref.role >= kActionSlots) continue;
        std::unique_ptr<Action> a;
        try {
            a = std::make_unique<Action>(Action::load(read(ref.key)));
        } catch (const std::exception& e) {
            Gear::logCoded("ACT", Gear::Severity::Warning, 9002, "action %s: %s", library.nameOf(ref.key).c_str(),
                           e.what());
            continue;
        }

        for (Item& it : a->items) {
            it.trl = trackList(it.trlKey);
            if (it.tree)
                for (TreeData::Node& n : it.tree->nodes)
                    if (n.type == 4) n.trl = trackList(n.trlKey);
        }

        kit->actions_[ref.role] = std::move(a);
    }

    return kit;
}

}  // namespace LyN::Actions
