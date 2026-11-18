#include "item_spans_check.h"

#include <cmath>
#include <cstdio>
#include <map>
#include <memory>

#include "Actions/Action.h"
#include "EdgeAnimation/AnimationTrackList.h"
#include "Resource/ResourceContainer.h"

namespace Host::Tools {

int itemSpansCheck(const LyN::BigFile::Library& lib) {
    std::map<u32, std::unique_ptr<LyN::EdgeAnimation::AnimationTrackList>> trackLists;
    auto trackList = [&](u32 key) -> const LyN::EdgeAnimation::AnimationTrackList* {
        if (!key) return nullptr;
        auto it = trackLists.find(key);
        if (it == trackLists.end()) {
            std::unique_ptr<LyN::EdgeAnimation::AnimationTrackList> list;
            try {
                if (auto bytes = lib.read(key))
                    list = std::make_unique<LyN::EdgeAnimation::AnimationTrackList>(
                        LyN::EdgeAnimation::AnimationTrackList::load(LyN::Resource::Resource(std::move(*bytes))));
            } catch (const std::exception&) {}
            it = trackLists.emplace(key, std::move(list)).first;
        }
        return it->second.get();
    };

    size_t items = 0, withByte = 0, sub = 0, failures = 0;
    for (const auto& archive : lib.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (entry.name.size() < 4 || entry.name.compare(entry.name.size() - 4, 4, ".act") != 0) continue;
            auto bytes = lib.read(entry.key);
            if (!bytes) continue;
            LyN::Actions::Action action;
            try {
                action = LyN::Actions::Action::load(LyN::Resource::Resource(std::move(*bytes)));
            } catch (const std::exception&) {
                continue;
            }

            for (size_t i = 0; i < action.items.size(); i++) {
                LyN::Actions::Item& item = action.items[i];
                items++;
                item.trl = trackList(item.trlKey);
                if (item.byte10 != 0xFF) withByte++;
                const LyN::Actions::Item::Range span = item.range();
                const f32 whole = item.trl ? item.trl->duration() : 0.0f;
                if (span.start == 0.0f && span.end == whole) continue;
                sub++;
                std::printf("item %s #%zu byte %u: span %.4f .. %.4f of %.4f s\n", entry.name.c_str(), i, item.byte10,
                            double(span.start), double(span.end), double(whole));

                // the span is the named signal's time and length
                bool found = false;
                for (const LyN::EdgeAnimation::SignalList& list : item.trl->signalLists()) {
                    if (list.id != LyN::Actions::kSpanSignalList || item.byte10 >= list.signals.size()) continue;
                    const LyN::EdgeAnimation::Signal& s = list.signals[item.byte10];
                    found = span.start == s.time && span.end == s.time + s.length;
                }

                if (!found) {
                    std::printf("FAIL  that span is not the signal's\n");
                    failures++;
                }
            }
        }
    }

    std::printf("%zu items, %zu with a byte +0x10 other than 0xFF, %zu playing a sub-span\n", items, withByte, sub);
    std::printf(
        "%s  exactly one item plays a part of its track list, Interaction_SmashDoor (BackPack_Search_End names a\n"
        "      signal of list 60000 that covers all of its)\n",
        sub == 1 ? "ok  " : "FAIL");

    return (failures || sub != 1) ? 1 : 0;
}

}  // namespace Host::Tools
