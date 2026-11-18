#include "Rabbids/Puppet/HumanPuppet.h"

#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"

#include "Rabbids/Library/Library.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"

// rabbids::HumanPuppet (the survivor's body: the base of the first-person and the third-person puppets): what it
// reads, copies and hands on to its other puppet (init, activation, actions, target, placement, weapon, viewports,
// the takeover of the puppet it replaces), the signal lists of its action kit (the actor's flags, the weapon's
// re-fire, the camera's death flag, the syringe prop) and the interaction frame's adjustment. Specified in
// docs/player.md, Objects and frame order, The survivor's puppets.

namespace Rabbids {

namespace {

// The object's control flag set at init (0x10072C50): active whatever the sectors
constexpr i32 kHumanControlAlwaysActive = 0x40000;

// The puppet kind of a slave puppet (the third person's)
constexpr int kHumanThirdPersonKind = 2;

// The views a puppet shows in: the four of a split screen (the other puppet gets the complement, 0x100726C0)
constexpr u32 kHumanAllViewsMask = 0xF;

// The low byte of the steering's control bits that a takeover copies from the old puppet (0x1027E610)
constexpr u32 kHumanControlBitsLowByte = 0xFFu;

// OBJ_MDFGet's component class: the object's action kit (the syringe prop's)
constexpr i64 kHumanActionKitClass = 0xF;

// The interaction frame's actions (HumanPuppetFPS 0x10076000 / HumanPuppetThird 0x1007EBA0): kit actions
constexpr i32 kHumanActionJumpOver = 0xE8;       // Interaction_JumpOver: the obstacle's generic 0x1000004
constexpr i32 kHumanActionSerumTake = 0x123;     // the serum's extraction: the generic 0x100002F's kit action
constexpr i32 kHumanActionSerumSuccess = 0x124;  // ... its success (generic 0x1000030)
constexpr i32 kHumanActionSerumFailure = 0x125;  // ... its failure (generic 0x1000031)
constexpr f32 kHumanJumpOverSetback = 0.3333f;   // the jump-over stands this far back, of the target's Y unit
constexpr f32 kHumanNoDirection = 1e-07f;        // a horizontal direction shorter than this is none

// Bones: the action's reference bone (SnapBox1; the root translation the loot's animation carries) and the hand
// the syringe prop is linked to (0x10072040)
constexpr u32 kHumanSnapBox1Bone = 0x9BD6CFAB;
constexpr u32 kHumanRightProp1Bone = 0x9820BF06;

// The action kit's signal lists the puppet reads (0x10071D10), by their number in hex and in decimal
constexpr i64 kHumanSignalListHeld = 0x1772;           // 6002: sets the actor's +0xE4F
constexpr i64 kHumanSignalListWeaponHidden = 0x3F5;    // 1013: sets the actor's +0xE58
constexpr i64 kHumanSignalListWeaponAway = 0x3F4;      // 1012: lowers the weapon (0x100E5A40)
constexpr i64 kHumanSignalListAutoRefire = 0x177D;     // 6013: the end of the shot action's chambering
constexpr i64 kHumanSignalListCameraDeath = 0xFA1;     // 4001: the camera's death flag
constexpr i64 kHumanSignalListSyringeAction = 0x177B;  // 6011: the syringe's action
constexpr i64 kHumanSignalListSyringeShown = 0x1774;   // 6004: the syringe's visibility

}  // namespace

void HumanPuppet::interactionFrameAdjust(Gear::Mat4& frame, i32 action, i32 lootAction) const {
    // HumanPuppetFPS 0x10076000 / HumanPuppetThird 0x1007EBA0. Most actions stand one
    // target-Y unit back; 0xE8 uses 0.3333. Loot uses the animation's root translation
    // length and faces the target from the puppet's current position.
    Gear::Vec3 offset{frame.m[4], frame.m[5], frame.m[6]};
    if (action == kHumanActionJumpOver) {
        offset = offset * kHumanJumpOverSetback;
    } else if (action == kHumanActionSerumTake || action == kHumanActionSerumSuccess ||
               action == kHumanActionSerumFailure || action == lootAction || action == lootAction + 1) {
        Gear::Mat4 rootSample;
        actionBone(kHumanSnapBox1Bone, lootAction, 0, 0.0f, rootSample);
        const f32 length = std::sqrt(rootSample.m[12] * rootSample.m[12] + rootSample.m[13] * rootSample.m[13] +
                                     rootSample.m[14] * rootSample.m[14]);
        const Gear::Vec3 puppetPosition = position();
        Gear::Vec3 direction{frame.m[12] - puppetPosition.x, frame.m[13] - puppetPosition.y, 0.0f};

        if (std::fabs(direction.x) > kHumanNoDirection || std::fabs(direction.y) > kHumanNoDirection) {
            direction = direction * (1.0f / std::sqrt(direction.x * direction.x + direction.y * direction.y));
            Gear::Vec3 axes[3];
            frameRows(direction, {frame.m[8], frame.m[9], frame.m[10]}, axes);

            // 0x10300440 copies the rotation, preserving the target translation.
            for (int i = 0; i < 3; ++i) {
                frame.m[i * 4] = axes[i].x;
                frame.m[i * 4 + 1] = axes[i].y;
                frame.m[i * 4 + 2] = axes[i].z;
                frame.m[i * 4 + 3] = 0.0f;
            }

            frame.m[15] = 1.0f;
            offset = direction * length;
        }
    }

    frame.m[12] -= offset.x;
    frame.m[13] -= offset.y;
    frame.m[14] -= offset.z;
}

void HumanPuppet::humanFieldsRead(const reflx::View& humanBase) {
    Tuning tuning(humanBase, "rabbids::HumanPuppet");
    m_SlavePuppetTemplate = tuning.readKey("m_SlavePuppetTemplate");
    m_BackpackTemplate = tuning.readKey("m_BackpackTemplate");
    m_SyringeTemplate = tuning.readKey("m_SyringeTemplate");
    m_HammerTemplate = tuning.readKey("m_HammerTemplate");
}

void HumanPuppet::humanInit() {
    // 0x10072C50 (after 0x10263C20, the base's init)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    ai.OBJ_ControlSet(object, kHumanControlAlwaysActive, 0);
    if (ai.OBJ_IsDuplicated(object) == 0) return;

    ai::EngineInterface& engine = *g_ai_EngineInterface;
    if (OBJ* slaveTemplate = engine.objectGet(m_SlavePuppetTemplate)) {
        // The slave puppet (none in the survivors' data): copied at the object's position, applied
        // and rendered right after it, its puppet the other one, of kind 2. [I] Its vt+0xDC(1)
        // (0x10072530: the slave's DYN and steering flags) isn't mirrored: never reached
        Gear::Vec3 position;
        ai.OBJ_PosGet(object, &position);
        slave_ = ai.OBJ_DuplicatePosSet(slaveTemplate, &position);
        if (slave_) {
            ai.OBJ_ApplyRankSet(slave_, ai.OBJ_ApplyRankGet(object) + 1);
            ai.OBJ_RenderRankSet(slave_, ai.OBJ_ApplyRankGet(object) + 1);
            other_ = instanceOf<HumanPuppet>(slave_);  // 0x10049530
            if (other_) other_->kind_ = kHumanThirdPersonKind;
        }
    }

    // The campaign's copies (the game flags' bit 6 clear: [I] the versus modes aren't mirrored, T18)
    if (OBJ* backpackTemplate = engine.objectGet(m_BackpackTemplate)) backpack_ = ai.OBJ_Duplicate(backpackTemplate);

    if (OBJ* syringeTemplate = engine.objectGet(m_SyringeTemplate)) {
        syringe_ = ai.OBJ_Duplicate(syringeTemplate);
        if (syringe_) syringe_->controlRenderSet(false);  // vt+0x74(0)
    }

    if (OBJ* hammerTemplate = engine.objectGet(m_HammerTemplate)) {
        hammer_ = ai.OBJ_Duplicate(hammerTemplate);
        if (hammer_) hammer_->controlRenderSet(false);
    }

    syringeShown_ = false;
    keepSyringeShown_ = false;
    syringeLink_ = -1;
}

void HumanPuppet::controlSet(bool apply, bool render) {
    // 0x10071BF0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    ai.OBJ_ControlApplySet(object, apply ? 1 : 0);
    ai.OBJ_ControlRenderSet(object, render ? 1 : 0);
    if (syringe_ && syringe_->controlRenderGet() != render)  // vt+0x70
        syringe_->controlRenderSet(syringeShown_ && render);
    if (other_) other_->controlSet(apply, render);

    // 0x10278EB0
    Shape_Manager* shapeManager = object ? instanceOf<Shape_Manager>(object) : nullptr;
    if (shapeManager) shapeManager->partsControlSet(apply, render);
}

Puppet* HumanPuppet::puppetOfKind(int kind) {
    // 0x10072400
    if (kind != 0 && kind != kind_) return other_ ? other_->puppetOfKind(kind) : nullptr;
    return this;
}

void HumanPuppet::otherSet(HumanPuppet* other) {
    // 0x100725C0. [I] The other's vt+0xDC (0x10072530) isn't mirrored: SetupPuppets links one only
    // for a view of each kind at once (the split screen), never in the campaign
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (other) {
        slave_ = other->object;
        ai.OBJ_ApplyRankSet(slave_, ai.OBJ_ApplyRankGet(object) + 1);
        other_ = other;
        return;
    }

    slave_ = nullptr;
    other_ = nullptr;
}

void HumanPuppet::playAction(i32 action, bool keepFollowing, bool flagsOutlast, i32 flags) {
    // 0x10072320 (the two flags are PuppetActions' b1 and b2: +0xF5, +0xF6)
    actions_.play(action, keepFollowing, flagsOutlast, flags);
    if (other_) other_->playAction(action, keepFollowing, flagsOutlast, flags);
}

void HumanPuppet::stopAction(i32 action) {
    // 0x10072350
    actions_.stop(action);
    if (other_) other_->stopAction(action);
}

void HumanPuppet::place(const SteeringTarget& command) {
    // 0x10072BF0
    placeObject(command);
    if (other_) other_->place(command);
}

void HumanPuppet::weaponSet(Weapon_Entity* weapon) {
    // 0x10072C20
    Puppet::weaponSet(weapon);
    if (other_) other_->weaponSet(weapon);
}

void HumanPuppet::targetSet(const SteeringTarget& target) {
    // 0x10072770
    target_ = target;
    if (!other_) return;

    SteeringTarget otherTarget = target;  // 0x100719C0
    const Gear::Vec3 otherPosition = other_->object->posGet(), ownPosition = object->posGet();
    otherTarget.delta = {ownPosition.x - otherPosition.x, ownPosition.y - otherPosition.y,
                         ownPosition.z - otherPosition.z};
    other_->targetSet(otherTarget);
}

bool HumanPuppet::signalNow(i64 list) const {
    // 0x10071CC0: not in the update it took over in (+0x2F4), nor without a kit (+0xE4)
    if (const AIManager* manager = AIManager::instance(); manager && takenOver_ == manager->updates()) return false;
    if (!actions_.kit()) return false;
    return g_AIFunctionTable->ACT_CurNumSignalsGet(actions_.kit(), list) > 0;
}

PlayableActor* HumanPuppet::playableActor() const {
    Entity* entity = actor_ ? actor_->playableGet() : nullptr;
    return static_cast<PlayableActor*>(entity);
}

void HumanPuppet::humanSignals() {
    // 0x10071D10: the base's (0x10271420), then the lists
    signalsPlay();

    // +0xE4F of the actor's playable actor: signal list 6002 (0x1772) live now, set or cleared every
    // update; +0xE58 takes list 1013 (0x3F5) the same way (the actor's update hides the weapon in
    // hand while it's set, PlayableActor::weaponRenderFollow)
    if (PlayableActor* held = playableActor()) {
        held->heldSet(signalNow(kHumanSignalListHeld));
        held->weaponHiddenSet(signalNow(kHumanSignalListWeaponHidden));
    }

    autoRefireSignals();
    cameraSignals();

    if (signalNow(kHumanSignalListWeaponAway)) {
        if (PlayableActor* actor = playableActor()) actor->lowerWeapon(-1.0f);  // 0x100E5A40
    }

    syringeSignals();
}

void HumanPuppet::autoRefireSignals() {
    // 0x10071D10's part: with the actor's weapon in hand armed for the re-fire (+0x4B8, +0x4B9) and
    // its attack action playing (0x100E0690), signal list 6013 live (the end of the shot action's
    // chambering: the pump's, the bolt's) disarms it
    PlayableActor* playable = playableActor();
    Weapon_Entity* weapon = playable ? playable->weaponInHand() : nullptr;
    if (!weapon || !playable->attackActionPlaying()) return;
    if (weapon->autoRefireReady()) weapon->autoRefireSignal(signalNow(kHumanSignalListAutoRefire));  // vt+0x64
}

void HumanPuppet::cameraSignals() {
    // 0x10071D10: list 4001's count on the action kit (+0xE4), then with the actor's playable actor
    // (vt+0xAC -> vt+0x12C) and its player's camera (0x100723A0: the player's +0x38 slots, the
    // camera's class; the actor's +0xBC4 here, the same camera), each signal with flag 1 sets the
    // camera's death flag to its id being non-zero (0x10191E10)
    MDF* kit = actions_.kit();
    if (!kit) return;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const i64 signalCount = ai.ACT_CurNumSignalsGet(kit, kHumanSignalListCameraDeath);
    PlayableActor* playable = playableActor();
    CAM_PlayableActorCamera* camera = playable ? playable->camera() : nullptr;

    if (!camera) return;
    for (i64 i = 0; i < signalCount; i++) {
        if (ai.ACT_CurSignalFlagsGet(kit, kHumanSignalListCameraDeath, i) & 1)
            camera->deadSet(ai.ACT_CurSignalIdIdGet(kit, kHumanSignalListCameraDeath, i) != 0);
    }
}

void HumanPuppet::syringeSignals() {
    // 0x10071D10: the first nonnegative action in list 6011, visibility from list 6004.
    MDF* kit = actions_.kit();
    if (!syringe_ || !kit) return;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    i32 action = -1;
    const i64 signalCount = ai.ACT_CurNumSignalsGet(kit, kHumanSignalListSyringeAction);

    for (i64 i = 0; i < signalCount && action < 0; i++)
        action = i32(ai.ACT_CurSignalIdIdGet(kit, kHumanSignalListSyringeAction, i));
    syringeSet(ai.ACT_CurNumSignalsGet(kit, kHumanSignalListSyringeShown) > 0, action);
}

void HumanPuppet::syringeHoldSet(bool hold) {
    for (HumanPuppet* puppet = this; puppet; puppet = puppet->other_) puppet->keepSyringeShown_ = hold;
}

void HumanPuppet::syringeSet(bool show, i32 action) {
    // 0x10072040: show on RightProp1, turning the identity about Y and then X by -pi/2.
    if (!show) {
        if (!syringeShown_ || keepSyringeShown_) return;
        syringeShown_ = false;
        if (!syringe_) return;
        syringe_->controlApplySet(false);
        syringe_->controlRenderSet(false);
        boneUnlink(syringeLink_);

        return;
    }

    if (!syringeShown_) {
        syringeShown_ = true;
        if (!syringe_) return;
        syringe_->controlApplySet(true);
        syringe_->controlRenderSet(true);

        Gear::Mat4 grip = Gear::Mat4::identity();
        grip.at(0, 0) = grip.at(1, 1) = grip.at(2, 2) = 0.0f;
        grip.at(2, 0) = grip.at(0, 1) = grip.at(1, 2) = 1.0f;
        syringeLink_ = boneLink(syringe_, kHumanRightProp1Bone, &grip);

        if (MDF* kit = g_AIFunctionTable->OBJ_MDFGet(syringe_, kHumanActionKitClass, 0))
            g_AIFunctionTable->ACT_CurSet(kit, 0, 0);
    }

    if (syringe_ && action >= 0) {
        const ai::AIFunctionTable& ai = *g_AIFunctionTable;
        MDF* kit = ai.OBJ_MDFGet(syringe_, kHumanActionKitClass, 0);
        if (kit && ai.ACT_CurGet(kit) != action) ai.ACT_CurSet(kit, action, 0);
    }
}

void HumanPuppet::viewportSet(u32 value, u32 mask) {
    // 0x100726C0
    viewportMask_ = (viewportMask_ & ~mask) | (value & mask);
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    ai.OBJ_SetViewportVisibility(object, viewportMask_, ~viewportMask_);
    if (syringe_) ai.OBJ_SetViewportVisibility(syringe_, viewportMask_, ~viewportMask_);  // vt+0x1BC
    if (other_) other_->viewportSet(value ^ kHumanAllViewsMask, mask);
}

void HumanPuppet::stateFrom(Puppet& oldPuppet) {
    // 0x10072850
    Puppet::stateFrom(oldPuppet);  // +0x1E0..+0x1EC
    kitMerge();                    // vt+0x194 -> vt+0x190

    auto* old = dynamic_cast<HumanPuppet*>(&oldPuppet);
    if (!old) return;  // (the actor's puppets are both survivors)

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const f32 oldPitch = old->pitch();          // vt+0x104
    const Gear::Vec3 oldUp = old->lookUp();  // vt+0x100

    lookSet(old->look(), oldUp, oldPitch);  // vt+0xFC, vt+0x108

    // vt+0x1C8 with vt+0x1CC's value: the 0 vt+0x1CC's call left on the stack is the time
    viewModeSet(old->viewMode(), 0.0f);
    old->humanEffectsReset();  // vt+0x1C4
    if (syringe_) {
        syringeHoldSet(old->keepSyringeShown_);
        syringeSet(old->syringeShown_, -1);
    }

    targetSet(old->target());  // vt+0x110
    setGait(old->gait());      // vt+0x90 (0x100DF6B0: itself) -> vt+0x1A4, then vt+0x1A0
    if (sharedLib::SoftCol* ownSoftCol = softColGet()) {
        if (const sharedLib::SoftCol* oldSoftCol = old->softColGet())
            ownSoftCol->excludedCopy(*oldSoftCol);  // vt+0xE0's +0x10
    }

    // `old`'s hammer (vt+0x1C0) hidden while it renders (vt+0x70, vt+0x74(0)) and its link (+0x2F8)
    // undone (0x102722D0)
    if (OBJ* oldHammer = old->hammer_; oldHammer && oldHammer->controlRenderGet()) {
        oldHammer->controlRenderSet(false);
        old->hammerUnlink();
    }

    if (dyn_ && old->dyn_) {
        Gear::Vec3 value;
        ai.DYN_SpeedGet(old->dyn_, &value);
        ai.DYN_SpeedSet(dyn_, &value);
        ai.DYN_TractionGet(old->dyn_, &value);
        ai.DYN_TractionSet(dyn_, &value);
        ai.DYN_FrictionGet(old->dyn_, &value);
        ai.DYN_FrictionSet(dyn_, &value);
    }

    // 0x102725E0: its uncollidables taken out of its DYN and forgotten. (The copy of `old`'s that
    // follows walks this puppet's count, 0 by then, so none is added: docs/known-bugs.md #113)
    unColClear();

    // 0x1027E610: the steering's state; the control bits' low byte
    Steering& steering = steeringMutable();
    const Steering& oldSteering = old->steeringMutable();
    steering.copyFrom(oldSteering);
    steering.controlBits =
        (steering.controlBits & ~kHumanControlBitsLowByte) | (oldSteering.controlBits & kHumanControlBitsLowByte);

    categorySet(old->categoryCurrent());  // vt+0x120 with `old`'s +0x130
    stopAction(actions_.action());        // vt+0x12C(+0xE8)
    actionTakeOver(*old);                 // 0x10272E80
    old->actionsCancel();                 // vt+0x130 (0x10072300)

    // +0x2F4 = DAT_1038D7B4 +0x34
    if (const AIManager* manager = AIManager::instance()) takenOver_ = manager->updates();
}

void HumanPuppet::setMatrix(const Gear::Mat4& matrix) {
    object->matrixSetM44(&matrix);
    const Gear::Vec3 position{matrix.at(0, 3), matrix.at(1, 3), matrix.at(2, 3)};
    g_AIFunctionTable->OBJ_PosSetCut(object, &position);  // placed, not moved: the DYN sweeps from here next time
}

void HumanPuppet::stopDyn() {
    const Gear::Vec3 zero{};
    if (dyn_) g_AIFunctionTable->DYN_SpeedSet(dyn_, &zero);
}

void HumanPuppet::hammerUnlink() {
    // 0x102722D0(+0x2F8)
    boneUnlink(hammerLink_);
}

const HumanPuppetFPS* HumanPuppet::puppetOfType(int kind) const {
    return dynamic_cast<const HumanPuppetFPS*>(const_cast<HumanPuppet*>(this)->puppetOfKind(kind));
}

}  // namespace Rabbids
