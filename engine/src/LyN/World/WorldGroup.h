#pragma once

#include <memory>
#include <optional>
#include <unordered_set>
#include <vector>
#include <functional>

#include "BigFile/Archive.h"
#include "Resource/ResourceContainer.h"
#include "Abi/Loading.h"
#include "World/Prefetch.h"

// World groups (.wog) and the level state loader. Two parts, in this order:
//   1. WorldGroup (a group's worlds and nested groups) with the functions that flatten it (worldsToLoad,
//      zombieKitWorlds, kitWorlds, loadedObjects) and KitGroup (kitGroups: the kit objects that carry a prefab group);
//   2. Loading, the gamecode's level state loader (loading::Interface, Abi/Loading.h).
// Was: group.h (WorldGroup, KitGroup and the flattening functions), loading.h (Loading).
// Specs: docs/formats/world.md, docs/levels.md (Streaming).

namespace LyN::World {

// World groups (.wog, tag WOG_, version 2): a level state is one group, which lists worlds and
// nests other groups. Each reference's role: & 3 is 1 for a world, 3 for a group; >> 2 is a
// streaming slot (0 loads now, higher slots are queued). Flattening 0x613670, the "load now"
// filter 0x611920, world loading 0x60E940. Scripts pick the group (WOR_LoadGroup).
struct WorldGroup {
    struct Entry {
        u32 key = 0;
        bool group = false;  // role & 3 == 3
        u32 slot = 0;        // role >> 2
    };

    std::vector<Entry> entries;
    struct Placement {       // section 1: position offsets (only MAP_kit uses them)
        u32 key = 0;
        f32 offset[3] = {};
    };

    std::vector<Placement> placements;
};

WorldGroup parseWorldGroup(const LyN::Resource::Resource& resource);  // throws core::LoadError

// The worlds a group loads now: slot-0 entries, nested groups flattened, in order, without
// the kit groups (MAP_kit, _kit_ZombiePuppet_*: templates the game clones, placed near the
// origin). With `allSlots` (the tools' --all-slots, a viewing aid, not the game's behaviour), the
// later slots' too: the rooms the game streams in behind its doors (docs/levels.md, Streaming:
// rooms behind doors).
std::vector<u32> worldsToLoad(const LyN::BigFile::Library& lib, u32 groupKey, bool allSlots = false);

// The worlds of the zombie kit a level state names: the `_kit_ZombiePuppet_<area>.wog` group in its
// tree (through its common wog: SafeHouse_Common, Buckingham_CommonFront...), flattened, in the group's
// order. Each area's kit holds the managers of the families its zombies may be (and the heads,
// accessories, colours and materials every area shares); worldsToLoad leaves the group out. Empty for a
// state without one (docs/gameplay/zombies.md 7.7, Per level).
std::vector<u32> zombieKitWorlds(const LyN::BigFile::Library& lib, u32 groupKey);

// The kit worlds every level state also loads (MAP_kit.wog, flattened): templates the game
// clones, and the global render modifiers of _kit_RDP (Culling.rdp: the camera's clip planes)
// and _kit_PC_character.
std::vector<u32> kitWorlds(const LyN::BigFile::Library& lib);

// A kit world's object that carries a prefab group (component class 4), with its world: _kit_interne's
// PFB_GPE_SafeChest_New (the Safe House chest, GPE_SafeChest_BaseNew, its lid and its points), the
// only one in the data. The exe loads every kit object at the boot (MAP_kit, 0x45B830) and a group's
// members with it (0x7E0D40 through zd_OBJ_LoadCallback 0x6E9740), in world space: in every map.
// Read once per library (the kit worlds' objects), in the kit worlds' order.
struct KitGroup {
    u32 worldKey = 0;
    u32 objectKey = 0;
};

const std::vector<KitGroup>& kitGroups(const LyN::BigFile::Library& lib);

// The objects a level state's load leaves in the loader's table (0xB88970, where loa::Interface
// vt+0x28, 0xB92EE0 -> 0xB88A00, looks a key up: OBJ_IsLoaded 0x6CEFA0, ai::EngineInterface vt+0x18
// 0x6DAB30, a trigger's parameters 0x1000B920, a trigger's object 0x6DBA50). Only three loaders
// make objects, zd_OBJ_LoadCallback's (0x6E9740) callers: a world's object list (zd_WOR_Load
// 0x6A35F0, for each world of the state's slot 0, kits included: 0x60E940), a prefab group's members
// (0x7E0D40) and a table's object group's (0x7A66B0, through the .tbl's group reference). With them
// the kit worlds MAP_kit names (the boot's load, 0x45B830; [I] kept by every state as the host keeps
// them, T10). A lookup reads no file, so a key outside this set finds none (docs/gameplay/flow/
// scripts.md 8). Empty when the key isn't a world group (a world list's run): not known.
// includeFixedKits is false for the additional groups passed by the session loading request.
std::unordered_set<u32> loadedObjects(const LyN::BigFile::Library& lib, u32 groupKey, bool includeFixedKits = true);

// The world's level state loader as the gamecode drives it (loading::Interface, Abi/Loading.h; the
// exe's vtable 0xC8FF3C over the world's loader, PTR_DAT_00D32724 +0x4034..+0x4084): the states
// loaded (+0x406C, +0x4070), a request's load, the commit and the status.
//
// The exe loads on its loading thread keeping the current worlds and commits when allowed
// (0x60DE30), its status going 1 -> 2 -> 3 -> 4. The live host prepares scene and collision on a
// worker and takes new objects in with a 5 ms/frame budget; headless tools keep their synchronous
// path for reproducible regressions (docs/deviations.md T80). A request for the already loaded
// boot state commits at once; the kits are the tools' stand-ins (T10). The host's swap drops worlds
// the new state doesn't name and adds its slot-0 worlds. A committed load is idle again at the end
// of the world frame after the commit's (frameEnd).
class Loading final : public loading::Interface {
public:
    // The state the boot loaded (0x45B830's DAT_00D9D408: "Loading wog/wol %#x..."), the one state
    // in the list
    void setBootState(u32 key);

