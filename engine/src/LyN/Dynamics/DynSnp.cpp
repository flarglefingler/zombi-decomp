// DynSnp (source): the DYN's sweep-and-prune reference, transcribed from ZOMBI.exe: its making and suspending by the
// modifier's apply (0x74DA40), its box from the shapes (0x74D4E0), its freeing (0x74DE10). The DYN holds one reference
// in the world's manager (the modifier's +0x2C); the manager's pairs of it are the COBs the DYN sweeps against
// (Dyn::collideCandidates, 0x7B8F60). Built with -ffp-contract=off like the exe's scalar SSE.
// Specified by docs/formats/sweep_and_prune.md and docs/formats/physics.md (the candidates).
#include "CollisionObject/COB.h"
#include "Dynamics/Dyn.h"
#include "SweepAndPrune/BodyBoxes.h"
#include "SweepAndPrune/Body.h"
#include "SweepAndPrune/Manager.h"

namespace LyN::Dynamics {

namespace {

// The box of a DYN with no shape (0x74D4E0): a hundred either way; and what a box of shapes starts from before the
// shapes' boxes are taken in (an inside-out box of the same size)
constexpr f32 kEmptyBoxHalf = 100.0f;

// A COB's modifier flag: 2 is applied (the instance's mdfFlags)
constexpr u32 kModifierApplied = 2;

}  // namespace

// The DYN's body: the reference's owner and anchor (SweepAndPrune/Body.h)
class Dyn::SnpBody final : public LyN::SweepAndPrune::Body {
public:
    explicit SnpBody(Dyn& dyn) : dyn_(dyn) {}

    void boxUpdate() override { dyn_.snpBoxUpdate(); }  // 0x74DFC0 -> 0x74D4E0
    u32 modifierType() const override { return LyN::SweepAndPrune::kModifierDyn; }
    Gear::Vec3 position() const override { return dyn_.snpTransform().t; }
    Gear::Vec3 oldPosition() const override { return dyn_.snpOldTransform().t; }

