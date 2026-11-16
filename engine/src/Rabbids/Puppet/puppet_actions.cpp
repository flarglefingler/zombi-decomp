#include "Rabbids/Puppet/puppet_actions.h"

#include <vector>

#include "Rabbids/Puppet/generic_action_map.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Library/random.h"

namespace rabbids {

namespace {

constexpr i64 kActionKit = 15;   // OBJ_MDFGet's component class
constexpr i64 kNodeAction = 2;   // ACT_NodeAdd's node type
constexpr f32 kFrozenSpeed = 0.0001f;  // 0x38D1B717: the speed when the wanted action isn't in the kit

// FUN_10011440: (x − a) / (b − a) clamped to 0..1
f32 ratio(f32 x, f32 a, f32 b) {
    f32 f = (x - a) / (b - a);
    if (f < 0.0f) f = 0.0f;
    if (0.0f <= 1.0f - f) return f;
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
            if ((ai.ACT_ActionCustomBitGet(kit_, next, 0) & 0x80) == 0) break;
            count++;
            next++;
        } while (ai.ACT_ActionExists(kit_, next) != 0);
    }

    return i32(g_zd_Random.step()) % count + action;
}

void PuppetActions::end(i32 action, i32 reason) {
    // 0x10272DA0: once
    if (!endFn_) return;
    void* context = endContext_;
    EndCallback fn = endFn_;
    endContext_ = nullptr;
    endFn_ = nullptr;
    fn(context, action, reason);
}

void PuppetActions::takeOver(const PuppetActions& old) {
    // 0x10272E80's part
    ratio_ = old.requested_ ? 0.0f : g_AIFunctionTable->ACT_NodeRatioGet(old.kit_, 0, old.node_);
    endContext_ = old.endContext_;
    endFn_ = old.endFn_;
    generic_ = old.generic_;
}

void PuppetActions::endCallbackSet(void* context, EndCallback fn) {
    endContext_ = context;
    endFn_ = fn;
}

void PuppetActions::play(i32 action, bool b1, bool b2, i32 flags) {
    // 0x10273710
    if (-1 < action_) end(action_, 2);
    generic_ = -1;
    action_ = action;
    kitAction_ = pick(action);
    b1_ = b1;
    b2_ = b2;
    requested_ = true;
    variationPick_ = true;
    timer_ = -1.0f;
    speed_ = 1.0f;
    flags_ = flags;
}

void PuppetActions::stop(i32 action) {
    // 0x10273800
    if (action_ != action) return;
    end(action_, 1);
    action_ = -1;
    kitAction_ = -1;
    b2_ = false;
    timer_ = -1.0f;
}

