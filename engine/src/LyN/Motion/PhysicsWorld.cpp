#include "Motion/PhysicsWorld.h"

#include <cmath>

#include "MotionLibrary/Body.h"
#include "Motion/MotionSetup/MtnEffector.h"
#include "Motion/MotionSetup/MotionSetupModifier.h"
#include "Motion/MotionSetup/MotionBody.h"
#include "Motion/PhysicsBody.h"
#include "Motion/PhysicsEntity.h"

// The MOTION layer's physics world and its manager (the declarations are in PhysicsWorld.h).
//   PhysicsWorld  the world's frame by its step mode (0x7317A0), the pre-frame, substep and post-frame passes over
//                 the lists (0x731070, 0x731140, 0x730FD0, 0x730AE0) and the disabled collision pairs (0x7307A0 ...).
//   Physics       the manager that makes the two worlds (0x645850) and steps them (0x647E00).
// Was: physics_world.cpp (PhysicsWorld), physics.cpp (Physics).
// Docs: docs/formats/motion.md 3.
// The world's step and post-frame mirror one exe routine each and stay whole: the file is built with
// -ffp-contract=off, and their float expressions keep the exe's shape.

namespace LyN::Motion {

namespace {

// The world's gravity (0, 0, -20), set by 0x7311B0 through vt+0x28
constexpr f32 kGravityZ = -20.0f;

Physics* g_instance = nullptr;  // DAT_00D327E8

}  // namespace

PhysicsWorld::PhysicsWorld(std::string name) : library_(std::move(name)) {
    // 0x7311B0 -> 0x7302E0 (+0xEC 2, +0xF0 0.02, +0xFC 3), then the gravity (vt+0x28)
    stepMode = kDefaultStepMode;
    library_.setGravity({0.0f, 0.0f, kGravityZ});
}

PhysicsWorld::~PhysicsWorld() = default;

void PhysicsWorld::step(f32 dt) {
    // 0x7317A0: only an enabled world, and not for a zero dt
    if (!(flags & kEnabledFlag) || dt == 0.0f) return;

    switch (stepMode) {
        case kStepModeFixedCount:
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
        case kStepModeFixedStepCarry: {
            dt = dt + remainder;
            const f32 fixedSteps = dt / fixedStep;
            f32 flooredSteps = f32(i32(fixedSteps));
            if (fixedSteps < 0.0f) flooredSteps = flooredSteps - 1.0f;
            const i32 roundedSteps = i32(std::nearbyint(flooredSteps));
            steps = roundedSteps == 0 ? 1 : u32(roundedSteps);
            if (maxSteps < steps) steps = maxSteps;
            substep = fixedStep;
            const f32 simulatedTime = f32(steps) * fixedStep;
            dt = dt - simulatedTime;
            remainder = 0.0f <= fixedStep - dt ? dt : fixedStep;
            preFrame_(simulatedTime);
            for (u32 i = 0; i < steps; i++) {
                preSubstep(substep);
                substep_(substep);
                postSubstep();
            }

            postFrame_(simulatedTime);
            break;
        }
        case kStepModeRounded:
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
        case kStepModeCeiling: {
            const f32 fixedSteps = dt / fixedStep;
            f32 ceiledSteps = f32(i32(fixedSteps));
            if (ceiledSteps != fixedSteps && 0.0f <= fixedSteps) ceiledSteps = ceiledSteps + 1.0f;
            const i32 roundedSteps = i32(std::nearbyint(ceiledSteps));
            steps = roundedSteps == 0 ? 1 : u32(roundedSteps);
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
    const size_t entityCount = preFrame.size();
    for (size_t i = 0; i < entityCount && i < preFrame.size(); i++) preFrame[i]->prePhysics(dt);
}

void PhysicsWorld::preSubstep(f32 substepDt) {
    // 0x731140: the buoyancy (0x79C6D0, Motion/PhysicsZones.cpp) of each body in a floating zone
    // (the list +0xAC, its count taken first)
    const size_t bodyCount = buoyancy.size();
    for (size_t i = 0; i < bodyCount && i < buoyancy.size(); i++) buoyancy[i]->applyBuoyancy(substepDt);
}

void PhysicsWorld::substep_(f32 substepDt) {
    // 0x731EE0 -> 0x877990
    library_.step(substepDt);
}

void PhysicsWorld::postSubstep() {
    // 0x730FD0: the substep's contacts gathered for the bodies with reports (0x799C50), then the
    // zones' overlaps (0x799DB0, list +0x6C)
    const size_t contactBodyCount = contactReports.size();
    for (size_t i = 0; i < contactBodyCount && i < contactReports.size(); i++) contactReports[i]->gatherContacts();

    const size_t overlapBodyCount = overlapReports.size();
    for (size_t i = 0; i < overlapBodyCount && i < overlapReports.size(); i++) overlapReports[i]->gatherOverlaps();
}

void PhysicsWorld::cancelEffectors(const Modifier& owner) {
    // 0x731560
    for (size_t i = effectors.size(); i-- > 0;)
        if (&effectors[i]->owner() == &owner) listRemove(effectors, effectors[i]);  // 0x7315F0
}

void PhysicsWorld::disablePair(PhysicsBody& bodyA, PhysicsBody& bodyB, bool recordPair) {
    // 0x7307A0
    auto ready = [](PhysicsBody& body) { return body.library().enabled() && body.collides() && body.entity().world(); };

    if (!ready(bodyA) || !ready(bodyB)) return;
    if (pairDisabled(bodyA, bodyB)) return;
    if (LyN::MotionLibrary::World* libraryWorld = bodyA.library().world())
        libraryWorld->broadPhase().exclude(bodyA.library(), bodyB.library());  // 0x8779F0

    // With the flag, a pair that is now excluded is recorded for the re-test (0x7302B0, 0x730A00)
    if (recordPair && pairDisabled(bodyA, bodyB)) listPair(bodyA, bodyB);
}

void PhysicsWorld::enablePair(PhysicsBody& bodyA, PhysicsBody& bodyB, bool recordPair) {
    // 0x731410: 0x877AF0, the library's broadphase letting the pair go (the world of `a`)
    if (LyN::MotionLibrary::World* libraryWorld = bodyA.library().world())
        libraryWorld->broadPhase().include(bodyA.library(), bodyB.library());

    // With the flag, the pair out of the list (0x731480)
    if (recordPair) unlistPair(bodyA, bodyB);
}

bool PhysicsWorld::listPair(PhysicsBody& bodyA, PhysicsBody& bodyB) {
    // 0x730A00: the pair appended unless the list holds {a, b} or {b, a}
    for (const DisabledPair& entry : disabledPairs_)
        if ((entry.a == &bodyA && entry.b == &bodyB) || (entry.a == &bodyB && entry.b == &bodyA)) return false;
    disabledPairs_.push_back({&bodyA, &bodyB});  // 0x731360

    return true;
}

bool PhysicsWorld::unlistPair(PhysicsBody& bodyA, PhysicsBody& bodyB) {
    // 0x731480: the first entry that is {a, b} or {b, a} erased, the rest kept in order (0x7252C0)
    for (auto it = disabledPairs_.begin(); it != disabledPairs_.end(); ++it) {
        if (!((it->a == &bodyA && it->b == &bodyB) || (it->a == &bodyB && it->b == &bodyA))) continue;
        disabledPairs_.erase(it);
        return true;
    }

    return false;
}

void PhysicsWorld::forgetPairsOf(const PhysicsEntity& entity) {
    std::erase_if(disabledPairs_, [&](const DisabledPair& entry) {
        return &entry.a->entity() == &entity || &entry.b->entity() == &entity;
    });
}

void PhysicsWorld::disablePairs(PhysicsBody& bodyA, PhysicsEntity& entityB, bool recordPair) {
    // 0x7308E0: b's bodies (vt+0x24, vt+0x28)
    const u32 bodyCount = entityB.bodyCountGet();
    for (u32 i = 0; i < bodyCount; i++)
        if (auto* otherBody = static_cast<PhysicsBody*>(entityB.bodyGet(i))) disablePair(bodyA, *otherBody, recordPair);
}

void PhysicsWorld::disablePairs(PhysicsEntity& entityA, PhysicsEntity& entityB, bool recordPair) {
    // 0x730950: a's bodies, each against b's
    const u32 bodyCountA = entityA.bodyCountGet();
    const u32 bodyCountB = entityB.bodyCountGet();
    for (u32 j = 0; j < bodyCountA; j++) {
        auto* bodyA = static_cast<PhysicsBody*>(entityA.bodyGet(j));
        for (u32 i = 0; i < bodyCountB; i++)
            if (auto* bodyB = static_cast<PhysicsBody*>(entityB.bodyGet(i)); bodyA && bodyB)
                disablePair(*bodyA, *bodyB, recordPair);
    }
}

bool PhysicsWorld::pairDisabled(PhysicsBody& bodyA, PhysicsBody& bodyB) const {
    // 0x731240 -> 0x877AB0
    LyN::MotionLibrary::World* libraryWorld = bodyA.library().world();
    return libraryWorld && libraryWorld->broadPhase().excluded(bodyA.library(), bodyB.library());
}

void PhysicsWorld::postFrame_(f32 dt) {
    // 0x730AE0, in this order.
    // 1: the floating zones' exits (0x79D6C0, the list +0x9C)
    size_t listSize = floating.size();
    for (size_t i = 0; i < listSize && i < floating.size(); i++) floating[i]->floatingZoneExits();

    // 2: the overlap reports (0x799780)
    listSize = overlapReports.size();
    for (size_t i = 0; i < listSize && i < overlapReports.size(); i++) overlapReports[i]->makeOverlapReports();

    // 3: the contact reports (0x7995B0)
    listSize = contactReports.size();
    for (size_t i = 0; i < listSize && i < contactReports.size(); i++) contactReports[i]->makeContactReports();

    // 4: the pending effectors, last to first (0x7A1200)
    for (size_t i = effectors.size(); i-- > 0;)
        if (i < effectors.size()) effectors[i]->update(dt);

    // 5: the evolutions, last to first (0x742030)
    for (size_t i = evolutions.size(); i-- > 0;)
        if (i < evolutions.size()) evolutions[i]->updateEvolution(dt);

    // 6: the repulsive zones (0x79D7D0)
    listSize = repulsive.size();
    for (size_t i = 0; i < listSize && i < repulsive.size(); i++) repulsive[i]->updateRepulsiveZone();

    // 7: the door zones (0x79ECB0)
    listSize = door.size();
    for (size_t i = 0; i < listSize && i < door.size(); i++) door[i]->updateDoorZone(dt);

    // 8: the floating zones (0x79D140)
    listSize = floating.size();
    for (size_t i = 0; i < listSize && i < floating.size(); i++) floating[i]->updateFloatingZone();

    // 9: the write-back (+0x1C: each entity's MTN modifier, entity vt+4, 0x752260)
    listSize = postFrame.size();
    for (size_t i = 0; i < listSize && i < postFrame.size(); i++)
        if (Modifier* modifier = postFrame[i]->owner) modifier->writeBack();

    // 10, 11: contact analysis (0x72F470) and its sounds (0x72FCF0)
    listSize = analysis.size();
    for (size_t i = 0; i < listSize && i < analysis.size(); i++) analysis[i]->analyzeContacts(dt);

    listSize = sounds.size();
    for (size_t i = 0; i < listSize && i < sounds.size(); i++) sounds[i]->contactSounds();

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

Physics::Physics() {
    // 0x645850
    auto mainWorld = std::make_unique<PhysicsWorld>("Physics Main World");
    mainWorld->flags = PhysicsWorld::kEnabledFlag;
    mainWorld->stepMode = PhysicsWorld::kStepModeFixedCount;
    mainWorld->maxSteps = kMainWorldMaxSteps;
    worlds_.push_back(std::move(mainWorld));

    auto zdeWorld = std::make_unique<PhysicsWorld>("Physics Zde World");
    zdeWorld->flags = PhysicsWorld::kEnabledFlag;
    zdeWorld->stepMode = PhysicsWorld::kStepModeFixedCount;
    zdeWorld->maxSteps = kZdeWorldMaxSteps;
    zdeWorld->library().desc().velocityIterations = kZdeWorldVelocityIterations;  // 0x877BF0
    worlds_.push_back(std::move(zdeWorld));
}

Physics::~Physics() {
    if (g_instance == this) g_instance = nullptr;
}

Physics* Physics::instance() { return g_instance; }
void Physics::setInstance(Physics* physics) { g_instance = physics; }

f32 Physics::stepDt(f32 frameDt) const {
    // 0x645620
    if (maxDt_ <= 0.0f || frameDt <= maxDt_) return frameDt;
    return maxDt_;
}

void Physics::update(f32 frameDt) {
    // 0x647E00(1)
    if (paused) return;
    const f32 dt = stepDt(frameDt);
    const size_t worldTotal = worlds_.size();
    for (size_t i = 0; i < worldTotal; i++) worlds_[i]->step(dt);
    frame_++;
    time_ = time_ + dt;
}

}  // namespace LyN::Motion