    // The manager the reference is in, held so that it outlives the world it was made for
    std::shared_ptr<LyN::SweepAndPrune::Manager> held;

private:
    Dyn& dyn_;
};

Dyn::~Dyn() { snpRelease(); }

void Dyn::snpMatrixSourceSet(std::function<LyN::Math::TrMatrix()> source) { snp_.matrixSource = std::move(source); }

LyN::Math::TrMatrix Dyn::snpTransform() const {
    // The object's transform now: the one the apply is moving, the object's own between applies (the pointer 0xB7FCC0
    // links), or what the last apply left
    if (owner_) return owner_->cur;
    if (snp_.matrixSource) return snp_.matrixSource();
    return lastTransform_;
}

LyN::Math::TrMatrix Dyn::snpOldTransform() const {
    // 0x633B20: the old transform, the current one while the object keeps none
    if (owner_) return owner_->old;
    if (hasOld_) return old_;
    return snpTransform();
}

void Dyn::snpBind(const LyN::CollisionObject::World* world) {
    // The reference lives in the world's manager: a DYN that meets another world (the level changed) leaves the
    // old manager and joins the new
    if (!world || !world->snp) return;

    if (!snp_.body) snp_.body = std::make_shared<SnpBody>(*this);
    if (snp_.body->held == world->snp) return;

    if (snp_.body->held && snp_.body->manager) snp_.body->manager->bodyDestroy(*snp_.body);
    snp_.body->reference = nullptr;
    snp_.body->manager = nullptr;
    snp_.body->changed = false;
    snp_.body->held = world->snp;
    snp_.body->manager = world->snp.get();
}

void Dyn::snpEnsure(const LyN::CollisionObject::World* world) {
    // A DYN no owner applies makes its reference at its first apply
    snpBind(world);
    if (snp_.body && snp_.body->manager && !snp_.body->reference && !snp_.suspended) {
        snp_.body->manager->bodyApply(*snp_.body, true);
    }
}

void Dyn::snpApply(const LyN::CollisionObject::World* world, bool applies) {
    // 0x74DA40: the reference made, linked and boxed; or, when the DYN stops applying, suspended
    snp_.suspended = !applies;
    if (!applies) {
        if (snp_.body && snp_.body->manager && snp_.body->reference) snp_.body->manager->bodyApply(*snp_.body, false);
        return;
    }

    snpBind(world);
    if (snp_.body && snp_.body->manager) snp_.body->manager->bodyApply(*snp_.body, true);
}

void Dyn::snpRelease() {
    // 0x74DE10: BB66D0(reference, 1); the object leaves the world's changed list
    if (!snp_.body) return;

    if (snp_.body->manager) snp_.body->manager->bodyDestroy(*snp_.body);
    snp_.body.reset();
}

void Dyn::snpChanged() {
    // 0x60CE30: the matrix of the object was set
    if (snp_.body && snp_.body->manager && snp_.body->reference) snp_.body->manager->bodyChanged(*snp_.body);
}

void Dyn::snpBoxUpdate() {
    // 0x74D4E0: the box of the shapes, each through the owner's transform: a sphere, a box or an ellipsoid (0xB755C0,
    // 0xB76AE0, 0xBBA200), the lowest low corner and the highest high corner kept (a hundred either way with no shape);
    // then the reference takes it and is queued
    if (!snp_.body || !snp_.body->manager) return;

    const LyN::Math::TrMatrix transform = snpTransform();
    LyN::SweepAndPrune::BoxWords box{};
    f32* low = &box[3];
    f32* high = &box[6];

    if (zdms_.empty()) {
        for (u32 axis = 0; axis < 3; axis++) {
            low[axis] = -kEmptyBoxHalf;
            high[axis] = kEmptyBoxHalf;
        }
    } else {
        for (u32 axis = 0; axis < 3; axis++) {
            low[axis] = kEmptyBoxHalf;
            high[axis] = -kEmptyBoxHalf;
        }

        for (const Zdm& shape : zdms_) {
            const bool scaleRadius = (shape.flags & Zdm::kFlagRadiusUnscaled) == 0;
            LyN::SweepAndPrune::BoxWords shapeBox{};
            if (shape.type == Zdm::kSphere) {
                shapeBox = LyN::SweepAndPrune::sphereBox(shape.center, shape.radius, transform, scaleRadius);
            } else if (shape.type == Zdm::kBox) {
                shapeBox = LyN::SweepAndPrune::boxTurned(shape.min, shape.max, transform);
            } else if (shape.type == Zdm::kEllipsoid) {
                shapeBox = LyN::SweepAndPrune::ellipsoidBox(shape.center, shape.radii, transform, scaleRadius);
            }

            for (u32 axis = 0; axis < 3; axis++) {
                if (high[axis] < shapeBox[6 + axis]) high[axis] = shapeBox[6 + axis];
                if (shapeBox[3 + axis] < low[axis]) low[axis] = shapeBox[3 + axis];
            }
        }
    }

    snp_.body->manager->boxSet(*snp_.body, box.data());
}

// 0x7B8F60: the COBs the DYN's sweep-and-prune reference is paired with. The changed bodies take their boxes again
// (0x60FF40), the queue of references is served (0xB85B00), and the pairs of the DYN's reference are read in their order.
void Dyn::collideCandidates(Owner& owner, bool prePass, u32 iteration, u32& colFlags) {
    if (!snp_.body || !snp_.body->reference) return;

    LyN::SweepAndPrune::Manager& manager = *snp_.body->manager;
    manager.bodiesUpdate();
    manager.flush();
    if (!snp_.body->reference) return;

    const std::vector<LyN::SweepAndPrune::Reference*>& pairs = snp_.body->reference->pairs();
    for (size_t index = 0; index < pairs.size(); index++) {
        const LyN::SweepAndPrune::Reference& pair = *pairs[index];

        // The pair filter: a reference that isn't suspended, whose body is a collision object that is not this
        // DYN's own, applies and has an active object (0x602FE0), is of type 0, whose object isn't in the DYN's list
        // (DYN_UnColAdd, 0x74F610); the father's COB only from the second pass
        if (pair.flags() & LyN::SweepAndPrune::referenceFlag::kSuspended) continue;

        const auto* body = static_cast<const LyN::SweepAndPrune::Body*>(pair.anchor());
        if (!body || body->modifierType() != LyN::SweepAndPrune::kModifierCollisionObject) continue;

        const auto* instance = static_cast<const LyN::CollisionObject::Instance*>(body);
        if (!instance->active || !(instance->cob.mdfFlags & kModifierApplied) || instance->cob.type != 0 ||
            unCol(instance->objectKey)) {
            continue;
        }

        if (objects_ && objects_->isOwn(*instance)) continue;
        if (objects_ && !objects_->inRange(*instance)) continue;
        if (objects_ && objects_->isFather(*instance) && (prePass || iteration == 0)) continue;
        collideCob(owner, *instance, prePass, colFlags);
    }
}

}  // namespace LyN::Dynamics
