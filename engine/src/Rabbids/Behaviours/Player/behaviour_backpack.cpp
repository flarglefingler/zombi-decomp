#include "Rabbids/Behaviours/Player/behaviour_backpack.h"

#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"

namespace Rabbids {

namespace {

constexpr i32 kSearchStart = 0x14A, kSearch = 0x14B, kSearchEnd = 0x14C;  // 330, 331, 332
constexpr u32 kBagBone = 0x9BD6CFAB;  // the bag's bone (the ladder's SnapBox1's hash)

// The actor's first-person puppet (+0xBC's vt+0x94(0))
Puppet* firstPuppet(PlayableActor& a) { return a.puppet() ? a.puppet()->puppetOfKind(0) : nullptr; }

// Its object's Shape_Manager's part 8 (0x100717C0 → 0x1027B7F0)
void bodyPart8Show(PlayableActor& a, bool show) {
    Puppet* p = firstPuppet(a);
    if (!p || !p->object) return;
    if (Shape_Manager* shapes = instanceOf<Shape_Manager>(p->object)) shapes->partsShow(8, show);
}

}  // namespace

std::unique_ptr<Behaviour> behaviourBackpackMake() { return std::make_unique<BehaviourBackpack>(); }

void BehaviourBackpack::enter(bool) {
    // 0x100F6CC0
    actor_->lowerWeapon(1.0f);  // 0x100E5A40(1)
    bag_ = nullptr;
    bagLink_ = -1;
    state_ = 0;
}

i32 BehaviourBackpack::update(f32, bool abort) {
    // 0x100FADD0
    DRCManager* drc = DRCManager::instance();
    if (!drc) return kFailed;
    i32 result = kRunning;
    if (abort) {
        drc->groupOneCurrentClear();  // 0x102AAB50
        result = kAborted;
    }

    PlayableActor& a = *actor_;
    HumanPuppet* puppet = a.puppet();  // +0xBC
    CAM_PlayableActorCamera* cam = a.camera();  // +0xBC4

    switch (state_) {
        case 0:
            if (a.loweredOrNone()) {  // 0x100E6D30
                // The camera's third person (0x10193610) with 0x100F5290's parameters: the custom
                // camera (mode 5) on the actor's object (+0x1C), its action set 0 (the actions 1 to
                // 4), the identity matrix (DAT_1035C090), no blend times, the focal −1 (the
                // camera's m_CustomCam_Focale), the flags 1, 1, 1 (the lag follows the pad)
                if (cam) {
                    cam->thirdPersonRequest(
                        camModeParamsCustom(a.object, 0, Gear::Mat4{}, 0.0f, 0.0f, -1.0f, true, true, true));
                    cam->limitsSet(-1.0f, 1.0f, -1.0f, 1.0f);  // +0x154..+0x160
                }

                if (puppet) puppet->playAction(kSearchStart, false, false, 0);  // 0x1025BF60
                state_ = 1;

                // (0x100F4F50: the parameters' object reference let go)
                return result;
            }

            if (!drc->inventoryShown()) {  // (0x1002FC80, 0x102ABDD0)
                state_ = 4;
                return result;
            }

            break;
        case 1: {
            // The bag, once a third-person puppet exists (+0xBC's vt+0x94(2): the views' set-up,
            // 0x100E47B0, made the actor's puppet the third person's for the kneel): its main
            // puppet's (vt+0x94(0)) backpack object (vt+0x1B8, m_BackpackTemplate's copy,
            // GPE_BackPack.obj) rendered (OBJ_ControlRenderSet) and linked to its bone 0x9BD6CFAB
            // (0x10272150), kept (+0xC, 0x1000B810); the outfit's backpack part off
            if (!bag_ && puppet && puppet->puppetOfKind(2))
                if (auto* main = dynamic_cast<HumanPuppet*>(puppet->puppetOfKind(0)))
                    if (OBJ* b = main->backpackObject()) {
                        g_AIFunctionTable->OBJ_ControlRenderSet(b, 1);
                        bagLink_ = main->boneLink(b, kBagBone, nullptr);
                        bag_ = b;
                    }
            bodyPart8Show(a, false);
            const i32 cur = puppet ? puppet->actions().action() : -1;  // +0xE8
            if (!drc->inventoryShown()) {
                f32 ratio = 1.0f;
                if (cur == kSearchStart)
                    if (Puppet* p = firstPuppet(a)) ratio = p->actions().nodeRatio(-1);  // 0x10273260
                if (puppet) puppet->playAction(kSearchEnd, false, false, 0);
                ratio = 1.0f - ratio;
                if (0.8f - ratio < 0.0f) ratio = 0.8f;
                if (Puppet* p = firstPuppet(a)) p->actions().ratioSet(ratio);  // 0x10273610
                state_ = 3;

                return result;
            }

            if (cur == kSearchStart && puppet && puppet->actions().notPlaying(kSearchStart)) {  // 0x1025BE80
                puppet->playAction(kSearch, false, false, 0);
                state_ = 2;
                return result;
            }

            break;
        }
        case 2:
            if (!drc->inventoryShown()) {
                if (puppet) puppet->playAction(kSearchEnd, false, false, 0);
                state_ = 3;
                if (cam) cam->flag1EDSet(false);  // +0x1ED
                return result;
            }

            break;
        case 3: {
            if (!puppet || puppet->actions().action() != kSearchEnd) {
                if (cam) cam->firstPersonRequest(true);  // 0x101935F0(1)
                state_ = 4;
                return result;
            }

            Puppet* p = firstPuppet(a);
            if (p && 0.7f < p->actions().nodeRatio(-1)) {
                if (cam) cam->firstPersonRequest(false);  // 0x101935F0(0)
                bagRelease(a);
                bodyPart8Show(a, true);
                state_ = 4;
            }

            break;
        }
        case 4:
            if (result != kAborted && cam && cam->blend() == 0.0f) return kDone;  // (+0x38)
            break;
        default:
            break;
    }

    return result;
}

void BehaviourBackpack::bagRelease(PlayableActor& a) {
    // 0x100FADD0's state 3 and 0x100F8E00: the bag (+0xC, while it's there) hidden
    // (OBJ_ControlRenderSet 0), its link undone on the main puppet (0x102722D0) and let go
    if (!bag_) return;
    g_AIFunctionTable->OBJ_ControlRenderSet(bag_, 0);
    if (bagLink_ != -1)
        if (Puppet* p = firstPuppet(a)) p->boneUnlink(bagLink_);
    bag_ = nullptr;
}

void BehaviourBackpack::exit(bool aborted) {
    // 0x100F8E00
    PlayableActor& a = *actor_;
    bagRelease(a);
    if (aborted)
        if (DRCManager* drc = DRCManager::instance()) drc->closeAsk();  // 0x102ACC00
    a.raiseWeapon(true);  // 0x100E5870(1)
    if (CAM_PlayableActorCamera* cam = a.camera()) cam->firstPersonRequest(true);  // 0x101935F0(1)

    // Not aborted: the actor's puppet's kind 0 (vt+0x94(0): still the third person's, which the
    // first person takes the look from when it's swapped back, stateFrom) looks along its object's
    // sight and banking (vt+0x2C, vt+0x34), level (pitch 0: vt+0x108)
    if (!aborted)
        if (Puppet* p = firstPuppet(a); p && p->object)
            if (auto* human = dynamic_cast<HumanPuppet*>(p))
                human->lookSet(p->object->sightGet(), p->object->bankingGet(), 0.0f);
}

}  // namespace Rabbids
