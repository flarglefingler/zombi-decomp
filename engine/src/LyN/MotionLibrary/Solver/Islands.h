#pragma once

#include <vector>

#include "Gear/Types.h"
#include "MotionLibrary/Math.h"

// Islands (header): the groups of bodies that are solved, and put to sleep, together.
//   Island          bodies joined by contacts and joints, with the lists of their contact records and joints
//   IslandManager   the world's lists of islands (active and sleeping, plus the static and the keyframed one): bodies
//                   and joints join and leave them, they merge and split, and each is solved (and may fall asleep)
//                   once per step
//
// Was: island.h (Island), island_manager.h (IslandManager).
// Specified in docs/formats/motion_library.md 3 and 6.

namespace LyN::MotionLibrary {

class Body;
struct ContactRecord;
struct Constraint;
struct WorldDesc;

// An island (0x8FB540, 0x64 bytes; docs/formats/motion_library.md 3, 6): bodies joined by contacts
// and joints, solved and put to sleep together. Its index in the island manager's active or
// sleeping list (+8), its bodies (+0xC / +0x10, each knowing its slot), its contact records
// (+0x28 / +0x2C) and joints (+0x54 / +0x58, each knowing its index), asleep (+0x60) and marked for
// splitting (+0x61). The lists are arrays: a removal moves the last element into the gap.
class Island {
public:
    explicit Island(u32 index) : index(index) {}

    bool addBody(Body& body);                       // 0x8FB700 (false past 0xFFFF bodies)
    void removeBody(Body& body);                    // 0x8FC090 (its pairs and joints here first, 0x8FC0E0)
    void removePairsOf(Body& body);                 // 0x8FC0E0: last to first; each pair's manifolds freed
    void addPair(ContactRecord& record);            // 0x8FB750
    bool addConstraint(Constraint& constraint);     // 0x8FB790: at most 0xFFFF
    void removeConstraint(Constraint& constraint);  // 0x8FC190: the last one into its place
    void removePair(ContactRecord& record);         // 0x8FC1D0
    void absorb(Island& other);                     // 0x8FBEE0: its bodies, pairs and joints appended
    void activateBodies();                          // 0x8FB6D0: each body awake, the island too
    void deactivateBodies();                        // 0x8FBC70: each body asleep, the island too

    // 0x8FBA40: the bodies whose label isn't this island moved to theirs (each removal moving the
    // last body and its label into the gap), then the pairs and joints whose body A left
    void redistribute(std::vector<Island*>& labels);

    // 0x8FC350: every body's still timer; when all are ready, each is put to sleep and the island too
    void trySleep(f32 timeStep, f32 duration, f32 linearThreshold, f32 angularThreshold);

    // 0x8FB7E0: the sleep test (with deactivation on), then, awake, each body's integration and box
    void finish(f32 timeStep, bool deactivation, f32 duration, f32 linearThreshold, f32 angularThreshold);

    // 0x8FB880: an island without rows: gravity and damping into its bodies' velocities, as the
    // solver's 0x90D210 does, in scalar form
    void integrateVelocities(f32 timeStep, Vec3 gravity);

    u32 rows() const { return u32(pairs.size() + constraints.size()); }

    u32 index;                              // +8
    std::vector<Body*> bodies;              // +0xC / +0x10
    std::vector<ContactRecord*> pairs;      // +0x28 / +0x2C
    std::vector<Constraint*> constraints;   // +0x54 / +0x58: its joints
    bool asleep = false;                    // +0x60
    bool marked = false;                    // +0x61
};

// The island manager ("Multi threaded island manager", 0x88E830; docs/formats/motion_library.md 3, 6):
// the static bodies' island (+0x144) and the still keyframed bodies' (+0x148), which never sleep
// nor wake, the active islands (+0x14C) and the sleeping ones (+0x158), the pairs to re-validate
// after a wake (+0x1AC), and the bodies woken (+0x194) and put to sleep (+0x1A0) this step.
// Single-threaded here: the islands are solved one after the other in the active list's order.
class IslandManager {
public:
    explicit IslandManager(const WorldDesc& desc);
    ~IslandManager();
    IslandManager(const IslandManager&) = delete;
    IslandManager& operator=(const IslandManager&) = delete;

