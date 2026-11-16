#include "Rabbids/Player/HumanPuppetThird/HumanPuppetThird.h"

#include <cmath>

#include "Rabbids/Math/Curves.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/Reflection/Tuning.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"

namespace Rabbids {

namespace {

constexpr u32 kHead = 0x07C159A2, kCamBox = 0x9AB57F8A;
constexpr u32 kRightProp1 = 0x9820BF06;  // the hammer's bone (0x1007F2B0), the syringe's (0x10072040)
constexpr i64 kSkeleton = 6, kDyn = 0x15;

}  // namespace

HumanPuppetThird::HumanPuppetThird(const reflx::View& puppet) {
    // 0x1007CF00 (over 0x10071860) and the registration's fields (0x10084230). [I] Of its own
    // fields only what the mirrored parts read: m_CompassRose (+0x548, which nothing of this class
    // reads), m_RushAction_Start_Coeff and m_AimWeaponTarget aren't kept
    weaponFieldsRead(puppet.base("rabbids::Puppet"));
    ragdollFieldRead(puppet.base("rabbids::Puppet"));
    footstepEffectLoad(puppet.base("rabbids::Puppet"));
    humanFieldsRead(puppet.base("rabbids::HumanPuppet"));

    // The aiming IK's curves and speeds (+0x580..+0x5D8)
    Tuning t(puppet, kClassName);
    static constexpr const char* kVertical[3] = {"m_VerticalAiming_Spine0", "m_VerticalAiming_Spine1",
                                                 "m_VerticalAiming_Spine2"};
    static constexpr const char* kHorizontal[3] = {"m_HorizontalAiming_Spine0", "m_HorizontalAiming_Spine1",
                                                   "m_HorizontalAiming_Spine2"};
    static constexpr const char* kSpeed[3] = {"m_Aiming_BlendSpeed_Spine0", "m_Aiming_BlendSpeed_Spine1",
                                              "m_Aiming_BlendSpeed_Spine2"};

    for (int i = 0; i < 3; i++) {
        m_VerticalAiming_Spine0[i] = curveGet(t.key(kVertical[i]));
        m_HorizontalAiming_Spine0[i] = curveGet(t.key(kHorizontal[i]));
        m_Aiming_BlendSpeed_Spine0[i] = t.f(kSpeed[i]);
    }

    m_VerticalAiming_Shoulder = curveGet(t.key("m_VerticalAiming_Shoulder"));
    m_HorizontalAiming_Shoulder = curveGet(t.key("m_HorizontalAiming_Shoulder"));
    m_Aiming_BlendSpeed_Shoulder = t.f("m_Aiming_BlendSpeed_Shoulder");
    m_Aiming_Head = curveGet(t.key("m_Aiming_Head"));
    m_Aiming_BlendSpeed_Head = t.f("m_Aiming_BlendSpeed_Head");
    m_Steering.load(puppet.structField("m_Steering"));
    m_SoftCol.load(puppet.structField("m_SoftCol"));

    // m_FXItemsList (+0x5F0): its three items' channel (mat) and spawners {obj, bone, autokill}
    for (size_t i = 0; i < fxItems_.size() && i < puppet.arraySize("m_FXItemsList"); i++) {
        const reflx::View item = puppet.element("m_FXItemsList", i);
        fxItems_[i].channel = item.i32Field("mat").value_or(0);
        for (size_t s = 0; s < item.arraySize("m_EffectSpawners"); s++) {
            const reflx::View sp = item.element("m_EffectSpawners", s);
            fxItems_[i].spawners.push_back({sp.keyField("obj").value_or(0), u32(sp.i32Field("bone").value_or(0)),
                                            sp.boolField("autokill").value_or(false)});
        }
    }

    user_.puppet = this;
}

HumanPuppetThird::~HumanPuppetThird() {
    // 0x1007D7F0: the listener out of the user manager (0x10071A50's), the AI modifier's callbacks
    // (ai::EngineInterface vt+0x58)
    if (g_LyNUserManagerInterface) g_LyNUserManagerInterface->userRemove(&user_);
}

void HumanPuppetThird::init() {
    // 0x1007F890 -> 0x10072C50 -> 0x10263C20 -> the base's init (0x10275DC0): the action kit, the
    // generic-action map (vt+0x144) and the action tree, the table, the sound helper, the water
    // fields (which no ray of this puppet sets: its listener 0x1007FBA0 casts none)
    actions_.init(object, &genericActionsGet);
    waterReset();
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    table_ = ai.OBJ_MDFGet(object, 7, 0);
    sounds_.init(object);
    humanInit();  // 0x10072C50's own part
    skeleton_ = ai.OBJ_MDFGet(object, kSkeleton, 0);  // +0x1FC
    dyn_ = ai.OBJ_MDFGet(object, kDyn, 0);            // +0x1F8

    // 0x102827D0: the steering's links and its variations' draws; its puppet's vt+0xB8 (0x10072500)
    // makes the DYN cross the "player only" COBs and materials (DYN_CrossableSet 0x40000002)
    if (dyn_) ai.DYN_CrossableSet(dyn_, 0x40000002, 0);
    m_Steering.bind(this, dyn_);
    m_Steering.initVariations();

    // 0x1000B810 and 0x100130E0 on +0x55C: the soft collision's object and zone
    m_SoftCol.init(object);
    if (skeleton_) {
        ai.SKL_GlobalGet(skeleton_, kHead, &head_);
        ai.SKL_GlobalGet(skeleton_, kCamBox, &camBox_);
    }

    pitch_ = 0.0f;
    lookDirty_ = true;
    look_ = object->sightGet();     // vt+0x2C
    lookUp_ = object->bankingGet();  // vt+0x34
    viewMode_ = 0;                      // +0xB3C

    // The aiming IK's table (+0x70C..+0x790): its bones (human_puppet_third_ik.cpp's), the
    // fields' curves and speeds, the turns 0
    for (auto& a : spineAngles_) a[0] = a[1] = 0.0f;
    shoulderAngles_[0] = shoulderAngles_[1] = 0.0f;
    m_Aiming_Blend_Factor = 0.0f;         // +0x5DC
    aimRoom_ = 3.402822e+38f;    // +0xAE0 (0x7F7FFFF8)
    headAngle_ = 0.0f;           // +0x794
    hammerLink_ = -1;  // +0x2F8
    frameLook_ = object->sightGet();  // +0xB2C
    humanEffectsReset();  // vt+0x1C4
}

void HumanPuppetThird::start() {
    // 0x1007F840: (0x101FFEF0: nothing) BeforeDestroy_CB (0x10073BD0 -> 0x10074AB0) on its AI modifier,
    // AfterAction_CB on the action kit (0x1000B2E0, id 0x2FFFF), the listener (+0x300) on event 0x2000
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackBeforeDestroy, modifier, &callbackBeforeDestroy);
    g_ai_EngineInterface->callbackAdd(actions_.kit(), ai::kCallbackAfterApply, modifier, &callbackAfterAction);
    if (g_LyNUserManagerInterface) g_LyNUserManagerInterface->userAdd(&user_, LyNUserManagerInterface::kObjectPassEnd);
}