    // The commit to another state (0x60DE30): true when it's swapped in
    void setSwap(std::function<bool(u32 state)> swap) { swap_ = std::move(swap); }

    // When a live host creates the world's objects in bounded frame slices, swap returns false
    // while the commit is in progress and this callback advances the next slice.
    void setCommitStep(std::function<bool()> step, std::function<bool()> pending) {
        commitStep_ = std::move(step);
        commitPending_ = std::move(pending);
    }

    // A host with a live frame loop may prepare a requested state off-thread. The loader keeps
    // status 1 until ready says its scene and collision are built; headless tools leave this unset.
    void setPrepare(std::function<void(u32)> begin, std::function<bool(u32)> ready) {
        begin_ = std::move(begin);
        ready_ = std::move(ready);
    }

    // The idle prefetch of the later slots (the walk in World/Prefetch.h, 0x613C00): `start` runs a unit of the
    // walk's work on the host's loader thread and `finished` says whether it is done. While a unit runs the loader's
    // status is "loading" (0x60F340: the idle step sets the loader's busy flag +0x4084), so the gamecode hands its
    // next request when the unit has ended
    void setPrefetch(std::unique_ptr<Prefetch> prefetch, std::function<void(const Prefetch::Unit&)> start,
                     std::function<bool()> finished);
    Prefetch* prefetch() { return prefetch_.get(); }
    const Prefetch* prefetch() const { return prefetch_.get(); }

    // The session's kits of a request (its keys after the state's: the character and voice kits'
    // level states), handed to the host as it receives them. [I] The loader doesn't load the kits'
    // worlds (T10): the host takes in what the gamecode reads of them (the voice kit's sound bank
    // object)
    void setKits(std::function<void(const u32* kits, u32 count)> kits) { kits_ = std::move(kits); }

    // Every request's state (keys[0]), handed to the host before it's loaded
    void setRequested(std::function<void(u32 state)> requested) { requested_ = std::move(requested); }

    // vt+0xC (0x6E4200): the loaded state committed (+0x407C = 1; here at once)
    void commitAllow() override;
    void request(const u32* keys, u32 count) override;
    void cancel(bool force) override;
    loading::Status statusGet() override { return status_; }
    u32 stateCountGet() override { return u32(states_.size()); }
    u32 stateGet(u32 index) override { return index < states_.size() ? states_[index] : 0; }

    // [I] The end of the world's frame (0x603290): a committed load done, the loader idle
    void frameEnd();

private:
    void frameStep();
    void prefetchStep();

    std::vector<u32> states_;
    std::unique_ptr<Prefetch> prefetch_;
    std::function<void(const Prefetch::Unit&)> prefetchStart_;
    std::function<bool()> prefetchFinished_;
    std::optional<Prefetch::Unit> prefetchUnit_;  // the unit on the loader thread: the loader is busy
    u32 pending_ = 0;  // the state loaded, waiting for the commit (+0x4034)
    std::function<bool(u32)> swap_;
    std::function<void(const u32*, u32)> kits_;
    std::function<void(u32)> requested_;
    std::function<bool()> commitStep_;
    std::function<bool()> commitPending_;
    std::function<void(u32)> begin_;
    std::function<bool(u32)> ready_;
    loading::Status status_ = loading::kIdle;
    u32 committedFrames_ = 0;  // the world frames' ends seen since the commit
    void finishCommit();
};

}  // namespace LyN::World
