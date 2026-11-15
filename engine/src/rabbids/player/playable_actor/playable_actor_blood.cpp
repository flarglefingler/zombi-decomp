// rabbids::PlayableActor's blood from a close headshot (docs/gameplay/gore.md 8.1): the blood on
// the camera (VFX_Zombies_Generic_BloodOnCam) and the blood layers of the first-person arms and of
// the weapon in hand, which dry by their own opacity curve. The [I]s: docs/deviations.md T56.

#include <algorithm>

#include "rabbids/camera/cam_playable_actor_camera.h"
#include "rabbids/class_registration.h"
#include "rabbids/vfx/gore_log.h"
#include "rabbids/interfaces.h"
#include "rabbids/mat_anim_group.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/managers/shape_manager.h"
#include "rabbids/weapons/weapon_entity.h"

namespace rabbids {

namespace {

constexpr i32 kBloodGroup = 0xE;  // the arms' and the weapons' libraries' Blood Light layer (group 14)
constexpr u32 kArmsRegion = 4;    // the first-person puppet's Shape_Manager region of the arms

// The object of an entity's puppet of kind 0 (its +0xBC's vt+0x94(0), then +0x1C), null without
zd_OBJ* puppetObject(const Entity* e) {
    Puppet* p = e ? e->puppet() : nullptr;
    p = p ? p->puppetOfKind(0) : nullptr;
    return p ? p->object : nullptr;
}

}  // namespace

void PlayableActor::headshotBlood() {
    // 0x100DC660
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zd_GoreEvent e;
    e.kind = zd_GoreEvent::kBlood;
    e.owner = object;
    e.count = -1;

    // m_Headshot_BloodScreen (+0xB60, a loaded reference) copied, in the viewports 0x200020 / 0x300070,
    // its reference (the copy's vt+0x14, 0x10006150) listed (+0xF68, 0x10042350)
    if (zd_OBJ* model = headshotBloodScreen_ ? g_ai_EngineInterface->zd_ObjectGet(headshotBloodScreen_) : nullptr) {
        if (zd_OBJ* copy = ai.OBJ_Duplicate(model)) {
            ai.OBJ_SetViewportVisibility(copy, 0x200020, 0x300070);
            bloodOnCam_.push_back(ai.OBJ_ObjRefGet(copy));
            e.object = copy;
            e.templateKey = headshotBloodScreen_;
        }
    }

    // The arms: the first-person puppet's object's Shape_Manager (vt+0x12C's +0xBC, its vt+0x94(0),
    // 0x100717C0): the blood channel off first when it's on (0x1027B550(0xE, 0, 4)), then on in the
    // arms' region and its clock at 0 (0x1027B490(0xE, 0x1C, 0))
    if (Shape_Manager* m = instanceOf<Shape_Manager>(puppetObject(this))) {
        if (bloodOn_) m->channelSet(kBloodGroup, false, kArmsRegion);
        m->channelSet(kBloodGroup, true, kArmsRegion);
        m->channelFloatSet(kBloodGroup, 0x1C, 0.0f);
        e.count = m->zd_ChannelEntries(kBloodGroup, kArmsRegion);
    }

    // The weapon in hand (vt+0x1D4): its weapon puppet's first visual's levels of group 0xE off first
    // when the blood is on (0x10010E20), then on with their clock at 0 (0x1005C470 with the functors
    // SetInt 0x10000001 = 1 and SetFloat 0x1C = 0); the channel (+0xF90) set here only
    if (zd_OBJ* w = puppetObject(weaponInHand())) {
        if (bloodOn_) zd_MatAnimGroupEnable(w, 0, kBloodGroup, false, false);
        bloodChannel_ = kBloodGroup;
        e.material = zd_MatAnimGroupApply(
            w, 0, kBloodGroup, {zd_MatAnimSetIntCall(0x10000001, 1), zd_MatAnimSetFloatCall(0x1C, 0.0f)}, false);
    }

    bloodOn_ = true;  // +0xF88
    bloodCount_ = 4;  // +0xF84
    e.to = bloodCount_;
    zd_GoreLogAdd(e);  // (tools: ZOMBI --headless --gore)
}

void PlayableActor::headshotBloodUpdate() {
    // 0x100DC8B0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (size_t i = 0; i < bloodOnCam_.size();) {
        zd_OBJ* fx = ai.SCR_ObjRefResolve(bloodOnCam_[i]);
        if (!fx) {
            // Gone: out of the list, the later ones moved down (0x100D8C80)
            bloodOnCam_.erase(bloodOnCam_.begin() + std::ptrdiff_t(i));
            continue;
        }

        // The player's cameras (+0x328's +0x38 and +0x3C), the first there is; its view object
        // (vt+0x54: the player camera's 0x10192140, m_EmptyObject's copy, which it hasn't, else its
        // own object). Without any the DLL asks the camera manager something and calls through a
        // null pointer: unreachable once spawned
        const CAM_BaseCamera* cam = nullptr;
        if (player_) cam = player_->cameras[0] ? player_->cameras[0] : player_->cameras[1];
        zd_OBJ* view = cam ? cam->viewObject() : nullptr;
        if (view && ai.OBJ_HieGetFather(fx) != view) {
            // Placed 0.15 m along the view's sight, turned as the view, then its child
            const core::Vec3 sight = view->zd_SightGet(), banking = view->zd_BankingGet();
            const core::Vec3 p = view->zd_PosGet() + sight * 0.15f;
            fx->zd_PosSet(&p);
            fx->zd_SightBankingSet(&sight, &banking);
            ai.OBJ_HieSetFather(fx, view);
            zd_GoreEvent e;  // (tools)
            e.kind = zd_GoreEvent::kBloodCamera;
            e.object = fx;
            e.owner = view;
            e.position = p;
            zd_GoreLogAdd(e);
        }

        if (ai.OBJ_IsApply(fx) == 0) {
            ai.OBJ_ControlApplySet(fx, 1);
            if (ai.OBJ_IsRender(fx) == 0) ai.OBJ_ControlRenderSet(fx, 1);
        }

        i++;
    }