void HumanPuppetThird::callbackBeforeDestroy(ai::Model* puppet) {
    // 0x10074AB0: UserManager vt+0x10 on the puppet's listener (+0x300)
    if (g_LyNUserManagerInterface)
        g_LyNUserManagerInterface->userRemove(&static_cast<HumanPuppetThird*>(puppet)->user_);
}

void HumanPuppetThird::callbackAfterAction(ai::Model* puppet) {
    // 0x1007CED0 -> 0x1007D9D0
    auto* p = static_cast<HumanPuppetThird*>(puppet);
    if (p->skeleton_) g_AIFunctionTable->SKL_GlobalGet(p->skeleton_, kCamBox, &p->camBox_);
}

void HumanPuppetThird::update(f32 dt) {
    // vt+0x48 (0x10071BE0 -> 0x10272E20): the delegate
    delegateRun();

    // vt+0x4C (0x10271390): the kit merge when asked (+0x2A8 -> vt+0x190), the ground timer
    // (vt+0x160, 0x10272690), vt+0x6C, vt+0x78
    if (kitMergeRequested_) kitMerge();
    groundTimerUpdate(dt);
    movementStep(dt);
    animationStep(dt);
}

void HumanPuppetThird::movementStep(f32 dt) {
    // 0x1007F490
    m_Steering.sight(frame_, target_, dt, customFlags(), actions_.kit(), frameRates_);  // 0x1027E6E0 on +0xAE4
    const Gear::Vec3 pos = object->posGet();  // vt+0x18
    frame_.m[12] = pos.x;
    frame_.m[13] = pos.y;
    frame_.m[14] = pos.z;
    yawSpeed_ = frameRates_[0];  // +0x268 = +0xB24
    const f32 oldPitch = pitch_;
    f32 p = std::asin(target_.look.z);  // +0x94
    if (p - -1.0471976f < 0.0f) p = -1.0471976f;
    if (1.0471976f - p < 0.0f) p = 1.0471976f;
    pitch_ = p;
    lookDirty_ = true;
    pitchSpeed_ = (p - oldPitch) / dt;  // +0x26C
    Gear::Vec3 push{};  // DAT_1039A3B0
    if (m_SoftCol.applied()) push = m_SoftCol.compute(1.0f);  // 0x10012C60, 0x10012D00

    // The target's sight (+0x74) kept on the object's while it's within 0.8 rad of it (MTH_VecAngle
    // about the object's banking, 0x10300540); past it followed (slerp, 0x10300CA0) from the
    // object's at 1 / s the first frame, then 40 / s until within 0.3 rad
    Gear::Vec3 to = target_.dir;
    const f32 angle = std::fabs(signedAngle(target_.dir, object->sightGet(), object->bankingGet()));
    f32 rate;

    if (turning_) {
        rate = 40.0f;
        if (angle < 0.3f) turning_ = false;
    } else {
        if (angle < 0.8f)
            to = object->sightGet();
        else
            turning_ = true;
        rate = 1.0f;
    }

    target_.dir = vecSlerp(object->sightGet(), to, rate * dt, true);
    frameLook_ = vecSlerp(frameLook_, target_.look, dt * 15.0f, true);  // +0xB2C toward +0x8C

    // 0x1027F1E0: the object turned by the sight steering (its own rates, +0x204)
    Gear::Mat4 m;
    object->matrixGetM44(&m);  // vt+0x3C
    m_Steering.sight(m, target_, dt, customFlags(), actions_.kit());
    object->matrixSetM44(&m);  // vt+0x40
    m_Steering.update(dt, push, 0.0f);  // 0x1027F580
    speed_ = m_Steering.measuredSpeed();  // +0x264 = +0x500
    repulsiveZonesUpdate();             // 0x10276F90
}

