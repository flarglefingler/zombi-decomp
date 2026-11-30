#pragma once

#include <functional>
#include <map>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "BigFile/Archive.h"
#include "Gear/Types.h"

// The loader's prefetch of the later slots (docs/gameplay/flow/streaming.md 3, 3.1): while the loader is idle the exe
// reads the groups the loaded state's tree names at slots 1 and above, in slot order, and loads their worlds one by
// one on its loader thread (0x63B230), so that the load that asks for them finds them loaded. This is the
// bookkeeping of that walk: which group and which world comes next, what a request leaves behind, and which loaded
// worlds a commit keeps. It reads the groups' files and nothing else; the work of a step (reading and parsing a
// world's files) is the host's, run on its loader thread between `idleStep` and `unitFinished`.
//
// The exe's names in this class, as the loader (PTR_DAT_00D32724) holds them:
//   set_       +0x4134  the groups of the state's tree, sorted by slot (0x610CB0, built with 0x612850)
//   slotZero_  +0x2C    how many of them are at slot 0
//   cursor_    +0x4174  the next one to fetch
//   cache_     +0x40EC  the groups whose files are held ("V1": the cache object at +0x40FC)
//   carried_   +0x4120  the groups a request interrupted or the commit still needs ("V2": the cache at +0x4130)
//   queue_     +0x4154  the worlds of the fetched groups waiting to be loaded
//   loaded_    +0x4164  the worlds loaded and waiting for their initialisation
//   held_      +0x4100  the worlds loaded and initialised, which no active world set owns yet
//   reloadPending_  +0x4088  the request's reload flag
// Was: nothing (new).
// Specified by: docs/gameplay/flow/streaming.md 3.1, docs/levels.md (Streaming).

namespace LyN::World {

class Prefetch {
public:
    // The unit of work of one idle step (one cycle of the loader thread). The exe's cycles: the cursor step makes a
    // refresh load that reads the new group's files and loads the first world the groups name that is not loaded
    // (0x613C00 -> 0x610FA0 -> 0x60F4F0, 0x611D50); a queued world's refresh load; a loaded world's initialisation
    // (0x60F9B0, the loader's `+0x408C` mode).
    struct Unit {
        enum class Kind : u8 {
            Group,  // key: the group fetched; first: the world its cycle loads too (0: none)
            World,  // key: the world loaded
            Init,   // key: the world initialised
        };

        Kind kind = Kind::Group;
        u32 key = 0;
        u32 first = 0;
    };

    // A group of the set and its slot (the smallest the tree gives it)
    struct SetEntry {
        u32 key = 0;
        u32 slot = 0;
    };

    // `committed` says whether a world is part of the active world set, which the exe's reader finds loaded
    using CommittedTest = std::function<bool(u32 worldKey)>;

    Prefetch(const LyN::BigFile::Library& library, CommittedTest committed);

    // The loaded states are committed (0x60DE30 ending the loader's request): the commit keeps the loaded worlds the
    // new tree and the caches name (0x610FD0) and the set is built for the new tree (0x60F4F0: 0x610CB0 for each
    // state at slot 0, 0x612850 for the group tree under it, the slot-0 groups into the cache with 0x613930)
    void stateLoaded(const u32* states, u32 count);

    // The gamecode requests a state (loading::Interface vt+0x10, 0x6E42D0 -> 0x614410): the walk in flight is dropped,
    // the group it was fetching and the worlds already loaded stay (the caches keep them), the set is cleared
    void requestMade();

    // The idle step (0x613C00, with the loader idle and nothing to commit): the next unit of work, if any. The caller
    // runs it and calls `unitFinished` when it is done
    std::optional<Unit> idleStep();

    // A unit is done (the loader thread's cycle ended: 0x60DE30 clears the loader's busy flag)
    void unitFinished(const Unit& unit);

    // The host let go of what the loaded worlds hold (their parsed files went with an area's worlds): the worlds the
    // walk loaded and the queue are forgotten, and the groups are fetched again
    void loadedReleased();

    // What the walk holds, for the trace and the checks
    const std::vector<SetEntry>& set() const { return set_; }
    u32 slotZeroCount() const { return slotZero_; }
    u32 cursor() const { return cursor_; }
    const std::vector<u32>& cache() const { return cache_; }
    const std::vector<u32>& carried() const { return carried_; }
    const std::vector<u32>& queue() const { return queue_; }
    const std::vector<u32>& loaded() const { return loaded_; }
    const std::vector<u32>& held() const { return held_; }
    bool worldKnown(u32 worldKey) const { return known_.count(worldKey) != 0; }
    size_t worldCount() const { return known_.size(); }

private:
    // 0x610CB0: a group at a slot; kept at the smallest slot it is named at, after the groups at its slot or below
    void setInsert(u32 key, u32 slot);

    // 0x612850: the groups under a group, at their own slots, depth first
    void setAddTree(u32 groupKey, std::vector<u32>& visited);

    // 0x613930 / 0x613AA0: a group into / out of the cache
    bool cacheAdd(u32 groupKey);
    void cacheRemove(u32 groupKey);
    static void carriedErase(std::vector<u32>& list, u32 key);

    // The first idle step after a load (0x613C00's `cursor == slotZero - 1` branch)
    void afterLoad();

    // The cache's groups' worlds that are not loaded: the first is the cycle's, the others wait in the queue
    // (0x611D50 -> 0x611920)
    void gather(Unit& unit);

    bool isLoaded(u32 worldKey) const;

    // A group's worlds: the slot-0 chain (what a load of the group makes, 0x611920), or every slot's (the commit's
    // keep list, 0x613670), nested groups flattened
    const std::vector<u32>& worldsOf(u32 groupKey, bool allSlots);

    // The commit's unload (0x610FD0): the loaded worlds that neither the new tree nor the caches name go
    void keepOnCommit(const u32* states, u32 count);

    const LyN::BigFile::Library& library_;
    CommittedTest committed_;
    std::vector<u32> states_;       // +0x4068: the states requested
    std::vector<SetEntry> set_;
    u32 slotZero_ = 0;
    u32 cursor_ = 0;
    std::vector<u32> cache_;
    std::vector<u32> carried_;
    std::vector<u32> queue_;
    std::vector<u32> loaded_;
    std::vector<u32> held_;
    bool reloadPending_ = false;
    std::unordered_set<u32>
        own_;  // the worlds the state's own load and the boot made: the kits' (T10), the state's zombie kit
    std::unordered_map<u32, bool> known_;  // the worlds the walk loaded (the reader's table): true once initialised
    std::map<std::pair<u32, bool>, std::vector<u32>> worldsOf_;
};

}  // namespace LyN::World
