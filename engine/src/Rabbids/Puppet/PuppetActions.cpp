#include "Rabbids/Puppet/PuppetActions.h"

#include <vector>

#include "Rabbids/Puppet/ActionMaps.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Library/MsvcRuntime.h"

// The action state of rabbids::Puppet: the action asked for and the one on the kit's node, the request that sets
// it, the end callback, the generic actions and the tree variables the first-person puppet weighs the current
// action with. Specified in docs/formats/animation.md 5 (the variables: 5.3).

namespace Rabbids {

namespace {

constexpr i64 kActionKit = 15;         // OBJ_MDFGet's component class
constexpr i64 kNodeAction = 2;         // ACT_NodeAdd's node type
constexpr f32 kFrozenSpeed = 0.0001f;  // 0x38D1B717: the speed when the wanted action isn't in the kit

// Custom bit 0x80 of an action's item 0 marks it as a variation of the action before it (0x10272CB0)
constexpr i64 kVariationCustomBit = 0x80;

// The tree variables of the current action (0x1007A8A0, docs/formats/animation.md 5.3): at most six, each at least
// kMinimumTreeWeight so that no mix weight is ever 0
constexpr size_t kMaxTreeVariables = 6;
constexpr f32 kMinimumTreeWeight = 0.01f;

// The speeds (m/s) from which the slow and fast walks blend: ratio(speed, start, the steering's maximum)
constexpr f32 kWalkBlendStartSpeed = 0.5f;   // Weapon_Move, Water_Move, Backpack_Lift_Move
constexpr f32 kSlowBlendStartSpeed = 0.2f;   // IronSight_Move, Crouch_Move
constexpr f32 kBreathlessBlendFloor = 0.5f;  // Weapon_Move: the stamina curve's weight is at least this

// The current actions that have tree variables (the kit's action ids)
constexpr i32 kWeightActionWeaponMove = 38;           // Weapon_Move
constexpr i32 kWeightActionWaitBreathless = 39;       // Weapon_Wait_WithBreathless
constexpr i32 kWeightActionIronSightShoot = 40;       // IronSight_Shoot (the iron-sight weights, 40 to 42)
constexpr i32 kWeightActionIronSightShootBlank = 41;  // IronSight_ShootBlank
constexpr i32 kWeightActionIronSightWait = 42;        // IronSight_Wait
constexpr i32 kWeightActionIronSightMove = 43;        // IronSight_Move, then as 40 to 42
constexpr i32 kWeightActionRushBegin = 44;            // Weapon_Rush_Begin
constexpr i32 kWeightActionRushCycle = 53;            // Weapon_Rush_Cycle
constexpr i32 kWeightActionWaterMove = 71;            // Water_Move
constexpr i32 kWeightActionBackpackLiftMove = 122;    // Backpack_Lift_Move
constexpr i32 kWeightActionCrouchMove = 211;          // Crouch_Move

// FUN_10011440: (value − from) / (to − from) clamped to 0..1
f32 clampedRatio(f32 value, f32 from, f32 to) {
    f32 fraction = (value - from) / (to - from);
    if (fraction < 0.0f) fraction = 0.0f;
    if (0.0f <= 1.0f - fraction) return fraction;
    return 1.0f;
}

}  // namespace

void PuppetActions::init(OBJ* object, GenericMapGet genericMap, i32 firstAction) {
    // 0x10275DC0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    kit_ = ai.OBJ_MDFGet(object, kActionKit, 0);

    // vt+0x144: the generic-action map
    if (genericMap) genericMap_ = genericMap(kit_);

    // vt+0x114 (0x10271DE0)
    if (kit_) {
        ai.ACT_TreeClear(kit_);
        node_ = ai.ACT_NodeAdd(kit_, 0, kNodeAction, 0);

        // (0x100864C0: the compass rose's init, 0x1026CD30, then the node's first action)
        if (firstAction >= 0) ai.ACT_NodeActionSet(kit_, 0, node_, firstAction, 0);
    }

    if (u32(node_) != u32(-1)) ai.ACT_CurActionNodeSet(kit_, node_);
    stop(action_);  // vt+0x12C (0x10072350 -> 0x10273800)
}

i32 PuppetActions::pick(i32 action) const {
    // The first-person puppet's vt+0x148 (0x10076290) first: the action that armed an idle variation
    // (+0x830) is replaced by it (+0x82C); then 0x10272CB0: when enabled, a random pick among the
    // action and the ones after it whose item 0 has custom bit 0x80 (its variations), with the
    // gamecode's generator (stepped even for one)
    if (variationEnabled_ && action == variationBase_) action = variationArmed_;
    if (!kit_ || !variationPick_) return action;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    i32 next = action + 1;
    i32 count = 1;

    if (ai.ACT_ActionExists(kit_, next) != 0) {
        do {
            if ((ai.ACT_ActionCustomBitGet(kit_, next, 0) & kVariationCustomBit) == 0) break;
            count++;
            next++;
        } while (ai.ACT_ActionExists(kit_, next) != 0);
    }

    return i32(g_zd_Random.step()) % count + action;
}

void PuppetActions::end(i32 action, i32 reason) {
    // 0x10272DA0: once
    if (!endCallback_) return;
    void* context = endContext_;
    EndCallback callback = endCallback_;
    endContext_ = nullptr;
    endCallback_ = nullptr;
    callback(context, action, reason);
}

void PuppetActions::takeOver(const PuppetActions& old) {
    // 0x10272E80's part
    ratio_ = old.requested_ ? 0.0f : g_AIFunctionTable->ACT_NodeRatioGet(old.kit_, 0, old.node_);
    endContext_ = old.endContext_;
    endCallback_ = old.endCallback_;
    generic_ = old.generic_;
}

void PuppetActions::endCallbackSet(void* context, EndCallback callback) {
    endContext_ = context;
    endCallback_ = callback;
}

void PuppetActions::play(i32 action, bool followsCommand, bool flagsOutlast, i32 flags) {
    // 0x10273710
    if (-1 < action_) end(action_, 2);
    generic_ = -1;
    action_ = action;
    kitAction_ = pick(action);
    followsCommand_ = followsCommand;
    flagsOutlast_ = flagsOutlast;
    requested_ = true;
    variationPick_ = true;
    timer_ = -1.0f;
    speed_ = 1.0f;
    flags_ = flags;
    plays_++;  // (ours: co-op, PuppetActions.h)
}

void PuppetActions::stop(i32 action) {
    // 0x10273800
    if (action_ != action) return;
    end(action_, 1);
    action_ = -1;
    kitAction_ = -1;
    flagsOutlast_ = false;
    timer_ = -1.0f;
}

void PuppetActions::request(f32 dt, OBJ* object) {
    // 0x10273880
    if (!kit_) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (0.0f < timer_) {
        f32 remaining = timer_ - dt;
        if (remaining < 0.0f) remaining = 0.0f;
        timer_ = remaining;
    }

    if (timer_ == 0.0f) stop(action_);  // vt+0x12C
    const i64 current = ai.ACT_NodeActionGet(kit_, 0, node_);
    const i64 next = ai.ACT_NodeActionNextGet(kit_, 0, node_);
    const i64 transition = ai.ACT_NodeActionIsTransition(kit_, 0, node_);
    const i32 want = kitAction_;
    const bool changed = !(i32(current) == want || (transition != 0 && i32(next) == want));
    const bool exists = want != -1 && ai.ACT_ActionExists(kit_, want) != 0;

    // The action set on the node, and where its magic box ends (the object's axes applied)
    auto setOnNode = [&] {
        ai.ACT_NodeActionSet(kit_, 0, node_, want, flags_);
        Gear::Mat4 objectMatrix;
        object->matrixGetM44(&objectMatrix);

        // [I] Left as the DLL's stack had it for an item with a tree, for which the native writes
        // nothing: zero here
        Gear::Vec3 boxEnd;
        ai.ACT_MBFinalPosGet(kit_, want, 0, &boxEnd);
        mbFinal_ = {(objectMatrix.m[4] * boxEnd.y + objectMatrix.m[0] * boxEnd.x) + objectMatrix.m[8] * boxEnd.z,
                    (objectMatrix.m[5] * boxEnd.y + objectMatrix.m[1] * boxEnd.x) + objectMatrix.m[9] * boxEnd.z,
                    (objectMatrix.m[6] * boxEnd.y + objectMatrix.m[2] * boxEnd.x) + objectMatrix.m[10] * boxEnd.z};
    };

    bool setSpeed = true;
    f32 speed = kFrozenSpeed;
    if (changed) {
        if (exists) {
            setOnNode();
            requested_ = false;
        }

        if (requested_) {
            // (not in the kit, and asked for again)
            requested_ = false;
            end(action_, 0);
        }

        speed = exists ? speed_ : kFrozenSpeed;
    } else if (!requested_) {
        if (-1 < current && ai.ACT_NodeActionIsFinished(kit_, 0, node_) != 0) end(action_, 0);
        if (exists)
            speed = speed_;
        else
            setSpeed = false;
    } else {
        // Asked for again while it plays: set again
        requested_ = false;
        if (exists) {
            setOnNode();
            speed = speed_;
        } else {
            end(action_, 0);
        }
    }

    if (setSpeed) ai.ACT_NodeActionSpeedSet(kit_, 0, node_, speed);
    if (0.0f <= ratio_) {
        ai.ACT_NodeRatioSet(kit_, 0, node_, ratio_);
        ratio_ = -1.0f;
    }
}

bool PuppetActions::genericBegin(u32 generic, i32 category, const std::vector<i32>& parents, i32* action) {
    // 0x10273790
    if (!genericMap_) return false;
    kitAction_ = genericMap_->lookup(generic, category, parents, &genericPick_);
    variationPick_ = false;
    *action = kitAction_;

    return true;
}

f32 PuppetActions::nodeRatio(i32 action) const {
    // 0x10273260
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (action != -1) {
        const i64 current = ai.ACT_NodeActionGet(kit_, 0, node_);
        if (i64(pick(action)) != current) return 0.0f;
    }

    return ai.ACT_NodeRatioGet(kit_, 0, node_);
}

Gear::Vec3 PuppetActions::mbMove(OBJ* object) {
    // 0x10271FE0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (ai.ACT_NodeActionGet(kit_, 0, node_) != -1 && ai.ACT_NodeActionIsFinished(kit_, 0, node_) == 0)
        ai.ACT_CurMBMoveGet(kit_, &mbMove_);
    else if (!flagsOutlast_)
        mbMove_ = {};
    Gear::Vec3 out;
    ai.OBJ_VecLocalToGlobal(object, &mbMove_, &out);

    return out;
}

u32 PuppetActions::customFlags() const {
    // 0x10271EC0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (kitAction_ == -1 || !kit_ || ai.ACT_ActionExists(kit_, kitAction_) == 0 ||
        ai.ACT_ActionItemsNbGet(kit_, kitAction_) <= 0)
        return 0;
    if (!flagsOutlast_ && ai.ACT_NodeActionIsFinished(kit_, 0, node_) != 0) return 0;
    i64 item = 0;
    if (ai.ACT_NodeActionGet(kit_, 0, node_) == kitAction_) item = ai.ACT_ItemCurGet(kit_);