void HumanPuppetThird::animationStep(f32 dt) {
    // 0x1007F2B0: the action request (0x102751A0 -> vt+0x134)
    actions_.request(dt, object);

    // The hammer (vt+0x1C0)
    if (!hammer_) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    MDF* kit = actions_.kit();
    if (kit && ai.ACT_CurNumSignalsGet(kit, 0x177A) > 0) {
        if (hammer_->controlRenderGet()) return;  // vt+0x70
        hammer_->controlRenderSet(true);          // vt+0x74(1)

        // Linked to RightProp1 (0x10272150) with the identity (0x1000C8C0) turned −π/2 about its
        // X then its Z rows (the cos / sin of −π/2 applied to rows 1 / 2, then 0 / 1)
        Gear::Mat4 o = Gear::Mat4::identity();
        const f32 c = std::cos(-1.5707964f), s = std::sin(-1.5707964f);
        f32* r = o.m;

        // rows 1 and 0 (the decompile's local_34 / local_44 pairs, then their cross terms)
        const f32 r0x = r[0], r0y = r[1], r0z = r[2], r1x = r[4], r1y = r[5], r1z = r[6];
        r[4] = r1x * c - r0x * s;
        r[0] = r1x * s + r0x * c;
        r[5] = r1y * c - r0y * s;
        r[1] = r1y * s + r0y * c;
        r[6] = r1z * c - r0z * s;
        r[2] = r1z * s + r0z * c;
        hammerLink_ = boneLink(hammer_, kRightProp1, &o);  // 0x10272150

        return;
    }

    if (!hammer_->controlRenderGet()) return;
    hammer_->controlRenderSet(false);
    hammerUnlink();  // 0x102722D0
}

