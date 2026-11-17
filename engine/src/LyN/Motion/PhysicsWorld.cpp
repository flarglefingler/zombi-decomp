#include "Motion/PhysicsWorld.h"

#include <cmath>

#include "MotionLibrary/Body.h"
#include "Motion/MotionSetup/effector.h"
#include "Motion/MotionSetup/MotionSetupModifier.h"
#include "Motion/MotionSetup/MotionBody.h"
#include "Motion/PhysicsBody.h"
#include "Motion/PhysicsEntity.h"

// PhysicsWorld (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   physics_world.cpp                 (no class of its own)
//   physics.cpp                        (no class of its own)

namespace LyN::Motion {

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
        default:
            break;
    }
}

void PhysicsWorld::preFrame_(f32 dt) {
    // 0x731070: each entity of the list (its count taken first): an MTN's drive (0x7521D0), a ZDE's
    // (0x75E4E0, zde::Modifier::prePhysics)
    const size_t n = preFrame.size();
    for (size_t i = 0; i < n && i < preFrame.size(); i++) preFrame[i]->prePhysics(dt);
}

void PhysicsWorld::preSubstep(f32 h) {
    // 0x731140: the buoyancy (0x79C6D0, Motion/PhysicsZones.cpp) of each body in a floating zone
    // (the list +0xAC, its count taken first)
    const size_t n = buoyancy.size();
    for (size_t i = 0; i < n && i < buoyancy.size(); i++) buoyancy[i]->applyBuoyancy(h);
}

void PhysicsWorld::substep_(f32 h) {
    // 0x731EE0 -> 0x877990
    library_.step(h);
}

void PhysicsWorld::postSubstep() {
    // 0x730FD0: the substep's contacts gathered for the bodies with reports (0x799C50), then the
    // zones' overlaps (0x799DB0, list +0x6C)
    const size_t n = contactReports.size();
    for (size_t i = 0; i < n && i < contactReports.size(); i++) contactReports[i]->gatherContacts();
    const size_t m = overlapReports.size();
    for (size_t i = 0; i < m && i < overlapReports.size(); i++) overlapReports[i]->gatherOverlaps();
}

void PhysicsWorld::cancelEffectors(const Modifier& owner) {
    // 0x731560
    for (size_t i = effectors.size(); i-- > 0;)
        if (&effectors[i]->owner() == &owner) listRemove(effectors, effectors[i]);  // 0x7315F0
}

void PhysicsWorld::disablePair(PhysicsBody& a, PhysicsBody& b, bool flag) {
    // 0x7307A0
    auto ready = [](PhysicsBody& x) { return x.library().enabled() && x.collides() && x.entity().world(); };
    if (!ready(a) || !ready(b)) return;
    if (pairDisabled(a, b)) return;
    if (LyN::MotionLibrary::World* w = a.library().world())
        w->broadPhase().exclude(a.library(), b.library());  // 0x8779F0

    // With the flag, a pair that is now excluded is recorded for the re-test (0x7302B0, 0x730A00)
    if (flag && pairDisabled(a, b)) listPair(a, b);
}

void PhysicsWorld::enablePair(PhysicsBody& a, PhysicsBody& b, bool flag) {
    // 0x731410: 0x877AF0, the library's broadphase letting the pair go (the world of `a`)
    if (LyN::MotionLibrary::World* w = a.library().world()) w->broadPhase().include(a.library(), b.library());

    // With the flag, the pair out of the list (0x731480)
    if (flag) unlistPair(a, b);
}

bool PhysicsWorld::listPair(PhysicsBody& a, PhysicsBody& b) {
    // 0x730A00: the pair appended unless the list holds {a, b} or {b, a}
    for (const DisabledPair& p : disabledPairs_)
        if ((p.a == &a && p.b == &b) || (p.a == &b && p.b == &a)) return false;
    disabledPairs_.push_back({&a, &b});  // 0x731360

    return true;
}

bool PhysicsWorld::unlistPair(PhysicsBody& a, PhysicsBody& b) {
    // 0x731480: the first entry that is {a, b} or {b, a} erased, the rest kept in order (0x7252C0)
    for (auto it = disabledPairs_.begin(); it != disabledPairs_.end(); ++it) {
        if (!((it->a == &a && it->b == &b) || (it->a == &b && it->b == &a))) continue;
        disabledPairs_.erase(it);
        return true;
    }

    return false;
}

void PhysicsWorld::forgetPairsOf(const PhysicsEntity& entity) {
    std::erase_if(disabledPairs_,
                  [&](const DisabledPair& p) { return &p.a->entity() == &entity || &p.b->entity() == &entity; });
}

void PhysicsWorld::disablePairs(PhysicsBody& a, PhysicsEntity& b, bool flag) {
    // 0x7308E0: b's bodies (vt+0x24, vt+0x28)
    const u32 n = b.bodyCountGet();
    for (u32 i = 0; i < n; i++)
        if (auto* bb = static_cast<PhysicsBody*>(b.bodyGet(i))) disablePair(a, *bb, flag);
}