    return u32(ai.ACT_ActionCustomBitGet(kit_, kitAction_, item));
}

bool PuppetActions::notPlaying(i32 action) const {
    // 0x10273350
    if (action_ != action || action == -1 || !kit_) return true;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const i64 current = ai.ACT_NodeActionGet(kit_, 0, node_);
    const i64 next = ai.ACT_NodeActionNextGet(kit_, 0, node_);
    const i64 transition = ai.ACT_NodeActionIsTransition(kit_, 0, node_);
    const bool valid =
        kitAction_ != -1 && ai.ACT_ActionExists(kit_, kitAction_) != 0 && ai.ACT_ActionItemsNbGet(kit_, kitAction_) > 0;

    if (!valid) return true;
    if (transition != 0 && i32(next) == kitAction_) return false;
    if (i32(current) == kitAction_ && ai.ACT_NodeActionIsFinished(kit_, 0, node_) != 0) return !requested_;
    return false;
}

void PuppetActions::variablesSet(const PuppetAnimationInputs& inputs) {
    // 0x1007A8A0, after the variations' timer (0x100765B0) and the request
    if (kitAction_ < 0 || !kit_) return;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (ai.ACT_ActionExists(kit_, kitAction_) == 0) return;
    if (ai.ACT_NodeActionIsTransition(kit_, 0, node_) != 0) return;

    // +0x82C is the armed variation's: the weights stay as they were while it is the kit action
    if (-1 < variationArmed_ && variationArmed_ == kitAction_) return;

    std::vector<f32> values;
    values.reserve(kMaxTreeVariables);

    // speedBlend: the weight of the fast walk against the slow one (0 at the slow end of the speed range, 1 at the
    // steering's maximum); staminaBlend: the weight of the stamina curve, the breathless walk's against the normal's
    switch (action_) {
        case kWeightActionWeaponMove: {  // the slow and fast walks by speed, the normal and breathless by stamina
            const f32 speedBlend = clampedRatio(inputs.speed, kWalkBlendStartSpeed, inputs.maxSpeed);
            values.push_back(1.0f - speedBlend);
            values.push_back(speedBlend);

            f32 staminaBlend = ai.MTH_FloatCurve(inputs.restCurve, inputs.stamina);
            if (staminaBlend - kBreathlessBlendFloor < 0.0f) staminaBlend = kBreathlessBlendFloor;
            if (1.0f - staminaBlend < 0.0f) staminaBlend = 1.0f;
            values.push_back(staminaBlend);
            values.push_back(1.0f - staminaBlend);

            break;
        }
        case kWeightActionWaitBreathless:
        case kWeightActionRushBegin:
        case kWeightActionRushCycle: {
            f32 staminaBlend = ai.MTH_FloatCurve(
                action_ == kWeightActionWaitBreathless ? inputs.restCurve : inputs.runCurve, inputs.stamina);
            if (staminaBlend < 0.0f) staminaBlend = 0.0f;
            if (1.0f - staminaBlend < 0.0f) staminaBlend = 1.0f;
            values.push_back(1.0f - staminaBlend);
            values.push_back(staminaBlend);

            break;
        }
        case kWeightActionIronSightMove: {  // then as 40..42
            const f32 speedBlend = clampedRatio(inputs.speed, kSlowBlendStartSpeed, inputs.maxSpeed);
            values.push_back(1.0f - speedBlend);
            values.push_back(speedBlend);
            [[fallthrough]];
        }
        case kWeightActionIronSightShoot:
        case kWeightActionIronSightShootBlank:
        case kWeightActionIronSightWait:
            // The iron-sight weights, with bit 0x1000 of a global setting ([DAT_10379E8C+0x10CC]+0x84):
            // off. Its only writer is 0x1019CBD0 (bit = display mode 5), called by the flow's 0x1019CD10
            // when io::Interface vt+0x10(pad) (0xBA0970: 2 for a pad in 0..6 that answers, else 3) is 1,
            // which the PC's never returns; 0x1019CDE0 clears it for a single player
            break;
        case kWeightActionWaterMove:
        case kWeightActionBackpackLiftMove: {
            const f32 speedBlend = clampedRatio(inputs.speed, kWalkBlendStartSpeed, inputs.maxSpeed);
            values.push_back(1.0f - speedBlend);
            values.push_back(speedBlend);

            break;
        }
        case kWeightActionCrouchMove: {  // the speed against the maximum × the actor's m_Crouch_SpeedFactor
            // (+0x8E4, through pup +0xBC vt+0xAC -> vt+0x12C)
            const f32 speedBlend =
                clampedRatio(inputs.speed, kSlowBlendStartSpeed, inputs.maxSpeed * inputs.crouchSpeedFactor);
            values.push_back(1.0f - speedBlend);
            values.push_back(speedBlend);

            break;
        }
        default:
            break;
    }

    const i64 tree = ai.ACT_TreeGet(kit_, node_, 0);
    for (u32 i = 0; i < values.size(); i++) {
        if (ai.ACT_TreeVarExists(kit_, tree, i) == 0) continue;

        f32 weight = values[i];
        if (weight - kMinimumTreeWeight < 0.0f) weight = kMinimumTreeWeight;
        ai.ACT_TreeVarFloatSet(kit_, tree, i, weight);
    }
}

}  // namespace Rabbids