void HumanPuppetThird::lookRebuild() {
    // 0x1007F0C0: the frame's up (vt+0xEC) turned by −pitch about its X axis (vt+0xE4, 0x10301500),
    // the look the cross of X with it
    if (!lookDirty_) return;
    const Gear::Vec3 x = frameAxis(0);
    lookUp_ = rotateCW(frameAxis(2), pitch_ * -1.0f, x);
    lookDirty_ = false;
    look_ = {lookUp_.y * x.z - lookUp_.z * x.y, lookUp_.z * x.x - lookUp_.x * x.z, lookUp_.x * x.y - lookUp_.y * x.x};
}

Gear::Vec3 HumanPuppetThird::look() {
    lookRebuild();
    return look_;
}

Gear::Vec3 HumanPuppetThird::lookUp() {
    lookRebuild();
    return lookUp_;
}

void HumanPuppetThird::lookSet(Gear::Vec3 look, Gear::Vec3 up, f32 pitch) {
    // 0x1007F1B0
    look_ = look;
    lookUp_ = up;
    pitch_ = pitch;
}

void HumanPuppetThird::place(const SteeringTarget& cmd) {
    // 0x1007F280: 0x10072BF0, the steering's reset (0x10282410), the object's vt+0x3C
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    HumanPuppet::place(cmd);
    m_Steering.reset(cmd, dyn_, ai.TIME_GetDT(), object, groundTimer_, customFlags());
}

void HumanPuppetThird::kitMerge() {
    // 0x1007DBD0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    MDF* kit = actions_.kit();
    kitMergeRequested_ = false;
    MDF* source = kit;
    if (weapon_) source = ai.OBJ_MDFGetByID(weapon_->object, 0xF, 5);
    if (source) ai.ACT_KitMerge(kit, source, 0, 20, 100);
}

void HumanPuppetThird::setGait(int gait) {
    // 0x1007F080
    if (gait == 1) {
        m_Steering.running = true;  // +0x512

        // (+0xB40 = 0)
        gait_ = 1;
        return;
    }

    if (gait == 0 || gait == 2) m_Steering.running = false;
    gait_ = gait;
}

void HumanPuppetThird::jump(f32 vz) {
    // 0x1007EFC0
    jumped_ = true;
    Gear::Vec3 v;
    g_AIFunctionTable->DYN_SpeedGet(dyn_, &v);
    v.z = vz;
    g_AIFunctionTable->DYN_SpeedSet(dyn_, &v);
}

void HumanPuppetThird::depthRangeSet(bool on, bool shapes) {
    // 0x1007F7D0: with a table and `shapes`, the outfit's draw masks asked for of the object's
    // Shape_Manager (0x100717c0; none, nothing) by 0x1007F720 (its +0xA0 / +0xA1 / +0xA2, which its
    // update applies, 0x1027B950); else the object's visuals (0x10275430)
    if (table_ && shapes) {
        if (Shape_Manager* manager = instanceOf<Shape_Manager>(object)) manager->drawMasksSet(on, shapes, object);
        return;
    }

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const i64 n = ai.OBJ_MdfCountGet(object);
    for (i64 r = 0; r < n; r++)
        if (MDF* m = ai.OBJ_MdfByRankGet(object, r); m && ai.MDF_GetType(m) == 3)
            ai.VIS_DrawMaskSet(m, on ? 0x100 : 0, on ? 0 : 0x100);
}

void HumanPuppetThird::stateFrom(Puppet& old) {
    // 0x1007F260
    HumanPuppet::stateFrom(old);
    m_Aiming_Blend_Factor = 0.0f;  // +0x5DC
}

}  // namespace Rabbids