    // 0x88F070: a body joins: a static one the static island, a still keyframed one without links
    // the keyframed island, else a new island of its own, active (awake) or, `asleep`, sleeping
    bool addBody(Body& body, bool asleep = false);

    // 0x88FC30: a body leaves its island (the static island: its pairs leave every island; an
    // ordinary island is split, 0x890390)
    void removeBody(Body& body);

    // 0x88FF10: an entity's enabled bodies out of their islands, in order; an ordinary island is
    // split when the next body's island differs from it, and the last one after the loop
    void removeBodies(const std::vector<Body*>& bodies);

    // 0x88F2A0: a body that became keyframed moved to the keyframed island when still without
    // links; one that stopped, out of the keyframed island into an island of its own
    void keyframedChanged(Body& body, bool keyframed);

    // 0x88EF80: a keyframed body moved between its island and the keyframed one as it starts or
    // stops being still, then its island woken
    void updateBody(Body& body);

    // 0x88ECC0: a sleeping island (not a special one) woken: its pairs whose body A sleeps queued
    // for re-validation, its bodies woken, moved to the active list, listed as woken
    void wake(Island& island);

    // 0x88FB50: the narrowphase's new records: both islands woken, merged (0x88FA70), the record
    // added to body A's island
    void addContacts(const std::vector<ContactRecord*>& records);

    // 0x890020: the records dropped: each removed from body A's island (unless asleep), each island
    // touched split (0x890390)
    void split(const std::vector<ContactRecord*>& dropped);

    // 0x88F1C0: a joint into the islands: both bodies' islands woken and merged (0x88FA70), the
    // joint added to A's
    void addConstraint(Constraint& constraint);

    // 0x88FCD0: a joint out of its island; a keyframed body of it that is still and has no other
    // link goes back to the keyframed island (that ends it), else the island is split
    void removeConstraint(Constraint& constraint);

    // 0x88F220: joints out of their islands in order, an island split (0x890390) when the next
    // joint's differs from it, and the last
    void removeConstraints(const std::vector<Constraint*>& constraints);

    // 0x890620: the islands sorted (0x8902F0), each solved (0x8907D0) with the time step, the islands
    // fallen asleep moved to the sleeping list (0x890930)
    void solve(f32 timeStep);

    // 0x88F370: the woken and slept lists emptied (after the module's callback)
    void clearEvents();

    const std::vector<ContactRecord*>& revalidate() const { return revalidate_; }
    const std::vector<Island*>& active() const { return active_; }
    const std::vector<Island*>& sleeping() const { return sleeping_; }
    Island& statics() { return statics_; }
    Island& keyframed() { return keyframed_; }

private:
    bool stillKeyframed(const Body& body) const;                   // the 0.001 thresholds and 0x8E5190
    bool still(const Body& body) const;                            // the 0.001 thresholds alone
    Island* newActive();                                           // 0x88F3B0
    Island* newSleeping();                                         // 0x88F420
    void removeIsland(Island* island);                             // 0x88FE90, then deleted
    void mergeBodies(Body& bodyA, Body& bodyB);                    // 0x88FA70
    void mergeIslands(Island* islandA, Island* islandB);           // 0x88FB00
    void splitIsland(Island* island);                              // 0x890390
    u32 components(Island& island, std::vector<Island*>& labels);  // 0x88F4A0
    void sortIslands();                                            // 0x8902F0
    void collectSleeping();                                        // 0x890930

    const WorldDesc& desc_;
    Island statics_{0}, keyframed_{0};
    std::vector<Island*> active_, sleeping_;
    std::vector<ContactRecord*> revalidate_;
    std::vector<Body*> woken_, slept_;
};

}  // namespace LyN::MotionLibrary
