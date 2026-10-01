#include "motion/physics_world.h"

#include <cmath>

#include "motion/physics_entity.h"

namespace motion {

PhysicsWorld::PhysicsWorld(std::string name) : library_(std::move(name)) {
    // 0x7311B0 -> 0x7302E0 (+0xEC 2, +0xF0 0.02, +0xFC 3), then the gravity (vt+0x28)
    stepMode = 2;
    library_.setGravity({0.0f, 0.0f, -20.0f});
}

PhysicsWorld::~PhysicsWorld() = default;

void PhysicsWorld::step(f32 dt) {
    // 0x7317A0: only an enabled world, and not for a zero dt
    if (!(flags & 1) || dt == 0.0f) return;
    switch (stepMode) {
        case 0:
            steps = maxSteps;
            substep = dt / f32(steps);
            preFrame_(dt);
            for (u32 i = 0; i < steps; i++) {
                preSubstep(substep);
                substep_(substep);
                postSubstep();
            }
            postFrame_(dt);
            break;
        case 1: {
            dt = dt + remainder;
            const f32 f = dt / fixedStep;
            f32 n = f32(i32(f));
            if (f < 0.0f) n = n - 1.0f;
            const i32 k = i32(std::nearbyint(n));
            steps = k == 0 ? 1 : u32(k);
            if (maxSteps < steps) steps = maxSteps;
            substep = fixedStep;
            const f32 done = f32(steps) * fixedStep;
            dt = dt - done;
            remainder = 0.0f <= fixedStep - dt ? dt : fixedStep;
            preFrame_(done);
            for (u32 i = 0; i < steps; i++) {
                preSubstep(substep);
                substep_(substep);
                postSubstep();
            }
            postFrame_(done);
            break;
        }
        case 2:
            steps = u32(i32(std::nearbyint(dt / fixedStep)) + 1);
            if (maxSteps < steps) steps = maxSteps;
            substep = dt / f32(steps);
            preFrame_(dt);
            for (u32 i = 0; i < steps; i++) {
                preSubstep(substep);
                substep_(substep);
                postSubstep();
            }
            postFrame_(dt);
            break;
        case 3: {
            const f32 f = dt / fixedStep;
            f32 n = f32(i32(f));
            if (n != f && 0.0f <= f) n = n + 1.0f;
            const i32 k = i32(std::nearbyint(n));
            steps = k == 0 ? 1 : u32(k);
            if (maxSteps < steps) steps = maxSteps;
            if (steps == 1) {
                substep = dt;
                preFrame_(dt);
                preSubstep(substep);
                substep_(substep);
                postSubstep();
                postFrame_(dt);
            } else {
                substep = fixedStep;
                preFrame_(dt);
                remainder = dt;
                for (u32 i = 0; i < steps - 1; i++) {
                    preSubstep(substep);
                    substep_(substep);
                    postSubstep();
                    remainder = remainder - substep;
                }
                if (1e-7f < remainder) {
                    preSubstep(remainder);
                    substep_(remainder);
                    postSubstep();
                }
                postFrame_(dt);
            }
            break;
        }
        default: break;
    }
}

void PhysicsWorld::preFrame_(f32 dt) {
    // 0x731070: each entity of the list (its count taken first): an MTN's drive (0x7521D0); a ZDE's
    // (0x75E4E0) has no entity here (zde/world.h)
    const size_t n = preFrame.size();
    for (size_t i = 0; i < n && i < preFrame.size(); i++) preFrame[i]->prePhysics(dt);
}

void PhysicsWorld::preSubstep(f32 h) {
    // 0x731140: buoyancy (0x79C6D0) for the bodies in a floating zone. [I] Not implemented: the
    // floating zones are the props' package (docs/formats/motion.md 11)
    (void)h;
}

void PhysicsWorld::substep_(f32 h) {
    // 0x731EE0 -> 0x877990
    library_.step(h);
}

void PhysicsWorld::postSubstep() {
    // 0x730FD0: the substep's contacts gathered for the bodies with reports (0x799C50) and the
    // zones' overlaps (0x799DB0). [I] Not implemented: the contact reports come with the engine's
    // ragdoll (docs/formats/motion.md 11, package 4)
}

void PhysicsWorld::postFrame_(f32 dt) {
    // 0x730AE0, in this order: floating-zone exits, overlap reports, contact reports, effectors,
    // evolutions, repulsive, door and floating zones, the write-back (+0x1C, 0x752260), contact
    // analysis, contact sounds, the disabled pairs, extraction. [I] Not implemented yet: the
    // write-back, effectors, evolutions, reports and analysis are the engine's ragdoll's package
    // (4), the zones the props' (6); nothing here changes a body or a skeleton until then
    (void)dt;
}

}  // namespace motion
