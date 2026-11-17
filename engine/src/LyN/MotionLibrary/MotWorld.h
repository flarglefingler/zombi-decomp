#pragma once

#include <memory>
#include <set>
#include <string>
#include <vector>

#include "Gear/Types.h"
#include "MotionLibrary/Collision/Broadphase.h"
#include "MotionLibrary/Solver/island_manager.h"
#include "MotionLibrary/Collision/Narrowphase.h"
#include "MotionLibrary/Math.h"

// MotWorld (header): the library's world and its description.
// WorldDesc holds the tuning of one world (gravity, sleeping, solver iterations, Baumgarte factors); World owns the
// entities' membership, the world's joints, the broadphase, the narrowphase and the island manager, runs one step
// (collide, then solve) and answers the listeners' events (a body moved, was enabled, made keyframed, a joint added).
// Was: world_desc.h (WorldDesc), world.h (World).
// Specified by docs/formats/motion_library.md 2, 3.

namespace LyN::MotionLibrary {

class Body;
class Entity;
struct Constraint;

// The world description (0x8E3EC0, 0x48 bytes, vtable 0xCB2978; docs/formats/motion_library.md 2.2).
// The engine changes only the gravity (0x877B90: (0, 0, −20) for both worlds) and the velocity
// iterations (0x877BF0: the Zde world 1).
struct WorldDesc {
    Vec3 gravity{0, 0, -10};             // +0x04
    bool deactivation = true;            // +0x10: sleeping enabled
    f32 restitutionCut = 2.0f;           // +0x14: restitution only below this relative normal velocity
    f32 allowedPenetration = -0.01f;     // +0x18: added to the depth
    bool skipSolve = false;              // +0x1C: islands only integrate
    bool warmStart = true;               // +0x1D: the contacts' normal impulses kept
    bool flag1E = true;                  // +0x1E [open]
    bool flag1F = true;                  // +0x1F [open]
    bool flag20 = false;                 // +0x20 [open]
    u32 frictionModel = 0;               // +0x24: 0 a patch block per manifold of more than one point
    u16 velocityIterations = 8;          // +0x28
    u16 positionIterations = 0;          // +0x2A
    f32 contactBaumgarte = 0.1f;         // +0x2C
    f32 positionBaumgarte = 0.2f;        // +0x30 (unused: no position pass)
    f32 sleepDuration = 0.5f;            // +0x34
    f32 sleepLinearVelocity = 0.5f;      // +0x38
    f32 sleepAngularVelocity = 0.5f;     // +0x3C
    f32 keyframedStillLinearVelocity = 0.001f;   // +0x40
    f32 keyframedStillAngularVelocity = 0.001f;  // +0x44
};

// A library world (0x877890 -> 0x890A50, 0x40 bytes, vtable 0xCB2740; docs/formats/motion_library.md
// 2, 3): its description, its entities and their bodies, the broadphase (+0x14), the island
// manager (+0x18), the narrowphase (+0x1C), and the step (0x877990: collide 0x891610, solve
// 0x891B50).
class World {
public:
    explicit World(std::string name);
    ~World();
    World(const World&) = delete;
    World& operator=(const World&) = delete;

    const std::string& name() const { return name_; }
    WorldDesc& desc() { return desc_; }
    const WorldDesc& desc() const { return desc_; }

    // 0x877B90: the description's gravity
    void setGravity(Vec3 gravity) { desc_.gravity = gravity; }

    // 0x877A30 -> 0x890DA0: the entity enters the world, its enabled bodies into the islands
    // (0x88F070) and the broadphase
    void addEntity(Entity& entity);

    // 0x891830: its bodies out of the islands (0x88FF10), their records (0x88C800) and proxies
    void removeEntity(Entity& entity);
    const std::vector<Entity*>& entities() const { return entities_; }

    // 0x877990: one step of dt seconds
    void step(f32 dt);
    u32 stepCounter() const { return stepCounter_; }  // +0x24
    u32 state() const { return state_; }              // +0x20: 1 colliding, 2 collided, 3 solving, 0 idle

    // The listeners' event 0 (0x890EB0): a body moved or changed its shapes. A sleeping body is
    // woken; a static one is stamped with the step; either drops its contacts (0x8910B0)
    void bodyChanged(Body& body);

    // 0x890C60: an enabled body in an island: its island updated and woken (0x88EF80), it awake
    void wakeBody(Body& body);

    // 0x8782E0's events 6 / 7 (0x891300, 0x891220): a body of an entity in the world enabled or
    // disabled
    void bodyEnabled(Body& body, bool on);

    // Events 8 / 9 (0x8919E0, 0x891AA0): a body made keyframed (to the keyframed island when still)
    // or not (a rigid body's centre of mass and inertia computed, out of the keyframed island)
    void bodyKeyframed(Body& body, bool on);

    // 0x890D00: a joint between bodies of two entities joins the world's list (+0x58, 0x892130, its
    // bodies' too) and, when its bodies are enabled and A isn't keyframed or B moves and isn't, the
    // islands (0x88F1C0)
    Constraint& addConstraint(std::unique_ptr<Constraint> constraint);

    // The constraint listener (0x8914F0): event 2, a joint into the islands; 3, out of its island
    void constraintAdded(Constraint& constraint);
    void constraintRemoved(Constraint& constraint);

    // 0x891800: a joint of the world's list out of it (0x892DB0: the lists, the bodies' links) and out
    // of its island (0x88FCD0), freed
    void removeConstraint(Constraint& constraint);

    // The CCD set (S+0x7C: a tree of body pointers, here ordered by the bodies' serials [I]): the
    // enabled bodies of the world with a shape entry of the flag 0x10 (MotionLibrary/Queries/CcdPass.h walks it).
    // The listeners' events 4 / 5 (0x890EB0 -> 0x892AF0, 0x8934C0) add and take out a body whose
    // flag changed; entering the world (0x892AE0) and being enabled add it, leaving and being
    // disabled (0x8934B0) take it out
    void ccdChanged(Body& body, bool flagged);
    struct SerialLess {
        bool operator()(const Body* first, const Body* second) const;
    };

    const std::set<Body*, SerialLess>& ccdBodies() const { return ccdBodies_; }

    BroadPhase& broadPhase() { return broadphase_; }
    const BroadPhase& broadPhase() const { return broadphase_; }
    NarrowPhase& narrowPhase() { return narrowphase_; }
    IslandManager& islands() { return islands_; }

private:
    void collide();                 // 0x891610
    void solve(f32 dt);             // 0x891B50
    void dropContacts(Body& body);  // 0x8910B0
    void release(std::vector<std::unique_ptr<ContactRecord>>& records);  // 0x903310: unlinked, freed

    std::string name_;
    WorldDesc desc_;
    BroadPhase broadphase_;
    NarrowPhase narrowphase_;
    IslandManager islands_{desc_};
    std::vector<Entity*> entities_;
    std::vector<std::unique_ptr<Constraint>> constraints_;  // S+0x58
    std::set<Body*, SerialLess> ccdBodies_;                  // S+0x7C
    u32 stepCounter_ = 1;
    u32 state_ = 0;
};

}  // namespace LyN::MotionLibrary
