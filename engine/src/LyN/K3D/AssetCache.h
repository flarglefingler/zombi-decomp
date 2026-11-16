#pragma once

#include <memory>
#include <unordered_map>

#include "Gear/Core/Types.h"

namespace LyN::K3D {

// One of k3d::Assets' key -> parsed file maps. Each entry remembers the generation of its last use
// (Assets::beginGeneration: a level state's change), so the entries the new level state never asked
// for can be let go once nothing else holds them (`dropUnused`); a file parsed again makes the same
// object, so a dropped entry costs only that parse.
template <class T>
class AssetCache {
public:
    // The entry for `key` (a null pointer is a valid entry: a LOD set's plain mesh), or nullptr
    // when there is none. Marks it used in `generation`.
    const std::shared_ptr<const T>* find(u32 key, u64 generation) {
        auto it = entries_.find(key);
        if (it == entries_.end()) return nullptr;
        it->second.generation = generation;
        return &it->second.value;
    }

    void put(u32 key, std::shared_ptr<const T> value, u64 generation) {
        entries_[key] = Entry{std::move(value), generation};
    }

    // Replaces an entry's value without counting as a use (its owner changes it in place)
    void replace(u32 key, std::shared_ptr<const T> value) {
        if (auto it = entries_.find(key); it != entries_.end()) it->second.value = std::move(value);
    }

    // Lets go of the entries last used before `generation` that only this map holds. Returns how many.
    size_t dropUnused(u64 generation) {
        size_t dropped = 0;
        for (auto it = entries_.begin(); it != entries_.end();) {
            if (it->second.generation < generation && it->second.value.use_count() <= 1) {
                it = entries_.erase(it);
                dropped++;
            } else {
                ++it;
            }
        }

        return dropped;
    }

    size_t size() const { return entries_.size(); }

private:
    struct Entry {
        std::shared_ptr<const T> value;
        u64 generation = 0;
    };

    std::unordered_map<u32, Entry> entries_;
};

}  // namespace LyN::K3D
