#pragma once

#include <vector>

#include "Gear/Core/Types.h"

// The library's CCD pass in a world's solve (0x891B50: the context on the stack, 0x90E300, then
// 0x90F150 = 0x90E760 + the queries' run + 0x90E4F0, and after the islands' solve 0x90E700;
// docs/formats/motion_library.md 7): for each body of the world's CCD set that moves faster than
// 1e−2 m/s, each shape entry with the flag 0x10 that is small for the motion of this step is cast
// at the body's pose: a sphere, a capsule or a box (0x90E0F0, after the descriptor 0x87CD10) as a
// contact query along the velocity (MotionLibrary/Queries/contact_query.h), and each contact with another body
// becomes a CCD constraint (MotionLibrary/Joints/joint_ccd.h) in the entity's list (both bodies of one
// entity) or the world's, live for this step's solve alone.
namespace LyN::MotionLibrary {

class RigidBody;
class World;
struct Constraint;
struct ContactQuery;

class CcdPass {
public:
    CcdPass(World& world, f32 h) : world_(world), h_(h) {}

    // 0x90E760 and 0x90E4F0
    void run();

    // 0x90E760 for one body: the queries of its flagged shapes (entry flag 0x10) that are small for
    // the motion of a step of `h` (none when it moves slower than 1e-2 m/s), in entry order. The
    // checks against the exe (tools/motion_ccd_golden.py `pass`) call it on its own
    static std::vector<ContactQuery> casts(const RigidBody& body, f32 h);

    // 0x90E700: the constraints out of their lists (in the order they were made) and freed
    void removeConstraints();

private:
    World& world_;
    f32 h_;
    std::vector<Constraint*> made_;  // ctx +0xA1C / +0xA20
};

}  // namespace LyN::MotionLibrary
