#include "rabbids/behaviours/player/behaviour_backpack.h"

#include "rabbids/class_registration.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/drc_manager.h"
#include "rabbids/managers/shape_manager.h"
#include "rabbids/camera/cam_playable_actor_camera.h"
#include "rabbids/player/human_puppet_fps.h"
#include "rabbids/player/playable_actor/playable_actor.h"

namespace rabbids {

namespace {

constexpr i32 kSearchStart = 0x14A, kSearch = 0x14B, kSearchEnd = 0x14C;  // 330, 331, 332

// The actor's first-person puppet (+0xBC's vt+0x94(0))
Puppet* firstPuppet(PlayableActor& a) { return a.puppet() ? a.puppet()->puppetOfKind(0) : nullptr; }

// Its object's Shape_Manager's part 8 (0x100717C0 → 0x1027B7F0)
void bodyPart8Show(PlayableActor& a, bool show) {
    Puppet* p = firstPuppet(a);
    if (!p || !p->object) return;
    if (Shape_Manager* shapes = instanceOf<Shape_Manager>(p->object)) shapes->zd_PartsShow(8, show);
}

}  // namespace

std::unique_ptr<zd_Behaviour> zd_BehaviourBackpackMake() { return std::make_unique<zd_BehaviourBackpack>(); }

void zd_BehaviourBackpack::enter(bool) {
    // 0x100F6CC0
    actor_->lowerWeapon(1.0f);  // 0x100E5A40(1)
    bag_ = nullptr;
    bagLink_ = -1;
    state_ = 0;
}

i32 zd_BehaviourBackpack::update(f32, bool abort) {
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
                // camera (mode 5) on the actor's object, no camera action, the identity matrix
                // (DAT_1035C090), no blend times, the focal −1 (the camera's m_CustomCam_Focale), the
                // flags 1, 1, 1. [I] The parameters' object and matrix aren't carried (the custom
                // camera isn't mirrored, cam_playable_actor_camera.h)
                if (cam) {
                    zd_CamModeParams q;
                    q.camMode = 5;
                    q.firstToThirdTime = 0.0f;
                    q.thirdToFirstTime = 0.0f;
                    q.focal = -1.0f;
                    q.flag2C = true;
                    q.flag2D = true;
                    q.collide = true;
                    cam->thirdPersonRequest(q);
                    cam->zd_LimitsSet(-1.0f, 1.0f, -1.0f, 1.0f);  // +0x154..+0x160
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
            // The bag, once a third-person puppet exists (+0xBC's vt+0x94(2)): the first-person
            // puppet's backpack object (vt+0x1B8, m_BackpackTemplate's copy) rendered and linked to
            // the bone 0x9BD6CFAB (0x10272150). [I] Not mirrored yet (a6): the views' SetupPuppets
            // (0x100E47B0) makes the third-person puppet the actor's for the kneel
            (void)bagLink_;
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
            if (cur == kSearchStart && puppet && puppet->actions().zd_NotPlaying(kSearchStart)) {  // 0x1025BE80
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
                if (cam) cam->zd_Flag1EDSet(false);  // +0x1ED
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
                // (The bag hidden and unlinked, 0x1001E210, OBJ_ControlRenderSet, 0x102722D0: none)
                bodyPart8Show(a, true);
                state_ = 4;
            }
            break;
        }
        case 4:
            if (result != kAborted && cam && cam->blend() == 0.0f) return kDone;  // (+0x38)
            break;
        default: break;
    }
    return result;
}

void zd_BehaviourBackpack::exit(bool aborted) {
    // 0x100F8E00
    PlayableActor& a = *actor_;
    // (The bag hidden and unlinked: none, as in the update)
    if (aborted)
        if (DRCManager* drc = DRCManager::instance()) drc->closeAsk();  // 0x102ACC00
    a.raiseWeapon(true);  // 0x100E5870(1)
    if (CAM_PlayableActorCamera* cam = a.camera()) cam->firstPersonRequest(true);  // 0x101935F0(1)
    if (!aborted)
        if (Puppet* p = firstPuppet(a); p && p->object)
            if (auto* fps = dynamic_cast<HumanPuppetFPS*>(p))
                fps->lookSet(p->object->zd_SightGet(), p->object->zd_BankingGet(), 0.0f);  // vt+0x108
}

}  // namespace rabbids