void PhysicsWorld::disablePairs(PhysicsEntity& a, PhysicsEntity& b, bool flag) {
    // 0x730950: a's bodies, each against b's
    const u32 na = a.bodyCountGet();
    const u32 nb = b.bodyCountGet();
    for (u32 j = 0; j < na; j++) {
        auto* ab = static_cast<PhysicsBody*>(a.bodyGet(j));
        for (u32 i = 0; i < nb; i++)
            if (auto* bb = static_cast<PhysicsBody*>(b.bodyGet(i)); ab && bb) disablePair(*ab, *bb, flag);
    }
}

bool PhysicsWorld::pairDisabled(PhysicsBody& a, PhysicsBody& b) const {
    // 0x731240 -> 0x877AB0
    LyN::MotionLibrary::World* w = a.library().world();
    return w && w->broadPhase().excluded(a.library(), b.library());
}

void PhysicsWorld::postFrame_(f32 dt) {
    // 0x730AE0, in this order.
    // 1: the floating zones' exits (0x79D6C0, the list +0x9C)
    size_t n = floating.size();
    for (size_t i = 0; i < n && i < floating.size(); i++) floating[i]->floatingZoneExits();

    // 2: the overlap reports (0x799780)
    n = overlapReports.size();
    for (size_t i = 0; i < n && i < overlapReports.size(); i++) overlapReports[i]->makeOverlapReports();

    // 3: the contact reports (0x7995B0)
    n = contactReports.size();
    for (size_t i = 0; i < n && i < contactReports.size(); i++) contactReports[i]->makeContactReports();

    // 4: the pending effectors, last to first (0x7A1200)
    for (size_t i = effectors.size(); i-- > 0;)
        if (i < effectors.size()) effectors[i]->update(dt);

    // 5: the evolutions, last to first (0x742030)
    for (size_t i = evolutions.size(); i-- > 0;)
        if (i < evolutions.size()) evolutions[i]->updateEvolution(dt);

    // 6: the repulsive zones (0x79D7D0)
    n = repulsive.size();
    for (size_t i = 0; i < n && i < repulsive.size(); i++) repulsive[i]->updateRepulsiveZone();

    // 7: the door zones (0x79ECB0)
    n = door.size();
    for (size_t i = 0; i < n && i < door.size(); i++) door[i]->updateDoorZone(dt);

    // 8: the floating zones (0x79D140)
    n = floating.size();
    for (size_t i = 0; i < n && i < floating.size(); i++) floating[i]->updateFloatingZone();

    // 9: the write-back (+0x1C: each entity's MTN modifier, entity vt+4, 0x752260)
    n = postFrame.size();
    for (size_t i = 0; i < n && i < postFrame.size(); i++)
        if (Modifier* m = postFrame[i]->owner) m->writeBack();

    // 10, 11: contact analysis (0x72F470) and its sounds (0x72FCF0)
    n = analysis.size();
    for (size_t i = 0; i < n && i < analysis.size(); i++) analysis[i]->analyzeContacts(dt);
    n = sounds.size();
    for (size_t i = 0; i < n && i < sounds.size(); i++) sounds[i]->contactSounds();

    // 12: the disabled pairs' re-test, last to first (0x72A600 on each pair's first body: the pair let
    // go when its box no longer meets the other body)
    for (size_t i = disabledPairs_.size(); i-- > 0;)
        if (i < disabledPairs_.size()) {
            const DisabledPair pair = disabledPairs_[i];
            pair.a->enableWhenApart(*pair.b);
        }

    // 13: extraction, last to first (0x730200)
    for (size_t i = extraction.size(); i-- > 0;)
        if (i < extraction.size()) extraction[i]->extractPeriodically(dt);
}

namespace {

Physics* g_instance = nullptr;  // DAT_00D327E8

}  // namespace

Physics::Physics() {
    // 0x645850
    auto main = std::make_unique<PhysicsWorld>("Physics Main World");
    main->flags = 1;
    main->stepMode = 0;
    main->maxSteps = 2;
    worlds_.push_back(std::move(main));
    auto zde = std::make_unique<PhysicsWorld>("Physics Zde World");
    zde->flags = 1;
    zde->stepMode = 0;
    zde->maxSteps = 1;
    zde->library().desc().velocityIterations = 1;  // 0x877BF0
    worlds_.push_back(std::move(zde));
}

Physics::~Physics() {
    if (g_instance == this) g_instance = nullptr;
}

Physics* Physics::instance() { return g_instance; }
void Physics::setInstance(Physics* p) { g_instance = p; }

f32 Physics::stepDt(f32 frameDt) const {
    // 0x645620
    if (maxDt_ <= 0.0f || frameDt <= maxDt_) return frameDt;
    return maxDt_;
}

void Physics::update(f32 frameDt) {
    // 0x647E00(1)
    if (paused) return;
    const f32 dt = stepDt(frameDt);
    const size_t n = worlds_.size();
    for (size_t i = 0; i < n; i++) worlds_[i]->step(dt);
    frame_++;
    time_ = time_ + dt;
}

}  // namespace LyN::Motion
