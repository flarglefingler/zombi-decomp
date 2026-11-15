#include "rabbids/behaviours/player/behaviour_deep_water.h"

#include "rabbids/interfaces.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/puppet/human_puppet.h"

namespace rabbids {

namespace {

// The first-person puppet's kit actions (HumanFPSActionKit.ack)
constexpr i32 kLiftTakeOut = 0x78;  // 120 Backpack_Lift_TakeOut (FPS_FGH_W00_Bag_Select_In)
constexpr i32 kLiftWait = 0x79;     // 121 Backpack_Lift_Wait (FPS_WAIT_W00_Bag_Water)
constexpr i32 kLiftMove = 0x7A;     // 122 Backpack_Lift_Move (FPS_MOV_W00_Bag_N_Water_vr01 / 02)
constexpr i32 kLiftTakeIn = 0x7B;   // 123 Backpack_Lift_TakeIn (FPS_FGH_W00_Bag_Select_Out)
constexpr u32 kRightProp1 = 0x9820BF06;  // the bag's bone

// The actor's puppet of kind 0 (+0xBC vt+0x94(0); the actor's vt+0xA8(0), 0x100DF640)
Puppet* mainPuppet(PlayableActor& a) { return a.puppet() ? a.puppet()->puppetOfKind(0) : nullptr; }

// 0x1025BF60: the actor's puppet's vt+0x128 (PlayAction) with the flags
void play(PlayableActor& a, i32 action, bool b1, bool b2) {
    if (a.puppet()) a.puppet()->playAction(action, b1, b2, 0);
}

// The actor's 0x1025BE80 (its puppet's action not playing, 0x10273350; true without a puppet) and
// 0x1025BEC0 (its PlayAction pending, 0x10273500; false without)
bool notPlaying(PlayableActor& a, i32 action) { return !a.puppet() || a.puppet()->actions().zd_NotPlaying(action); }
bool pending(PlayableActor& a, i32 action) { return a.puppet() && a.puppet()->actions().pending(action); }

// A reference that still holds its object (+8 > 0, +4)
zd_OBJ* resolve(zd_OBJRef* ref) { return ref ? g_AIFunctionTable->SCR_ObjRefResolve(ref) : nullptr; }

}  // namespace

void zd_BehaviourDeepWater::enter(bool) {
    // 0x100F8AF0
    PlayableActor& a = *actor_;
    puppet_ = mainPuppet(a);  // vt+0xA8(0)
    if (puppet_) puppet_->deepWaterSet(true);  // 0x102722B0
    a.lowerWeapon(1.5f);  // 0x100E5A40(1.5)
    bag_ = nullptr;
    bagLink_ = -1;
    state_ = 0;
}

i32 zd_BehaviourDeepWater::update(f32, bool abort) {
    // 0x10105900
    PlayableActor& a = *actor_;
    i32 result = kRunning;
    switch (state_) {
        case 0:
            // The weapon away (0x100E6D30): the bag taken out (the lift's take-out), and the backpack
            // object (the puppet's vt+0x1B8, 0x10072380: m_BackpackTemplate's copy) rendered and
            // linked to RightProp1 (0x10272150, no offset), kept (+0xC) unless it already is
            if (a.loweredOrNone()) {
                play(a, kLiftTakeOut, true, false);
                state_ = 1;
                if (!resolve(bag_))
                    if (auto* human = dynamic_cast<HumanPuppet*>(puppet_))
                        if (zd_OBJ* b = human->backpackObject()) {
                            g_AIFunctionTable->OBJ_ControlRenderSet(b, 1);
                            bagLink_ = puppet_->boneLink(b, kRightProp1, nullptr);
                            bag_ = g_AIFunctionTable->OBJ_ObjRefGet(b);
                        }
            }

            break;
        case 1:
            // The take-out played (the puppet of kind 0's 0x10273500 / 0x10273350)
            if (Puppet* p = mainPuppet(a);
                p && !p->actions().pending(kLiftTakeOut) && p->actions().zd_NotPlaying(kLiftTakeOut))
                state_ = 2;

            break;
        case 2: {
            // No deeper than 1.08 m (0x10273F90 on the puppet of kind 0): the bag put back (the
            // take-in); else held, still (Wait) or, faster than 0.05 m/s on the ground (the actor's
            // vt+0x6C, vt+0xCC), walking (Move), asked again when another action plays or the one
            // it plays has ended
            Puppet* p = mainPuppet(a);
            if (!(p && p->waterDepthOver(1.08f))) {
                play(a, kLiftTakeIn, true, false);
                state_ = 3;
                break;
            }

            const bool onGround = a.puppet() && a.puppet()->onGround();  // vt+0xCC (0x100542A0)
            const i32 want = (0.05f < a.speed() && onGround) ? kLiftMove : kLiftWait;
            const i32 cur = a.puppet() ? a.puppet()->actions().action() : -1;  // +0xBC +0xE8

            if (cur != want || (notPlaying(a, cur) && !pending(a, cur) && notPlaying(a, want)))
                play(a, want, true, false);
            break;
        }
        case 3:
            if (Puppet* p = mainPuppet(a);
                p && !p->actions().pending(kLiftTakeIn) && p->actions().zd_NotPlaying(kLiftTakeIn))
                result = kDone;
            break;
        default:
            break;
    }

    if (abort) result = kAborted;
    return result;
}

void zd_BehaviourDeepWater::exit(bool) {
    // 0x100FA660
    PlayableActor& a = *actor_;
    if (puppet_) {
        if (zd_OBJ* b = resolve(bag_)) {
            g_AIFunctionTable->OBJ_ControlRenderSet(b, 0);
            if (bagLink_ != -1) puppet_->boneUnlink(bagLink_);  // 0x102722D0
            bag_ = nullptr;
        }

        puppet_->deepWaterSet(false);  // 0x102722C0
    }

    a.raiseWeapon(true);  // 0x100E5870(1)
}

}  // namespace rabbids