void PuppetActions::request(f32 dt, OBJ* object) {
    // 0x10273880
    if (!kit_) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (0.0f < timer_) {
        f32 t = timer_ - dt;
        if (t < 0.0f) t = 0.0f;
        timer_ = t;
    }

    if (timer_ == 0.0f) stop(action_);  // vt+0x12C
    const i64 current = ai.ACT_NodeActionGet(kit_, 0, node_);
    const i64 next = ai.ACT_NodeActionNextGet(kit_, 0, node_);
    const i64 transition = ai.ACT_NodeActionIsTransition(kit_, 0, node_);
    const i32 want = kitAction_;
    const bool changed = !(i32(current) == want || (transition != 0 && i32(next) == want));
    const bool exists = want != -1 && ai.ACT_ActionExists(kit_, want) != 0;

    // The action set on the node, and where its magic box ends (the object's axes applied)
    auto set = [&] {
        ai.ACT_NodeActionSet(kit_, 0, node_, want, flags_);
        core::Mat4 m;
        object->matrixGetM44(&m);

        // [I] Left as the DLL's stack had it for an item with a tree, for which the native writes
        // nothing: zero here
        core::Vec3 p;
        ai.ACT_MBFinalPosGet(kit_, want, 0, &p);
        mbFinal_ = {(m.m[4] * p.y + m.m[0] * p.x) + m.m[8] * p.z, (m.m[5] * p.y + m.m[1] * p.x) + m.m[9] * p.z,
                    (m.m[6] * p.y + m.m[2] * p.x) + m.m[10] * p.z};
    };

    bool setSpeed = true;
    f32 speed = kFrozenSpeed;
    if (changed) {
        if (exists) {
            set();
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
            set();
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

core::Vec3 PuppetActions::mbMove(OBJ* object) {
    // 0x10271FE0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (ai.ACT_NodeActionGet(kit_, 0, node_) != -1 && ai.ACT_NodeActionIsFinished(kit_, 0, node_) == 0)
        ai.ACT_CurMBMoveGet(kit_, &mbMove_);
    else if (!b2_)
        mbMove_ = {};
    core::Vec3 out;
    ai.OBJ_VecLocalToGlobal(object, &mbMove_, &out);

    return out;
}

u32 PuppetActions::customFlags() const {
    // 0x10271EC0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (kitAction_ == -1 || !kit_ || ai.ACT_ActionExists(kit_, kitAction_) == 0 ||
        ai.ACT_ActionItemsNbGet(kit_, kitAction_) <= 0)
        return 0;
    if (!b2_ && ai.ACT_NodeActionIsFinished(kit_, 0, node_) != 0) return 0;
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

void PuppetActions::variablesSet(const PuppetAnimationInputs& in) {
    // 0x1007A8A0, after the variations' timer (0x100765B0) and the request
    if (kitAction_ < 0 || !kit_) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (ai.ACT_ActionExists(kit_, kitAction_) == 0) return;
    if (ai.ACT_NodeActionIsTransition(kit_, 0, node_) != 0) return;

    // +0x82C is the armed variation's: the weights stay as they were while it is the kit action
    if (-1 < variationArmed_ && variationArmed_ == kitAction_) return;
    std::vector<f32> values;
    values.reserve(6);
    switch (action_) {
        case 38: {  // Weapon_Move: the slow and fast walks by speed, the normal and breathless by stamina
            const f32 p = ratio(in.speed, 0.5f, in.maxSpeed);
            values.push_back(1.0f - p);
            values.push_back(p);
            f32 c = ai.MTH_FloatCurve(in.restCurve, in.stamina);
            if (c - 0.5f < 0.0f) c = 0.5f;
            if (1.0f - c < 0.0f) c = 1.0f;
            values.push_back(c);
            values.push_back(1.0f - c);

            break;
        }
        case 39:          // Weapon_Wait_WithBreathless
        case 44:          // Weapon_Rush_Begin
        case 53: {        // Weapon_Rush_Cycle
            f32 c = ai.MTH_FloatCurve(action_ == 39 ? in.restCurve : in.runCurve, in.stamina);
            if (c < 0.0f) c = 0.0f;
            if (1.0f - c < 0.0f) c = 1.0f;
            values.push_back(1.0f - c);
            values.push_back(c);

            break;
        }
        case 43: {  // IronSight_Move, then as 40..42
            const f32 p = ratio(in.speed, 0.2f, in.maxSpeed);
            values.push_back(1.0f - p);
            values.push_back(p);
            [[fallthrough]];
        }
        case 40:
        case 41:
        case 42:
            // The iron-sight weights, with bit 0x1000 of a global setting ([DAT_10379E8C+0x10CC]+0x84):
            // off. Its only writer is 0x1019CBD0 (bit = display mode 5), called by the flow's 0x1019CD10
            // when io::Interface vt+0x10(pad) (0xBA0970: 2 for a pad in 0..6 that answers, else 3) is 1,
            // which the PC's never returns; 0x1019CDE0 clears it for a single player
            break;
        case 71:     // Water_Move
        case 122: {  // Backpack_Lift_Move
            const f32 p = ratio(in.speed, 0.5f, in.maxSpeed);
            values.push_back(1.0f - p);
            values.push_back(p);
            break;
        }
        case 211: {  // Crouch_Move: the speed against the maximum × the actor's m_Crouch_SpeedFactor
            // (+0x8E4, through pup +0xBC vt+0xAC -> vt+0x12C)
            const f32 p = ratio(in.speed, 0.2f, in.maxSpeed * in.crouchSpeedFactor);
            values.push_back(1.0f - p);
            values.push_back(p);

            break;
        }
        default:
            break;
    }

    const i64 tree = ai.ACT_TreeGet(kit_, node_, 0);
    for (u32 i = 0; i < values.size(); i++) {
        if (ai.ACT_TreeVarExists(kit_, tree, i) == 0) continue;
        f32 v = values[i];
        if (v - 0.01f < 0.0f) v = 0.01f;
        ai.ACT_TreeVarFloatSet(kit_, tree, i, v);
    }
}

}  // namespace rabbids
