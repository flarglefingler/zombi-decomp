#include "Rabbids/Behaviours/ActionBehaviours.h"

#include <cmath>

#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Bunnies/BaseEnemy_Puppet.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/Entity/EntityCommand.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Math/Matrix.h"

// The behaviours that play an action on their actor's puppet.
//   BehaviourAction        plays an action or a generic action on the actor's puppet when asked, plays it again when
//                          the behaviour is entered and stops it when it exits (the base of the hit behaviours, the
//                          arms and others)
//   BehaviourPairedAction  slot 0x3D: two actors start a generic action together; each waits for the other, plays it
//                          and moves toward the frame where its reference bone meets the partner's (align, below)
// Was: behaviour_action.cpp (BehaviourAction), behaviour_paired_action.cpp (BehaviourPairedAction).
// Docs: docs/player.md, Behaviours; docs/gameplay/zombies.md 4.4 (the grab-bite's paired actions).
// The paired action's alignment is floating point on the DLL's own operation order: this file is built without
// contracting a multiply and an add (-ffp-contract=off), and the pragmas inside keep that with the code they cover.
namespace Rabbids {

Puppet* BehaviourAction::puppet() const { return owner_ ? owner_->puppet() : nullptr; }

void BehaviourAction::play(i32 action, bool b1, bool b2) {
    // 0x1000EBC0
    action_ = action;
    b1_ = b1;
    b2_ = b2;
    if (action == -1) return;

    Puppet* actorPuppet = puppet();
    if (!actorPuppet) return;

    actorPuppet->playAction(action, b1, b2, 0);  // 0x1025BF60
    kitAction_ = actorPuppet->actions().kitAction();
}

void BehaviourAction::playGeneric(i32 generic, bool b1, bool b2) {
    // 0x1000EC20
    generic_ = generic;
    b1_ = b1;
    b2_ = b2;
    if (generic == -1) return;

    Puppet* actorPuppet = puppet();
    if (!actorPuppet) return;

    actorPuppet->playGenericAction(generic, b1, b2, 0);  // 0x1025BF90
    kitAction_ = actorPuppet->actions().kitAction();
}

void BehaviourAction::enter(bool) {
    // 0x1000E600
    Puppet* actorPuppet = puppet();
    if (!actorPuppet) return;

    if (action_ == -1) {
        if (generic_ != -1) {
            actorPuppet->stopAction(actorPuppet->actions().action());  // 0x1025BFC0
            playGeneric(generic_, b1_, b2_);
        }
    } else {
        actorPuppet->stopAction(actorPuppet->actions().action());
        play(action_, b1_, b2_);
    }

    // (+0x14, a sound played again through the puppet, 0x10274E90: none of the mirrored
    // behaviours carry one)
    (void)sound_;
}

void BehaviourAction::exit(bool) {
    // 0x1000E720
    if (b2_) return;

    Puppet* actorPuppet = puppet();
    if (!actorPuppet) return;

    if (action_ != -1)
        actorPuppet->stopAction(action_);  // 0x1025BFC0
    else if (generic_ != -1)
        actorPuppet->stopGenericAction(generic_);  // 0x1025BFE0
}

namespace {

constexpr Gear::Vec3 kUp{0.0f, 0.0f, 1.0f};  // DAT_1035C0E8

// The reference bones by +0x58 (the paired action's reference 0, 1, 2, 3)
constexpr u32 kReferenceBones[4] = {0x9BD6CFAB, 0x02DF9E11, 0x75D8AE87, 0x9D9EEAFF};

// The signal lists that steer the alignment (0x1025EC20), asked of the puppets
// List 8000, on either puppet: both sides' modes turn off
constexpr i32 kSignalAlignOff = 0x1F40;

// List 8001: tilt to the ground under the puppet
constexpr i32 kSignalGroundTilt = 0x1F41;

// List 8002, on either puppet: no tilt by the slope between the two actors
constexpr i32 kSignalNoSlopeTilt = 0x1F42;

// What the actors do while paired (0x10091A60, 0x10101880)
constexpr i32 kFollowModePuppet = 2;  // +0x1A4: the puppet drives the actor

// The alignment's thresholds and speed
// How close the two references' Y and Z axes must be to count as facing the same way (near3)
constexpr f32 kFacingTolerance = 0.01f;

// The actors closer than this (flat distance) keep their facing
constexpr f32 kMinFacingDistance = 0.1f;

// The slope between the two actors' positions needs more than this flat length squared (x² + y²)
constexpr f32 kMinSlopeLengthSquared = 0.001f;

// 0x10091EB0: the turn and the move toward the frame, per second
constexpr f32 kPlacementRate = 8.0f;

Gear::Vec3 row(const Gear::Mat4& matrix, int rowIndex) {
    return {matrix.m[rowIndex * 4], matrix.m[rowIndex * 4 + 1], matrix.m[rowIndex * 4 + 2]};
}

void rowSet(Gear::Mat4& matrix, int rowIndex, Gear::Vec3 value) {
    matrix.m[rowIndex * 4] = value.x;
    matrix.m[rowIndex * 4 + 1] = value.y;
    matrix.m[rowIndex * 4 + 2] = value.z;
}

// 0x10012A20: every component within 1e-7 of 0
bool nullVec(Gear::Vec3 vec) {
    return std::fabs(vec.x) <= 1e-07f && std::fabs(vec.y) <= 1e-07f && std::fabs(vec.z) <= 1e-07f;
}

// vec × up, the DLL's operation order
Gear::Vec3 crossUp(Gear::Vec3 vec) {
    return {vec.y * kUp.z - vec.z * kUp.y, vec.z * kUp.x - vec.x * kUp.z, vec.x * kUp.y - vec.y * kUp.x};
}

// The axis normalised, (y² + x²) + z² as the DLL sums it
Gear::Vec3 unit(Gear::Vec3 axis) {
    const f32 inverseLength = 1.0f / std::sqrt((axis.y * axis.y + axis.x * axis.x) + axis.z * axis.z);
    return {inverseLength * axis.x, inverseLength * axis.y, inverseLength * axis.z};
}

// 0x1025EC20's first step for each matrix: turned about its position so that its Z is up
void upright(Gear::Mat4& matrix) {
#pragma clang fp contract(off)
    const Gear::Vec3 zAxis = row(matrix, 2);
    const Gear::Vec3 turnAxis = crossUp(zAxis);
    if (nullVec(turnAxis)) return;

    const Gear::Vec3 unitAxis = unit(turnAxis);
    const f32 angle = signedAngle(zAxis, kUp, unitAxis);  // 0x10300540
    matrix = mulRows(matrix, rotationAbout(row(matrix, 3), unitAxis, angle));  // 0x102FF610, 0x10012790
}

// The tilt 0x1025EC20's modes 4 and 5 end with: about the ground's normal under the puppet
// (signal list 8001) or, without signal list 8002, by the slope from `from` to `to` (`bySlope`); false
// when there's none
bool tilt(const Puppet& ground, bool bySlope, Gear::Vec3 from, Gear::Vec3 to, Gear::Vec3& axis, f32& angle) {
#pragma clang fp contract(off)
    Gear::Vec3 groundNormal, groundSpeed;
    if (ground.signalNow(kSignalGroundTilt) && ground.groundContact(groundNormal, groundSpeed)) {  // 0x10272740
        const Gear::Vec3 normalCross = crossUp(groundNormal);
        if (!nullVec(normalCross)) {
            axis = unit(normalCross);
            angle = -signedAngle(groundNormal, kUp, axis);
            return true;
        }
    }

    if (!bySlope) return false;

    const Gear::Vec3 delta{to.x - from.x, to.y - from.y, to.z - from.z};
    const Gear::Vec3 flatDelta{delta.x, delta.y, 0.0f};
    if (!(delta.y * delta.y + delta.x * delta.x > kMinSlopeLengthSquared)) return false;

    const Gear::Vec3 slopeCross{delta.y * kUp.z - delta.z * kUp.y, delta.z * kUp.x - delta.x * kUp.z, 0.0f};
    if (nullVec(slopeCross)) return false;

    const f32 inverseLength = 1.0f / std::sqrt(slopeCross.y * slopeCross.y + slopeCross.x * slopeCross.x);
    axis = {slopeCross.x * inverseLength, slopeCross.y * inverseLength, inverseLength * 0.0f};
    angle = signedAngle(flatDelta, delta, axis);

    return true;
}

}  // namespace

void BehaviourPairedAction::configure(i32 generic, const Entity* partner, u32 update, i32 reference, i32 align,
                                      bool done, const Gear::Mat4& fixedFrame, f32 verticalScale) {
    // 0x100A3360 (+0x60..+0x9C the fixed alignment frame; +0xA4 = 1, 1, 1 by default)
    generic_ = generic;
    partner_ = partner ? g_AIFunctionTable->OBJ_ObjRefGet(partner->object) : nullptr;
    update_ = update;
    reference_ = reference;
    align_ = align;
    done_ = done;
    fixedFrame_ = fixedFrame;
    verticalScale_ = verticalScale;
}

i32 BehaviourPairedAction::pairedUpdate(bool abort, bool player, void (*hook)(void*)) {
    // 0x10091A60 / 0x10101880
    i32 result = kRunning;
    auto* partner = dynamic_cast<Actor*>(entityOfRef(partner_));  // 0x10090330
    if (!partner) return kFailed;

    Puppet* ownPuppet = owner_->puppet();
    switch (state_) {
        case kWaiting: {
            // The player's side also waits while its start update (+0x54) is -1
            if (player && update_ == u32(-1)) break;

            // (ours, co-op: a partnerless side plays at once, partnerlessSet)
            if (!partnerless_) {
                const AIManager* aiManager = AIManager::instance();
                const u32 currentUpdate = aiManager ? aiManager->updates() : 0;  // DAT_1038D7B4 +0x34
                if (currentUpdate != update_) break;

                const BehaviourRecord* partnerRecord =
                    partner->behaviours().first(kBehaviourId);  // 0x1025D940, 0x100A4620
                const auto* partnerPaired =
                    partnerRecord ? dynamic_cast<const BehaviourPairedAction*>(partnerRecord->behaviour.get())
                                  : nullptr;

                if (!partnerPaired || partnerPaired->update_ != currentUpdate) break;
            }

            if (ownPuppet) {
                ownPuppet->playGenericAction(generic_, false, false, 0);  // 0x1025BF90(generic, 0, 0)
                owner_->followModeSet(kFollowModePuppet);  // +0x1A4
                ownPuppet->updateDelegateSet(this, hook);  // 0x10090BA0(this, the hook)
            }

            state_ = kPlaying;
            break;
        }
        case kPlaying:
            if (ownPuppet && !ownPuppet->actions().genericDone(generic_)) break;  // 0x1025BEA0 (true without a puppet)
            state_ = kPlayed;
            [[fallthrough]];
        case kPlayed:
            if (done_) result = kDone;
            break;
        default:
            break;
    }

    // In states 1 and 2, pass the paired action's vertical root-motion scale to the steering.
    if (state_ == kPlaying || state_ == kPlayed) {
        if (auto* human = dynamic_cast<HumanPuppet*>(ownPuppet))
            human->steeringMutable().rootMotionVerticalScaleSet(verticalScale_);
        if (auto* enemy = dynamic_cast<BaseEnemy_Puppet*>(ownPuppet))
            enemy->steeringMutable().rootMotionVerticalScaleSet(verticalScale_);
    }

    return abort ? kAborted : result;
}

bool BehaviourPairedAction::reference(Gear::Mat4& out) const {
    // 0x10091530 / 0x100F66D0
#pragma clang fp contract(off)
    const Puppet* ownPuppet = owner_ ? owner_->puppet() : nullptr;
    if (!ownPuppet) return false;

    const i32 action = ownPuppet->genericLookup(generic_);  // 0x100D14C0 (−1 without a map, +0x218)
    if (action < 0) return false;

    const f32 duration = ownPuppet->actionDuration(action);  // 0x102731E0
    const f32 ratio = ownPuppet->actions().nodeRatio(action);  // 0x10273260
    const f32 actionTime = ratio * duration;

    if (u32(reference_) < 4)
        ownPuppet->actionBone(kReferenceBones[reference_], action, 0, actionTime, out);  // 0x10273050
    return true;
}

bool BehaviourPairedAction::align() {
    // 0x1025EC20
#pragma clang fp contract(off)
    const AIManager* aiManager = AIManager::instance();
    const bool late = update_ + 1u < (aiManager ? aiManager->updates() : 0u);
    auto* partner = dynamic_cast<Actor*>(entityOfRef(partner_));
    Puppet* ownPuppet = owner_->puppet();

    // A co-op passage grab runs one half on each machine. The passage
    // supplies a shared frame, so each half can align its own reference bone
    // without a behaviour record on the other machine's replica.
    if (partnerless_ && align_ == kAlignFixedFrame) {
        if (!late || !ownPuppet || generic_ != ownPuppet->actions().generic()) return false;
        if (ownPuppet->signalNow(kSignalAlignOff)) {
            align_ = kAlignOff;
            return false;
        }
        frame_ = fixedFrame_;
        return true;
    }

    if (!ownPuppet || !partner) return false;
    Puppet* partnerPuppet = partner->puppet();
    if (!partnerPuppet || !late) return false;

    // (the DLL reads the first 0x3D record's behaviour without a null check: a partner without one
    // never meets this here)
    BehaviourRecord* partnerRecord = partner->behavioursMutable().first(kBehaviourId);
    auto* partnerPaired =
        partnerRecord ? dynamic_cast<BehaviourPairedAction*>(partnerRecord->behaviour.get()) : nullptr;
    if (!partnerPaired) return false;

    // Both still ask for their generic actions (0x100966E0: the puppet's +0x21C)
    if (generic_ != ownPuppet->actions().generic() || partnerPaired->generic_ != partnerPuppet->actions().generic())
        return false;
    if (ownPuppet->signalNow(kSignalAlignOff) || partnerPuppet->signalNow(kSignalAlignOff)) {
        align_ = kAlignOff;
        partnerPaired->align_ = kAlignOff;
    }

    Gear::Mat4 ownReference;
    Gear::Mat4 partnerReference;
    if (!reference(ownReference) || !partnerPaired->reference(partnerReference) || align_ == kAlignOff) return false;
    Gear::Mat4 ownMatrix = ownPuppet->matrix(),
               partnerMatrix = partnerPuppet->matrix();  // the objects' (vt+0x1C -> vt+0x3C)
    upright(ownMatrix);
    upright(partnerMatrix);
    const Gear::Mat4 ownReferenceWorld = mulRows(ownReference, ownMatrix);
    Gear::Mat4 partnerReferenceWorld = mulRows(partnerReference, partnerMatrix);
    switch (align_) {
        case kAlignPartnerReference:
            frame_ = partnerReferenceWorld;
            return true;
        case kAlignOwnReference:
            frame_ = ownReferenceWorld;
            return true;
        case kAlignHalfway: {
            Gear::Mat4 halfway = matrixSlerp(ownReferenceWorld, partnerReferenceWorld, 0.5f);  // 0x102FEFB0

            // 0x10042BF0: the translations halfway
            const Gear::Vec3 ownPosition = row(ownReferenceWorld, 3);
            const Gear::Vec3 partnerPosition = row(partnerReferenceWorld, 3);
            rowSet(halfway, 3,
                   {(partnerPosition.x - ownPosition.x) * 0.5f + ownPosition.x,
                    (partnerPosition.y - ownPosition.y) * 0.5f + ownPosition.y,
                    (partnerPosition.z - ownPosition.z) * 0.5f + ownPosition.z});
            frame_ = halfway;

            return true;
        }
        case kAlignPartnerFaced: {
            if (!near3(row(ownReferenceWorld, 1), row(partnerReferenceWorld, 1), kFacingTolerance) ||
                !near3(row(ownReferenceWorld, 2), row(partnerReferenceWorld, 2), kFacingTolerance)) {
                const Gear::Vec3 ownPosition = row(ownMatrix, 3);
                const Gear::Vec3 partnerPosition = row(partnerMatrix, 3);
                const f32 dx = ownPosition.x - partnerPosition.x;
                const f32 dy = ownPosition.y - partnerPosition.y;
                const f32 length = std::sqrt(dy * dy + dx * dx);

                if (length > kMinFacingDistance) {
                    const f32 inverseLength = 1.0f / length;
                    const Gear::Vec3 direction{inverseLength * dx, inverseLength * dy, inverseLength * 0.0f};
                    const Gear::Vec3 ownForward = row(ownMatrix, 1);
                    const Gear::Vec3 ownReferenceForward = row(ownReferenceWorld, 1);
                    const Gear::Vec3 partnerReferenceForward = row(partnerReferenceWorld, 1);
                    bool turn =
                        0.0f > (ownForward.y * direction.y + ownForward.x * direction.x) + ownForward.z * direction.z;

                    if (!turn)
                        turn = 0.0f > (partnerReferenceForward.y * ownReferenceForward.y +
                                       partnerReferenceForward.x * ownReferenceForward.x) +
                                          partnerReferenceForward.z * ownReferenceForward.z;
                    if (turn) {
                        // The partner's frame faced from it toward this one (0x102FF6F0 with its Z), its
                        // position kept, and its reference again
                        Gear::Vec3 rows[3];
                        frameRows(direction, row(partnerMatrix, 2), rows);
                        Gear::Mat4 facedFrame;
                        rowSet(facedFrame, 0, rows[0]);
                        rowSet(facedFrame, 1, rows[1]);
                        rowSet(facedFrame, 2, rows[2]);
                        rowSet(facedFrame, 3, partnerPosition);
                        partnerMatrix = facedFrame;
                        partnerReferenceWorld = mulRows(partnerReference, partnerMatrix);
                    }
                }
            }

            frame_ = partnerReferenceWorld;
            const bool noLift =
                !ownPuppet->signalNow(kSignalNoSlopeTilt) && !partnerPuppet->signalNow(kSignalNoSlopeTilt);
            Gear::Vec3 axis;
            f32 angle = 0.0f;

            if (tilt(*partnerPuppet, noLift, row(ownMatrix, 3), row(partnerMatrix, 3), axis, angle))
                frame_ = mulRows(frame_, rotationAbout(row(partnerMatrix, 3), axis, angle));
            return true;
        }
        case kAlignOwnFacing: {
            const Gear::Vec3 ownPosition = row(ownMatrix, 3);
            const Gear::Vec3 partnerPosition = row(partnerMatrix, 3);
            const f32 dx = partnerPosition.x - ownPosition.x;
            const f32 dy = partnerPosition.y - ownPosition.y;
            const f32 length = std::sqrt(dy * dy + dx * dx);
            bool face = false;
            Gear::Vec3 direction;

            if (length > kMinFacingDistance) {
                const f32 inverseLength = 1.0f / length;
                direction = {dx * inverseLength, dy * inverseLength, inverseLength * 0.0f};
                const Gear::Vec3 ownForward = row(ownMatrix, 1);
                face = (ownForward.y * direction.y + ownForward.x * direction.x) + ownForward.z * direction.z > 0.0f;
                if (!face) {
                    const Gear::Vec3 ownReferenceForward = row(ownReferenceWorld, 1);
                    const Gear::Vec3 partnerReferenceForward = row(partnerReferenceWorld, 1);
                    face = 0.0f > (partnerReferenceForward.y * ownReferenceForward.y +
                                   partnerReferenceForward.x * ownReferenceForward.x) +
                                      partnerReferenceForward.z * ownReferenceForward.z;
                }
            }

            if (face) {
                // The object turned to face the partner where it stands (0x102FF6F0 with its Z), with
                // its reference
                Gear::Vec3 rows[3];
                frameRows(direction, row(ownMatrix, 2), rows);
                Gear::Mat4 facedFrame;
                rowSet(facedFrame, 0, rows[0]);
                rowSet(facedFrame, 1, rows[1]);
                rowSet(facedFrame, 2, rows[2]);
                rowSet(facedFrame, 3, ownPosition);
                frame_ = mulRows(ownReference, facedFrame);
            } else {
                // The object as its reference would be on the partner's, its position kept
                Gear::Mat4 onPartnersReference =
                    mulRows(mulRows(ownMatrix, inverseRows(ownReferenceWorld)), partnerReferenceWorld);
                rowSet(onPartnersReference, 3, ownPosition);
                frame_ = mulRows(ownReference, onPartnersReference);
            }

            const bool noLift =
                !ownPuppet->signalNow(kSignalNoSlopeTilt) && !partnerPuppet->signalNow(kSignalNoSlopeTilt);
            Gear::Vec3 axis;
            f32 angle = 0.0f;

            if (tilt(*ownPuppet, noLift, row(ownMatrix, 3), row(partnerMatrix, 3), axis, angle))
                frame_ = mulRows(frame_, rotationAbout(row(ownMatrix, 3), axis, angle));
            return true;
        }
        case kAlignFixedFrame:
            frame_ = fixedFrame_;
            return true;  // +0x60
        default:
            return false;
    }
}

Gear::Mat4 BehaviourPairedAction::placement(Gear::Mat4& before) {
    // 0x10091EB0 / 0x101061E0 up to the new matrix
#pragma clang fp contract(off)
    Puppet* ownPuppet = owner_->puppet();
    Gear::Mat4 objectMatrix = ownPuppet->matrix();  // (+0x1C) vt+0x3C
    before = objectMatrix;
    if (!align()) return objectMatrix;  // vt+0x34

    const f32 dt = g_AIFunctionTable->TIME_GetDT();
    Gear::Mat4 target = frame_;  // 0x100914C0
    Gear::Mat4 referenceMatrix;

    if (!reference(referenceMatrix)) return objectMatrix;  // vt+0x38

    const Gear::Mat4 referenceWorld = mulRows(referenceMatrix, objectMatrix);  // the reference in the world
    const Gear::Mat4 objectInReference =
        mulRows(objectMatrix, inverseRows(referenceWorld));  // the object in the reference's frame
    const f32 step = dt * kPlacementRate;
    f32 moveFactor = 0.0f <= step ? step : 0.0f;

    if (1.0f - step < 0.0f) moveFactor = 1.0f;

    const Gear::Vec3 referencePosition = row(referenceWorld, 3);
    const Gear::Vec3 targetPosition = row(target, 3);
    const Gear::Vec3 newPosition{(targetPosition.x - referencePosition.x) * moveFactor + referencePosition.x,
                                 (targetPosition.y - referencePosition.y) * moveFactor + referencePosition.y,
                                 (targetPosition.z - referencePosition.z) * moveFactor + referencePosition.z};

    target = matrixSlerp(referenceWorld, target, step);  // 0x102FEFB0 (by the step itself)
    rowSet(target, 3, newPosition);

    return mulRows(objectInReference, target);
}

}  // namespace Rabbids
