#include "Tools/Physics/motion_drop.h"

#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>

#include "BigFile/Archive.h"
#include "Gear/Logging/Log.h"
#include "K3D/Scene.h"
#include "MotionLibrary/Body.h"
#include "MotionLibrary/Collision/contact_record.h"
#include "MotionLibrary/Solver/island.h"
#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/MotWorld.h"
#include "Motion/MotionSetup/MotionSetupModifier.h"
#include "Motion/MotionSetup/MotionBody.h"
#include "Motion/physics.h"
#include "Motion/physics_body.h"
#include "Motion/physics_entity.h"
#include "Motion/physics_world.h"
#include "Math/matrix.h"
#include "Gear/Logging/DebugSwitches.h"

namespace Host::Tools {

namespace {

u32 points(const LyN::MotionLibrary::Body& b) {
    u32 n = 0;
    for (const LyN::MotionLibrary::ContactRecord* r : b.records)
        for (const auto& s : r->manifolds)
            if (s.manifold->flags & LyN::MotionLibrary::Manifold::Active) n += s.manifold->count;

    return n;
}

void row(const char* name, const LyN::MotionLibrary::RigidBody& b) {
    const LyN::MotionLibrary::Transform& t = b.transform();
    std::printf(" | %s z %.6f vz %.6f state %u pts %u", name, t.t.z, b.linearVelocity.z, b.sleepState(), points(b));
    if (Gear::switchGet("ZD_DROP_DEBUG"))
        std::printf(" v (%.4f %.4f) w (%.4f %.4f %.4f) timer %.3f flags %02X thr %.2f %.2f %.2f", b.linearVelocity.x,
                    b.linearVelocity.y, b.angularVelocity.x, b.angularVelocity.y, b.angularVelocity.z, b.sleepTimer,
                    b.flags6E, b.sleepThresholds[0], b.sleepThresholds[1], b.sleepThresholds[2]);
}

}  // namespace

void motionDrop(const LyN::BigFile::Library& lib, const std::vector<LyN::K3D::SceneMotionObject>& objects, u32 key,
                Gear::Vec3 drop, int frames, f32 dt) {
    LyN::Motion::Physics physics;
    LyN::Motion::Physics* previous = LyN::Motion::Physics::instance();
    LyN::Motion::Physics::setInstance(&physics);
    std::vector<std::unique_ptr<LyN::Motion::Modifier>> modifiers;
    for (const LyN::K3D::SceneMotionObject& o : objects) {
        try {
            modifiers.push_back(LyN::Motion::Modifier::level(lib, o.mtnKey, o.objectKey, o.transform));
        } catch (const Gear::LoadError& e) {
            LOG_WARN("motion: %08X of %s: %s", o.mtnKey, lib.nameOf(o.objectKey).c_str(), e.what());
        }
    }

    // The ragdoll's file twice as a level component at the identity, the hips (0) of the first and
    // the right thigh (1) of the second kept (the others disabled: so their joints stay out of the
    // islands, the two bodies apart), made physical and placed
    std::unique_ptr<LyN::Motion::Modifier> ragdoll = LyN::Motion::Modifier::level(lib, key, 0, Gear::Mat4{});
    std::unique_ptr<LyN::Motion::Modifier> second = LyN::Motion::Modifier::level(lib, key, 0, Gear::Mat4{});
    LyN::Motion::PhysicsEntity& entity = *ragdoll->entity();
    LyN::Motion::PhysicsEntity& other = *second->entity();

    for (size_t i = 0; i < entity.bodyCount(); i++) {
        if (i != 0) entity.body(i).setEnabled(false);
        if (i != 1) other.body(i).setEnabled(false);
    }

    LyN::Motion::PhysicsBody& hips = entity.body(0);
    LyN::Motion::PhysicsBody& thigh = other.body(1);
    for (LyN::Motion::PhysicsBody* b : {&hips, &thigh}) b->setKeyframed(false);
    Gear::Mat4 at;
    at.m[12] = drop.x, at.m[13] = drop.y, at.m[14] = drop.z + 1.0f;
    hips.setMatrix(at);
    at.m[12] = drop.x + 1.0f;
    thigh.setMatrix(at);
    for (LyN::Motion::PhysicsBody* b : {&hips, &thigh}) {
        b->setLinearVelocity({0, 0, 0}, true);
        b->setAngularVelocity({0, 0, 0}, true);
    }

    LyN::MotionLibrary::World& world = physics.world(0).library();
    const auto& h = static_cast<const LyN::MotionLibrary::RigidBody&>(hips.library());
    const auto& t = static_cast<const LyN::MotionLibrary::RigidBody&>(thigh.library());

    std::printf(
        "%zu MOTION components; dropped at (%.3f, %.3f, %.3f) + 1 m: hips (sphere) and thigh (capsule) at x + 1\n",
        modifiers.size(), drop.x, drop.y, drop.z);
    std::printf("hips mass %g, thigh mass %g; steps of %g s\n", h.mass(), t.mass(), dt * 0.5f);
    int quiet = -1;
    for (int f = 0; f < frames; f++) {
        for (int sub = 0; sub < 2; sub++) {
            world.step(dt * 0.5f);
            std::printf("frame %d.%d", f, sub);
            row("hips", h);
            row("thigh", t);
            std::printf("\n");
        }

        if (quiet < 0 && h.sleepState() == 2 && t.sleepState() == 2) quiet = 2;
        if (quiet >= 0 && quiet-- == 0) break;
    }

    second.reset();
    ragdoll.reset();
    modifiers.clear();
    LyN::Motion::Physics::setInstance(previous);
}

}  // namespace Host::Tools
