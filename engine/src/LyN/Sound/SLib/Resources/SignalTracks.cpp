#include "Sound/SLib/Resources/SignalTracks.h"

namespace LyN::Sound {

void SignalTracks::add(Owner owner, u32 trackMask, u32 id) {
    // 0x5D3130
    if (!owners_.insert(owner).second) return;
    for (u32 track = 0; track < kTrackCount; ++track) {
        if (!(trackMask & (1u << track))) continue;
        auto [entry, created] = tracks_[track].try_emplace(id, 1);
        if (!created) ++entry->second;
    }
}

void SignalTracks::remove(Owner owner, u32 trackMask, u32 id) {
    // 0x5D32D0
    if (owners_.erase(owner) == 0) return;
    for (u32 track = 0; track < kTrackCount; ++track) {
        if (!(trackMask & (1u << track))) continue;
        const auto entry = tracks_[track].find(id);
        if (entry == tracks_[track].end()) continue;
        if (--entry->second < 1) tracks_[track].erase(entry);
    }
}

bool SignalTracks::test(u32 trackMask, u32 id) const {
    // 0x5D35F0
    for (u32 track = 0; track < kTrackCount; ++track) {
        if (!(trackMask & (1u << track))) continue;
        if (id != 0 ? tracks_[track].count(id) != 0 : !tracks_[track].empty()) return true;
    }

    return false;
}

void SignalTracks::clear() {
    tracks_ = {};
    owners_.clear();
}

}  // namespace LyN::Sound