    const Shape_Manager* arms = instanceOf<Shape_Manager>(puppetObject(this));  // 0x100717C0
    if (!bloodOn_) {
        // Off: on again when the arms' channel (+0xF90) reads an opacity (param 0x1E, 0x1027AB70)
        if (arms && bloodChannel_ != 0) bloodOn_ = arms->channelFloatGet(bloodChannel_, 0x1E) != 0.0f;
        return;
    }

    // On: each frame the arms' opacity reads 0 counts one of the four (+0xF84); the fourth switches
    // the arms' channel off in regions 4 and 2
    f32 opacity = 1.0f;
    zd_GoreEvent e;  // (tools)
    e.kind = zd_GoreEvent::kBloodState;
    e.from = bloodCount_;
    e.count = -1;
    if (arms) {
        Shape_Manager* m = const_cast<Shape_Manager*>(arms);
        opacity = m->channelFloatGet(bloodChannel_, 0x1E);
        if (opacity == 0.0f && bloodChannel_ != 0) {
            if (0 < bloodCount_) bloodCount_ = bloodCount_ - 1;
            if (bloodCount_ == 0) {
                // (the second call finds the channel off already: 0x1027B550 switches on a change only)
                e.count = m->zd_ChannelEntries(bloodChannel_, kArmsRegion);
                m->channelSet(bloodChannel_, false, 4);
                m->channelSet(bloodChannel_, false, 2);
            }
        }
    }

    e.to = bloodCount_;
    e.alpha = opacity;

    // The weapon in hand's group off too (0x100D8A40: 0x1005C470's walk with one functor, SetInt
    // 0x10000001 = 0), unless the arms still read an opacity
    if (zd_OBJ* w = puppetObject(weaponInHand())) {
        if (opacity != 0.0f) return;
        if (bloodChannel_ != 0 && bloodCount_ == 0)
            e.material = zd_MatAnimGroupApply(w, 0, bloodChannel_, {zd_MatAnimSetIntCall(0x10000001, 0)}, false);
    }

    if (opacity == 0.0f && bloodCount_ == 0) {
        bloodOn_ = false;
        bloodChannel_ = 0;
    }

    if (e.from != e.to) zd_GoreLogAdd(e);
}

}  // namespace rabbids
