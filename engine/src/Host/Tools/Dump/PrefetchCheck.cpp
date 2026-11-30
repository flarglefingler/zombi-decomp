#include "Tools/Dump/PrefetchCheck.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <memory>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

#include "Gear/Types.h"
#include "World/Prefetch.h"
#include "World/WorldGroup.h"

// PrefetchCheck (source): the walk of the loader's idle prefetch on the shipped data (LyN/World/Prefetch.h), the
// facts traced from the exe: the set is sorted by slot and keeps a group at the smallest slot named (0x610CB0), the idle
// step fetches one group of it at a time past the slot-0 groups (0x613C00), loads each world of the groups once and
// initialises it (0x611D50, 0x60F9B0), and a request in the middle leaves the group in flight with the carried ones
// (0x614410) so that the next walk takes up where this one left off.
// Specified in docs/gameplay/flow/streaming.md 3.1.

namespace Host::Tools {

namespace {

using LyN::World::Prefetch;

int failedExpectations = 0;

void expect(bool ok, const std::string& what) {
    std::printf("%s  %s\n", ok ? "ok" : "FAIL", what.c_str());
    if (!ok) failedExpectations++;
}

// The units of a walk, every one done as soon as it is asked for (the host's thread is as fast as the frames)
struct Walk {
    std::vector<Prefetch::Unit> units;
    std::vector<u32> loads;  // the worlds loaded, in the order
    size_t idleSteps = 0;
    double slowestStepMs = 0;  // the longest idle step: the frame's own cost of the walk
};

// Runs the walk until its set is done, or until `stopAfter` units were made (0: not at all)
Walk run(Prefetch& walk, size_t stopAfter = 0) {
    Walk done;
    constexpr size_t kLimit = 100000;
    while (done.idleSteps < kLimit && !walk.set().empty()) {
        done.idleSteps++;
        const auto begun = std::chrono::steady_clock::now();
        const std::optional<Prefetch::Unit> unit = walk.idleStep();
        done.slowestStepMs =
            std::max(done.slowestStepMs,
                     std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begun).count());
        if (!unit) continue;

        done.units.push_back(*unit);
        const u32 world = unit->kind == Prefetch::Unit::Kind::Group ? unit->first : unit->key;
        if (unit->kind != Prefetch::Unit::Kind::Init && world) done.loads.push_back(world);

        walk.unitFinished(*unit);
        if (stopAfter && done.units.size() >= stopAfter) break;
    }

