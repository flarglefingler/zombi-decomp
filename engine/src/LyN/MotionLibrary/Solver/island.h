#pragma once

#include <vector>

#include "Gear/Core/Types.h"
#include "MotionLibrary/math.h"

// An island (0x8FB540, 0x64 bytes; docs/formats/motion_library.md 3, 6): bodies joined by contacts
// and joints, solved and put to sleep together. Its index in the island manager's active or
// sleeping list (+8), its bodies (+0xC / +0x10, each knowing its slot), its contact records
// (+0x28 / +0x2C) and joints (+0x54 / +0x58, each knowing its index), asleep (+0x60) and marked for
// splitting (+0x61). The lists are arrays: a removal moves the last element into the gap.
namespace LyN::MotionLibrary {

class Body;
struct ContactRecord;
struct Constraint;
struct WorldDesc;

class Island {
public:
    explicit Island(u32 index) : index(index) {}

    bool addBody(Body& body);                  // 0x8FB700 (false past 0xFFFF bodies)
    void removeBody(Body& body);               // 0x8FC090 (its pairs and joints here first, 0x8FC0E0)
    void removePairsOf(Body& body);            // 0x8FC0E0: last to first; each pair's manifolds freed
    void addPair(ContactRecord& r);
    bool addConstraint(Constraint& c);     // 0x8FB790: at most 0xFFFF
    void removeConstraint(Constraint& c);  // 0x8FC190: the last one into its place            // 0x8FB750
    void removePair(ContactRecord& r);         // 0x8FC1D0
    void absorb(Island& other);                // 0x8FBEE0: its bodies, pairs and joints appended
    void activateBodies();                     // 0x8FB6D0: each body awake, the island too
    void deactivateBodies();                   // 0x8FBC70: each body asleep, the island too

    // 0x8FBA40: the bodies whose label isn't this island moved to theirs (each removal moving the
    // last body and its label into the gap), then the pairs and joints whose body A left
    void redistribute(std::vector<Island*>& labels);

    // 0x8FC350: every body's still timer; when all are ready, each is put to sleep and the island too
    void trySleep(f32 h, f32 duration, f32 linear, f32 angular);

    // 0x8FB7E0: the sleep test (with deactivation on), then, awake, each body's integration and box
    void finish(f32 h, bool deactivation, f32 duration, f32 linear, f32 angular);

    // 0x8FB880: an island without rows: gravity and damping into its bodies' velocities, as the
    // solver's 0x90D210 does, in scalar form
    void integrateVelocities(f32 h, Vec3 gravity);

    u32 rows() const { return u32(pairs.size() + constraints.size()); }

    u32 index;                              // +8
    std::vector<Body*> bodies;              // +0xC / +0x10
    std::vector<ContactRecord*> pairs;      // +0x28 / +0x2C
    std::vector<Constraint*> constraints;   // +0x54 / +0x58: its joints
    bool asleep = false;                    // +0x60
    bool marked = false;                    // +0x61
};

}  // namespace LyN::MotionLibrary