    return done;
}

void print(const LyN::BigFile::Library& library, const Walk& walk) {
    for (const Prefetch::Unit& unit : walk.units) {
        switch (unit.kind) {
            case Prefetch::Unit::Kind::Group:
                std::printf("  unit group %s: loads %s\n", library.nameOf(unit.key).c_str(),
                            unit.first ? library.nameOf(unit.first).c_str() : "(no world)");
                break;
            case Prefetch::Unit::Kind::World:
                std::printf("  unit load %s\n", library.nameOf(unit.key).c_str());
                break;
            case Prefetch::Unit::Kind::Init:
                std::printf("  unit init %s\n", library.nameOf(unit.key).c_str());
                break;
        }
    }
}

bool contains(const std::vector<u32>& list, u32 value) {
    return std::find(list.begin(), list.end(), value) != list.end();
}

void checkState(const LyN::BigFile::Library& library, const std::string& name) {
    const u32 state = library.keyByName(name + ".wog");
    expect(state != 0, name + ": the state is in the data");
    if (!state) return;

    // the state's own load: its slot-0 worlds are the active ones, which the reader finds loaded
    const std::vector<u32> active = LyN::World::worldsToLoad(library, state);
    std::unordered_set<u32> committed(active.begin(), active.end());

    // (and the kit worlds, loaded at the boot, and the state's zombie kit, which the walk takes as loaded too)
    for (u32 world : LyN::World::kitWorlds(library)) committed.insert(world);
    for (u32 world : LyN::World::zombieKitWorlds(library, state)) committed.insert(world);
    const auto made = std::chrono::steady_clock::now();
    Prefetch walk(library, [&](u32 world) { return committed.count(world) != 0; });
    const auto built = std::chrono::steady_clock::now();
    walk.stateLoaded(&state, 1);
    const auto loaded = std::chrono::steady_clock::now();
    std::printf("%s: the walk made in %.2f ms, the state's set built in %.2f ms\n", name.c_str(),
                std::chrono::duration<double, std::milli>(built - made).count(),
                std::chrono::duration<double, std::milli>(loaded - built).count());

    std::printf("%s: %zu groups in the set, %u at slot 0\n", name.c_str(), walk.set().size(), walk.slotZeroCount());
    for (const Prefetch::SetEntry& entry : walk.set())
        std::printf("  set slot %u %s\n", entry.slot, library.nameOf(entry.key).c_str());

    // the set is sorted by slot, slot 0 first, the state itself among its groups at slot 0
    bool sorted = true;
    for (size_t i = 1; i < walk.set().size(); i++) sorted = sorted && walk.set()[i - 1].slot <= walk.set()[i].slot;
    expect(sorted, name + ": the set is sorted by slot");
    expect(walk.slotZeroCount() >= 1 && walk.set()[0].key == state, name + ": the state is the set's first group");
    expect(walk.cursor() == walk.slotZeroCount() - 1, name + ": the cursor starts one before the first later group");

    // the worlds the later groups name at their own slot 0, each once, and not the active ones
    std::vector<u32> expected;
    std::vector<u32> laterGroups;
    for (size_t i = walk.slotZeroCount(); i < walk.set().size(); i++) laterGroups.push_back(walk.set()[i].key);
    for (u32 group : laterGroups) {
        for (u32 world : LyN::World::worldsToLoad(library, group)) {
            if (!committed.count(world) && !contains(expected, world)) expected.push_back(world);
        }
    }

    const Walk full = run(walk);
    print(library, full);

    std::vector<u32> groupsFetched;
    size_t inits = 0;
    for (const Prefetch::Unit& unit : full.units) {
        if (unit.kind == Prefetch::Unit::Kind::Group) groupsFetched.push_back(unit.key);
        if (unit.kind == Prefetch::Unit::Kind::Init) inits++;
    }

    std::printf("%s: %zu groups fetched, %zu worlds loaded, %zu initialised, %zu idle steps\n", name.c_str(),
                groupsFetched.size(), full.loads.size(), inits, full.idleSteps);
    std::printf("%s: the slowest idle step took %.2f ms\n", name.c_str(), full.slowestStepMs);

    std::vector<u32> sortedLoads = full.loads;
    std::vector<u32> sortedExpected = expected;
    std::sort(sortedLoads.begin(), sortedLoads.end());
    std::sort(sortedExpected.begin(), sortedExpected.end());
    expect(sortedLoads == sortedExpected, name + ": every world of the later groups is loaded once");
    expect(inits == full.loads.size(), name + ": every world loaded is initialised");
    expect(walk.held().size() == expected.size(), name + ": the held worlds are the loaded ones");

    // the groups come in the set's order, those already in the cache (the state's own) left out
    std::vector<u32> order;
    for (u32 group : laterGroups) {
        if (!contains(order, group)) order.push_back(group);
    }

    std::vector<u32> fetchedOrder = groupsFetched;
    expect(fetchedOrder == order, name + ": the groups are fetched in the set's order");
    expect(walk.set().empty() && walk.carried().empty(), name + ": the walk ends with an empty set");

    // A request half way through the second later group: the group in flight stays with the carried ones, the
    // worlds already loaded stay loaded, and the next walk loads each world once
    if (laterGroups.size() < 2) return;

    Prefetch second(library, [&](u32 world) { return committed.count(world) != 0; });
    second.stateLoaded(&state, 1);
    size_t groupsSeen = 0;
    Walk first;
    constexpr size_t kLimit = 100000;
    while (first.idleSteps < kLimit && !second.set().empty()) {
        first.idleSteps++;
        const std::optional<Prefetch::Unit> unit = second.idleStep();
        if (!unit) continue;

        first.units.push_back(*unit);
        const u32 world = unit->kind == Prefetch::Unit::Kind::Group ? unit->first : unit->key;
        if (unit->kind != Prefetch::Unit::Kind::Init && world) first.loads.push_back(world);
        if (unit->kind == Prefetch::Unit::Kind::Group) groupsSeen++;

        second.unitFinished(*unit);

        // the second group fetched has worlds waiting in the queue: the request comes here
        if (groupsSeen == 2 && !second.queue().empty()) break;
    }

    if (second.queue().empty()) {
        std::printf("%s: the second later group has one world: no request in the middle of it\n", name.c_str());
        return;
    }

    const u32 interrupted = second.set()[second.cursor() - 1].key;
    std::printf("%s: a request after %zu units, in %s: %zu queued, %zu loaded, %zu held\n", name.c_str(),
                first.units.size(), library.nameOf(interrupted).c_str(), second.queue().size(), second.loaded().size(),
                second.held().size());

    const size_t heldBefore = second.held().size();
    second.requestMade();
    expect(second.set().empty() && second.queue().empty() && second.loaded().empty(),
           name + ": the request clears the set, the queue and the loaded list");
    expect(contains(second.carried(), interrupted) && !contains(second.cache(), interrupted),
           name + ": the group in flight goes from the cache to the carried groups");
    expect(second.held().size() == heldBefore, name + ": the held worlds stay");

    // the commit of the same tree keeps what it names; the next walk takes up
    second.stateLoaded(&state, 1);
    expect(second.held().size() == heldBefore, name + ": the commit keeps the held worlds the tree names");
    expect(!second.set().empty() && second.cursor() == second.slotZeroCount() - 1,
           name + ": the new set is built and its cursor starts again");

    const Walk rest = run(second);
    std::vector<u32> all = first.loads;
    all.insert(all.end(), rest.loads.begin(), rest.loads.end());
    std::vector<u32> sortedAll = all;
    std::sort(sortedAll.begin(), sortedAll.end());
    std::printf("%s: the walk taken up again: %zu units, %zu worlds loaded in all\n", name.c_str(), rest.units.size(),
                all.size());
    expect(sortedAll == sortedExpected, name + ": each world is loaded once across the request");
    expect(second.carried().empty(), name + ": the carried groups are let go when the walk is done");
}

}  // namespace

int prefetchCheck(const LyN::BigFile::Library& library, const std::vector<std::string>& states) {
    for (const std::string& state : states) checkState(library, state);

    return failedExpectations ? 1 : 0;
}

}  // namespace Host::Tools
