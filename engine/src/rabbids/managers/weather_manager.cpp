#include "rabbids/managers/weather_manager.h"

#include <algorithm>
#include <cmath>

#include "rabbids/curves.h"
#include "rabbids/class_registration.h"
#include "rabbids/camera/cam_base_camera.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/ai_manager.h"
#include "rabbids/managers/enemy_manager.h"
#include "rabbids/managers/shape_manager.h"
#include "rabbids/player/human_puppet_third/human_puppet_third.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/puppet/human_puppet.h"
#include "rabbids/scripts/methods.h"
#include "rabbids/tuning.h"

namespace rabbids {
namespace {

zd_OBJ* live(zd_OBJRef* ref) { return ref ? g_AIFunctionTable->SCR_ObjRefResolve(ref) : nullptr; }

void forModifiers(zd_OBJ* object, auto&& fn) {
    if (!object) return;
    const auto& ai = *g_AIFunctionTable;
    const i64 n = ai.OBJ_MdfCountGet(object);
    for (i64 i = 0; i < n; ++i)
        if (zd_MDF* m = ai.OBJ_MdfByRankGet(object, i)) fn(m, ai.MDF_GetType(m));
}

i32 stop(ai::Model* m, const reflx::zd_MethodParams*) {
    if (auto* w = dynamic_cast<WeatherManager*>(m)) w->stateSet(0);  // 0x102B7F50 -> 0x102B8510
    return 0;
}

i32 light(ai::Model* m, const reflx::zd_MethodParams*) {
    if (auto* w = dynamic_cast<WeatherManager*>(m)) w->stateSet(1);  // 0x102B7F20 -> 0x102B84C0
    return 0;
}

i32 heavy(ai::Model* m, const reflx::zd_MethodParams*) {
    if (auto* w = dynamic_cast<WeatherManager*>(m)) w->stateSet(2);  // 0x102B7EF0 -> 0x102B8470
    return 0;
}

i32 isRaining(ai::Model* m, const reflx::zd_MethodParams*) {
    const auto* w = dynamic_cast<WeatherManager*>(m);
    return w && w->state() > 0 ? 1 : 0;  // 0x102B9210
}

reflx::zd_Method g_methods[] = {
    {"Exec_StopWeather", 0, 0, &stop},
    {"Exec_LightWeather", 0, 0, &light},
    {"Exec_HeavyWeather", 0, 0, &heavy},
    {"Test_IsRaining", 0, 0, &isRaining},
};

}  // namespace

WeatherManager::WeatherManager(const reflx::View& values) {
    const Tuning t(values, kClassName);  // 0x102B80E0; instance over class defaults
    lightTime_ = t.f("m_Weather_Time_LightWeather");
    heavyTime_ = t.f("m_Weather_Time_HeavyWeather");
    objectAlpha_ = {curveGet(t.key("m_Weather_Objects_LightAlphaCoeff")),
                    curveGet(t.key("m_Weather_Objects_HeavyAlphaCoeff"))};
    coneAlpha_ = {curveGet(t.key("m_Weather_Cone_LightAlphaCoeff")), curveGet(t.key("m_Weather_Cone_HeavyAlphaCoeff"))};
    insideAlpha_ = {curveGet(t.key("m_Weather_Inside_LightAlphaCoeff")),
                    curveGet(t.key("m_Weather_Inside_HeavyAlphaCoeff"))};
    splashCoeff_ = {curveGet(t.key("m_Weather_SSG_LightCoeff")), curveGet(t.key("m_Weather_SSG_HeavyCoeff"))};
    coneBlendIn_ = t.f("m_Weather_Cone_BlendIn");
    coneBlendOut_ = t.f("m_Weather_Cone_BlendOut");
    insideBlendIn_ = t.f("m_Weather_Inside_BlendIn");
    insideBlendOut_ = t.f("m_Weather_Inside_BlendOut");
    cameraRainKey_ = t.key("m_VFX_Camera_Rain");
    cameraRainDrcKey_ = t.key("m_VFX_Camera_Rain_DRC");
    onLensKey_ = t.key("m_VFX_Camera_Rain_OnLens");
    cameraAngle_ = curveGet(t.key("m_VFX_Camera_Angle"));
    onLensAngle_ = t.f("m_OnLens_Angle");
    onLensDelay_ = t.f("m_OnLens_Delay");
    onLensDelayCurrent_ = t.f("m_OnLens_DelayCurrent");
}

WeatherManager::~WeatherManager() {
    if (shelterPath_) shelterPath_->zd_Release();
    if (AIManager* m = AIManager::instance(); m && m->weather() == this) m->weatherSet(nullptr);
}

WeatherManager* WeatherManager::instance() {
    const AIManager* m = AIManager::instance();
    return m ? m->weather() : nullptr;
}

u32 WeatherManager::cameraRainSerial() const {
    zd_OBJ* o = live(cameraRain_);
    return o ? o->zd_DebugSerialGet() : 0;
}

bool WeatherManager::cameraRainRendered() const {
    zd_OBJ* o = live(cameraRain_);
    return o && o->zd_ControlRenderGet();
}

f32 WeatherManager::coneLightAlpha() const { return coneLight_; }
f32 WeatherManager::coneHeavyAlpha() const { return coneHeavy_; }

namespace {

i32 activeLayers(zd_OBJ* o) {
    zd_MDF* v = o ? g_AIFunctionTable->OBJ_MDFGet(o, 3, 0) : nullptr;
    zd_MAT* m = v ? g_AIFunctionTable->VIS_MaterialGet(v) : nullptr;
    i32 active = 0;

    for (i64 sub = 0, n = m ? g_AIFunctionTable->MAT_SubCountGet(m) : 0; sub < n; ++sub) {
        const i64 inst = g_AIFunctionTable->MATANIM_CreateInstanceAnim(v, sub);
        for (i64 layer = 0, count = inst ? g_AIFunctionTable->MATANIM_GetInt(inst, 0, 0x10000002) : 0; layer < count;
             ++layer)
            active += g_AIFunctionTable->MATANIM_GetInt(inst, layer, 0x10000001) != 0;
    }

    return active;
}

}  // namespace

i32 WeatherManager::cameraRainActiveLayers() const { return activeLayers(live(cameraRain_)); }

bool WeatherManager::drcRainRendered() const {
    zd_OBJ* o = live(cameraRainDrc_);
    return o && o->zd_ControlRenderGet();
}

i32 WeatherManager::drcRainActiveLayers() const { return activeLayers(live(cameraRainDrc_)); }

f32 WeatherManager::drcRainScale() const {
    zd_OBJ* o = live(cameraRainDrc_);
    if (!o) return 0.0f;
    core::Mat4 m;
    o->zd_MatrixGetM44(&m);

    return std::sqrt(m.at(0, 0) * m.at(0, 0) + m.at(1, 0) * m.at(1, 0) + m.at(2, 0) * m.at(2, 0));
}

u32 WeatherManager::cameraRainGroups() const {
    zd_OBJ* o = live(cameraRain_);
    zd_MDF* v = o ? g_AIFunctionTable->OBJ_MDFGet(o, 3, 0) : nullptr;
    zd_MAT* m = v ? g_AIFunctionTable->VIS_MaterialGet(v) : nullptr;
    u32 groups = 0;

    for (i64 sub = 0, n = m ? g_AIFunctionTable->MAT_SubCountGet(m) : 0; sub < n; ++sub) {
        const i64 inst = g_AIFunctionTable->MATANIM_CreateInstanceAnim(v, sub);
        for (i64 layer = 0, count = inst ? g_AIFunctionTable->MATANIM_GetInt(inst, 0, 0x10000002) : 0; layer < count;
             ++layer)
            groups |= u32(g_AIFunctionTable->MATANIM_CustomBitsGet(v, sub, layer));
    }

    return groups;
}

void WeatherManager::methodsRegister() { rabbids::methodsRegister(kClassName, g_methods); }

void WeatherManager::zd_Reset() {
    // 0x102B85C0: the weather returns dry at world reinit, forced to update once (+0xE3); the
    // next MapOverwriter init may choose light or heavy for its world. The DRC camera gate goes
    // off (0x102B8A60(0): its rain hidden), the lists are rebuilt as after a load (0x102B8750) and
    // the visuals stop (0x102B8F00).
    target_ = previous_ = 0;
    value_ = lightAlpha_ = heavyAlpha_ = 0.0f;
    changed_ = active_ = outside_ = false;
    lensLatch_ = lensLatched_ = zeroed_ = false;
    insideValue_ = insideGoal_ = coneValue_ = coneGoal_ = coneLight_ = coneHeavy_ = 0.0f;
    onLensEmitterMask_ = 0;

    // (+0x120 cleared; the host releases its path)
    if (shelterPath_) {
        shelterPath_->zd_Release();
        shelterPath_ = nullptr;
    }

    forceUpdate_ = true;
    drcGateSet(false);
    zd_AreaLoaded();
    deactivate();
}

void WeatherManager::zd_Init() {
    if (AIManager* m = AIManager::instance()) m->weatherSet(this);  // 0x102BB1C0

    // The reflected object fields +0x60/+0x68/+0x78 point into the camera rain
    // kit world. zd_LevelObjectGet materialises those placed objects on this host.
    if (zd_OBJ* o = cameraRainKey_ ? g_ai_EngineInterface->zd_LevelObjectGet(cameraRainKey_) : nullptr)
        cameraRain_ = g_AIFunctionTable->OBJ_ObjRefGet(o);
    if (zd_OBJ* o = cameraRainDrcKey_ ? g_ai_EngineInterface->zd_LevelObjectGet(cameraRainDrcKey_) : nullptr)
        cameraRainDrc_ = g_AIFunctionTable->OBJ_ObjRefGet(o);
    if (zd_OBJ* o = onLensKey_ ? g_ai_EngineInterface->zd_LevelObjectGet(onLensKey_) : nullptr)
        onLens_ = g_AIFunctionTable->OBJ_ObjRefGet(o);

    // [I, T106] The kit's camera objects render from load (control 0x10); the manager's first,
    // forced update hides the cone (0x102B9BE0 at 0) and keeps the lens rendered. The host hides
    // them as it materialises them, so a view whose AI doesn't update leaves them out.
    for (zd_OBJRef* ref : {cameraRain_, cameraRainDrc_, onLens_})
        if (zd_OBJ* o = live(ref)) o->zd_ControlRenderSet(false);
}

void WeatherManager::listsRebuild() {
    // 0x102B8750: two LST lists, capped to their byte count before iteration.
    const auto& ai = *g_AIFunctionTable;
    for (i64 list = 5; list <= 6; ++list) {
        auto& refs = lists_[size_t(list - 5)];
        refs.clear();
        const i64 n = ai.LST_ObjectNbGet(list, 0) & 0xFF;
        for (i64 i = 0; i < n; ++i)
            if (zd_OBJ* o = ai.LST_ObjectGet(list, 0, i, 0)) refs.push_back(ai.OBJ_ObjRefGet(o));
    }
}

void WeatherManager::zd_AreaLoaded() {
    // 0x102B8750 (from 0x10284D70 after a streamed load, and from the reset): the lists rebuilt,
    // the weather stopped over them (0x102B8F00, 0x102BACF0, 0x102BAB30) and, when it was
    // raining, started again at the same state (+0xE5 cleared, 0x102B8BB0 while inactive) with
    // nothing as the previous one
    listsRebuild();
    const i32 was = target_;
    previous_ = was;
    target_ = 0;
    changed_ = true;
    deactivate();
    particlesSet();
    broadcast();
    if (!was) return;
    changed_ = true;
    zeroed_ = false;
    previous_ = target_;
    target_ = was == 1 ? 1 : 2;
    if (!active_) {
        active_ = true;
        activate();
    }

    particlesSet();
    broadcast();
}

void WeatherManager::activate() {
    // 0x102B8BB0: the list-5 visuals apply and render, unless the object has a class-86 splash
    // modifier, and its particle systems select their light or heavy emitters (0x102B8E00); the
    // list-6 visuals apply and render.
    for (size_t list = 0; list < lists_.size(); ++list)
        for (zd_OBJRef* r : lists_[list]) {
            zd_OBJ* o = live(r);
            if (!o) continue;
            const bool splash = list == 0 && g_AIFunctionTable->OBJ_MDFGet(o, 0x56, 0) != nullptr;
            forModifiers(o, [&](zd_MDF* m, i64 type) {
                if (list == 0 && type == 10) particlesSelect(m);
                if (type == 3 && !splash) {
                    g_AIFunctionTable->MDF_ControlApplySet(m, 1);
                    g_AIFunctionTable->MDF_ControlRenderSet(m, 1);
                }
            });
        }
    active_ = true;
}

void WeatherManager::deactivate() {
    // 0x102B8F00: +0xE2 cleared; the list-5 particle systems stop every emitter, and their visuals
    // stop unless the object has a class-86 splash modifier or custom bit 0x20 (the surface
    // spawner); the list-6 visuals always stop.
    active_ = false;
    for (size_t list = 0; list < lists_.size(); ++list)
        for (zd_OBJRef* r : lists_[list]) {
            zd_OBJ* o = live(r);
            if (!o) continue;
            const bool splash = list == 0 && g_AIFunctionTable->OBJ_MDFGet(o, 0x56, 0) != nullptr;
            forModifiers(o, [&](zd_MDF* m, i64 type) {
                if (type == 10 && list == 0) {
                    const i64 n = g_AIFunctionTable->MDF_Geti(m, 0x32, 0);
                    for (i64 i = 0; i < n; ++i) g_AIFunctionTable->MDF_Seti(m, 0x3A, i, 0);
                }

                if (type == 3 && !splash && (list == 1 || !(g_AIFunctionTable->OBJ_CustomBitsGet(o) & 0x20))) {
                    g_AIFunctionTable->MDF_ControlApplySet(m, 0);
                    g_AIFunctionTable->MDF_ControlRenderSet(m, 0);
                }
            });
        }
}

void WeatherManager::particlesSelect(zd_MDF* par) {
    // 0x102B8E00: emitter ID 1 (PAR_SubFX_Geti key 0x3F, 0x84A030 -> +8) emits in light rain,
    // ID 2 in heavy rain; the others are left alone.
    const auto& ai = *g_AIFunctionTable;
    const i64 n = ai.MDF_Geti(par, 0x32, 0);
    for (i64 i = 0; i < n; ++i) {
        const i64 sub = ai.MDF_Geti(par, 0x33, i);
        const i64 id = ai.PAR_SubFX_Geti(sub, 0x3F, 0);
        if (id == 1)
            ai.PAR_SubFX_Seti(sub, 0x3A, 0, target_ == 1 ? 1 : 0);
        else if (id == 2)
            ai.PAR_SubFX_Seti(sub, 0x3A, 0, target_ == 2 ? 1 : 0);
    }
}

void WeatherManager::particlesSet() {
    // 0x102BACF0, at each state change: every emitter of the list-5 particle systems off when dry,
    // only ID 1 in light rain, every ID but 1 in heavy rain.
    for (zd_OBJRef* r : lists_[0])
        forModifiers(live(r), [&](zd_MDF* m, i64 type) {
            if (type != 10) return;
            const i64 n = g_AIFunctionTable->MDF_Geti(m, 0x32, 0);
            for (i64 i = 0; i < n; ++i) {
                const i64 sub = g_AIFunctionTable->MDF_Geti(m, 0x33, i);
                bool on = false;
                if (target_ == 1)
                    on = g_AIFunctionTable->PAR_SubFX_Geti(sub, 0x3F, 0) == 1;
                else if (target_ != 0)
                    on = g_AIFunctionTable->PAR_SubFX_Geti(sub, 0x3F, 0) != 1;
                g_AIFunctionTable->PAR_SubFX_Seti(sub, 0x3A, 0, on ? 1 : 0);
            }
        });
}

void WeatherManager::stateSet(i32 target) {
    // Light and heavy (0x102B84C0 / 0x102B8470; the MapOverwriter's 0x102B8700 / 0x102B8570):
    // the old state kept, changed, +0xE5 cleared, the visuals started while inactive. Stop
    // (0x102B8510 / 0x102B91D0): the visuals stopped at once. Then 0x102BACF0 and 0x102BAB30.
    target = std::clamp(target, 0, 2);
    previous_ = target_;
    target_ = target;
    changed_ = true;
    if (target_) {
        zeroed_ = false;
        if (!active_) {
            active_ = true;
            activate();
        }
    } else {
        deactivate();
    }

    particlesSet();
    broadcast();
}

void WeatherManager::shelterUpdate() {
    // 0x102B8330: active view-0 player's actor is projected onto layer 5. A near
    // point means outside/exposed (+0xE0=1); 0x102B9220 sends the cone there,
    // with the inside-view cards off. The two squared-distance thresholds are
    // the DLL's 0.05 horizontally and 1.5 vertically.
    const PlayerManager* pm = PlayerManager::instance();
    const zd_Player* player = pm ? pm->player(0) : nullptr;
    if (!player || !player->actor) return;
    outside_ = false;
    if (!shelterPath_ && g_navigation_Interface) shelterPath_ = g_navigation_Interface->zd_PathNew();
    if (shelterPath_) {
        navigation::zd_ProjectionRequest req;  // 0x100A6BC0
        req.pos = player->actor->object->zd_PosGet();
        req.surface = -1;
        req.layer = 5;
        core::Vec3 projected;
        if (shelterPath_->zd_Project(&req, &projected)) {
            const f32 dx = projected.x - req.pos.x, dy = projected.y - req.pos.y, dz = projected.z - req.pos.z;
            outside_ = dz * dz < 1.5f && dx * dx + dy * dy < 0.05f;
        }
    }
}

namespace {

// The actor's puppet (+0xBC) and the main one it hands out (vt+0x94(0): itself in the campaign),
// whose object's Shape_Manager (0x100717C0) takes the rain channels
HumanPuppet* mainPuppet(PlayableActor* actor) {
    HumanPuppet* p = actor ? actor->puppet() : nullptr;
    return p ? dynamic_cast<HumanPuppet*>(p->puppetOfKind(0)) : nullptr;
}

Shape_Manager* mainShapes(PlayableActor* actor) {
    HumanPuppet* p = mainPuppet(actor);
    return p && p->object ? instanceOf<Shape_Manager>(p->object) : nullptr;
}

}  // namespace

void WeatherManager::broadcast() {
    // 0x102BAB30: the enemy manager's channel switch (0x10292900) for the old state's channel,
    // off, and the new one's, on; then each active player (0x102DB610) whose main puppet's object
    // has a Shape_Manager: the old channel off, and the held weapon dry (0x100E1EC0(0, 0)) when
    // dry, else the new channel and the weapon wet as the player stands outside (+0xE0), and a
    // third-person main puppet (0x102B7E50: its object's HumanPuppetThird, 8DD9F12E) whose rain
    // item (FX item 1, +0x63C) doesn't run started (0x1007E9E0(1)) with its light or heavy
    // emitters (0x1007E8C0). A stop leaves that item running (known-bugs #168).
    const i32 prev = previous_ == 1 || previous_ == 2 ? previous_ : 0;
    const i32 next = target_ == 1 || target_ == 2 ? target_ : 0;
    if (EnemyManager* enemies = EnemyManager::instance()) {
        if (prev) enemies->weatherChannelSet(prev, false);
        if (next) enemies->weatherChannelSet(next, true);
    }

    const PlayerManager* pm = PlayerManager::instance();
    const zd_Player* player = pm ? pm->player(0) : nullptr;
    PlayableActor* actor = player ? player->actor : nullptr;
    Shape_Manager* shapes = mainShapes(actor);

    if (!shapes) return;
    if (prev) shapes->channelSet(prev, false, 0x7F);
    if (!next) {
        actor->weatherWeaponSet(false, 0);
        return;
    }

    shapes->channelSet(next, outside_, 0x7F);
    actor->weatherWeaponSet(outside_, next);
    if (auto* third = dynamic_cast<HumanPuppetThird*>(mainPuppet(actor)); third && !third->fxItemRunning(1)) {
        third->fxItemStart(1);
        third->fxRainPhase(target_ == 1, target_ == 2);
    }
}

void WeatherManager::playersExposure(bool exposed, i32 channel) {
    // 0x102B9220 while it rains, each active player with a main puppet: under cover the held
    // weapon dry (0x100E1EC0(0, 0)) and the channel off; outside the weapon wet
    // (0x100E1EC0(1, channel)) and the channel on (0x1027B550 on its Shape_Manager). A
    // third-person main puppet's rain item (FX item 1): stopped under cover (0x1007EAB0(1));
    // outside started while it doesn't run (0x1007E9E0(1)) and its emitters set each update
    // (0x1007E8C0).
    const PlayerManager* pm = PlayerManager::instance();
    const zd_Player* player = pm ? pm->player(0) : nullptr;
    PlayableActor* actor = player ? player->actor : nullptr;

    if (!mainPuppet(actor) || !channel) return;
    actor->weatherWeaponSet(exposed, exposed ? channel : 0);
    if (Shape_Manager* shapes = mainShapes(actor)) shapes->channelSet(channel, exposed, 0x7F);
    auto* third = dynamic_cast<HumanPuppetThird*>(mainPuppet(actor));  // 0x102B7E50
    if (!third) return;
    if (!exposed) {
        third->fxItemStop(1);
        return;
    }

    if (!third->fxItemRunning(1)) third->fxItemStart(1);
    third->fxRainPhase(target_ == 1, target_ == 2);
}

void WeatherManager::insideMaterialsUpdate(f32 dt) {
    // 0x102B9F80: the inside-view objects' value (+0x114) blends to its goal (+0x118) at the
    // kit's in rate under cover, out rate outside, snaps within 0.1, clamps to 0..2, and drives
    // the list-6 objects' light and heavy layers through the same two .mta curves.
    const f32 rate = outside_ ? insideBlendOut_ : insideBlendIn_;
    insideValue_ = g_AIFunctionTable->MTH_FloatBlend(insideValue_, insideGoal_, rate * dt);
    if (std::fabs(insideValue_ - insideGoal_) <= 0.1f) insideValue_ = insideGoal_;
    insideValue_ = std::clamp(insideValue_, 0.0f, 2.0f);
    const f32 light = evalCurve(insideAlpha_[0], insideValue_, 0.0f);
    const f32 heavy = evalCurve(insideAlpha_[1], insideValue_, 0.0f);
    for (zd_OBJRef* r : lists_[1]) materialSet(live(r), light, heavy);
}

void WeatherManager::coneUpdate(f32 dt) {
    // 0x102B9BE0: the camera cone's value (+0x104) blends to its goal (+0x108) at the kit's in
    // rate under cover, out rate outside, snaps within 0.1 and clamps to 0..2; the cone renders
    // from above 0 and hides at 0, and its first visual's light and heavy layers take the cone
    // curves (+0x50/+0x58, kept at +0xFC/+0x100). The DRC cone (+0x68) shows with it while its gate
    // (+0x11C) is on and hides with it whatever the gate; its layers aren't set here (the call
    // fetches its visual and drops it: they keep what the gate's opening gave, known-bugs #167).
    zd_OBJ* drc = live(cameraRainDrc_);
    const bool drcOn = drc && drcGate_;
    zd_OBJ* rain = live(cameraRain_);
    zd_MDF* visual = rain ? g_AIFunctionTable->OBJ_MDFGet(rain, 3, 0) : nullptr;

    if (!visual) return;
    const f32 rate = outside_ ? coneBlendOut_ : coneBlendIn_;
    coneValue_ = g_AIFunctionTable->MTH_FloatBlend(coneValue_, coneGoal_, rate * dt);
    if (std::fabs(coneValue_ - coneGoal_) <= 0.1f) coneValue_ = coneGoal_;
    coneValue_ = std::clamp(coneValue_, 0.0f, 2.0f);
    coneLight_ = evalCurve(coneAlpha_[0], coneValue_, 0.0f);
    coneHeavy_ = evalCurve(coneAlpha_[1], coneValue_, 0.0f);
    if (coneValue_ > 0.0f && !g_AIFunctionTable->OBJ_IsRender(rain)) {
        rain->zd_ControlRenderSet(true);
        if (drcOn) drc->zd_ControlRenderSet(true);
    }

    if (coneValue_ == 0.0f && g_AIFunctionTable->OBJ_IsRender(rain)) {
        rain->zd_ControlRenderSet(false);
        if (drc) drc->zd_ControlRenderSet(false);
    }

    visualMaterialSet(visual, coneLight_, coneHeavy_);
}

void WeatherManager::drcGateSet(bool on) {
    // 0x102B8A60, at the end of every aim application's activation (APPAim, 0x101DB490: the scope,
    // the binoculars, the scanner) and off at the reset: the gate (+0x11C), the DRC cone rendered
    // or not, and when on its first visual's layers at the cone's last alphas (+0xFC/+0x100)
    drcGate_ = on;
    zd_OBJ* drc = live(cameraRainDrc_);
    if (!drc) return;
    drc->zd_ControlRenderSet(on);
    if (!on) return;
    visualMaterialSet(g_AIFunctionTable->OBJ_MDFGet(drc, 3, 0), coneLight_, coneHeavy_);
}

void WeatherManager::cameraPlace() {
    // 0x102B96F0, with an active player (0x102DBCF0(0)): the cone at the view of the player's camera
    // slot 0 (+0x38: vt+0x54's object, vt+0x18), the player's own camera even while an application's
    // (slot 1) holds the TV's view; its banking the actor's object's (vt+0x34), turned about
    // velocity x banking by the kit's angle curve at the actor's speed over its maximum (vt+0x6C /
    // vt+0x64) while the actor moves (vt+0x70); its sight its own (vt+0x2C), set again with the
    // banking (vt+0x38). A velocity along the banking leaves it as it is (both tests compare with
    // 1e-7). While the DRC gate is on with a camera in slot 1 (+0x3C, an aim application's), the
    // DRC cone goes to that camera's view plus 0.4 x its sight, scaled 7 (OBJ_ScaleSet), and takes
    // the cone's banking with that view's sight; without a slot-0 camera, to slot 1's view plus the
    // actor's sight (0x1019A180), unscaled.
    zd_OBJ* drc = live(cameraRainDrc_);
    const bool drcOn = drc && drcGate_;
    zd_OBJ* rain = live(cameraRain_);
    const PlayerManager* pm = PlayerManager::instance();
    const zd_Player* player = pm ? pm->player(0) : nullptr;

    if (!rain || !player) return;
    CAM_BaseCamera* camera = player->cameras[0];
    zd_OBJ* view = camera ? camera->viewObject() : nullptr;
    zd_OBJ* drcView = player->cameras[1] ? player->cameras[1]->viewObject() : nullptr;
    PlayableActor* actor = player->actor;

    if (view) {
        const core::Vec3 pos = view->zd_PosGet();
        rain->zd_PosSet(&pos);
        if (drcOn && drcView) {
            const core::Vec3 at = drcView->zd_PosGet() + drcView->zd_SightGet() * 0.4f;
            drc->zd_PosSet(&at);
            g_AIFunctionTable->OBJ_ScaleSet(drc, 7.0f, 7.0f, 7.0f);
        }
    } else {
        // FUN_1019A150: the actor's object's position, or the origin
        const core::Vec3 pos = actor && actor->object ? actor->object->zd_PosGet() : core::Vec3{};
        rain->zd_PosSet(&pos);
        if (drcOn && drcView) {
            // FUN_1019A180: the actor's object's sight, or zero
            const core::Vec3 sight = actor && actor->object ? actor->object->zd_SightGet() : core::Vec3{};
            const core::Vec3 at = drcView->zd_PosGet() + sight;
            drc->zd_PosSet(&at);
        }
    }

    if (!actor || !actor->object) return;
    const core::Vec3 velocity = actor->velocity();  // actor vt+0x70
    const core::Vec3 bank = actor->object->zd_BankingGet();
    const core::Vec3 sight = rain->zd_SightGet();

    auto nonzero = [](core::Vec3 v) {
        return std::fabs(v.x) > 1e-7f || std::fabs(v.y) > 1e-7f || std::fabs(v.z) > 1e-7f;
    };

    auto drcTurn = [&](const core::Vec3& banking) {
        if (!drcOn || !drcView) return;
        const core::Vec3 drcSight = drcView->zd_SightGet();
        drc->zd_BankingSightSet(&banking, &drcSight);
    };

    if (!nonzero(velocity)) {
        rain->zd_BankingSightSet(&bank, &sight);
        drcTurn(bank);
        return;
    }

    const HumanPuppet* puppet = actor->puppet();
    const f32 max = puppet ? puppet->maxSpeed() : 0.0f;          // vt+0x64 -> puppet +0xA4
    const f32 speed = puppet ? puppet->animationSpeed() : 0.0f;  // vt+0x6C -> puppet +0xAC
    const f32 angle = evalCurve(cameraAngle_, speed / max, 0.0f) * 0.017453292f;
    const core::Vec3 axis = core::cross(velocity, bank);

    if (!nonzero(axis)) return;

    // 0x10301500: the banking turned about the axis by the angle (right-handed)
    const core::Vec3 n = core::normalize(axis);
    const f32 c = std::cos(angle), s = std::sin(angle);
    const core::Vec3 along = n * core::dot(n, bank), across = bank - along;
    const core::Vec3 turned = along + across * c + core::cross(n, across) * s;

    rain->zd_BankingSightSet(&turned, &sight);
    drcTurn(turned);
}

void WeatherManager::onLensUpdate() {
    // 0x102BA5F0, with the lens object's particle systems and an active player's actor: the lens
    // 0.15 m along the puppet's look (vt+0xFC) from its cached head position (actor vt+0x5C ->
    // puppet vt+0xF0: the head frame's translation), turned to the look and its up (vt+0x100),
    // parented to the view of the actor's player's camera slot 0 (+0x328's +0x38, vt+0x54) and
    // rendered. Its six emitters (MDF_Geti 0x34 by ID, 0x75A0A0)
    // are (light: look/run/other, heavy: look/run/other); outside, the rain's run (behaviour 0x2D)
    // or the signed angle (0x10300540) between the main puppet's sight and the look, about the
    // puppet's X axis (vt+0xF8 -> OBJ vt+0x24), against m_OnLens_Angle picks one, under cover none.
    const auto& ai = *g_AIFunctionTable;
    zd_OBJ* lens = live(onLens_);
    const i64 count = lens ? ai.OBJ_MdfCountGetByType(lens, 10) : 0;
    const PlayerManager* pm = PlayerManager::instance();
    const zd_Player* player = pm ? pm->player(0) : nullptr;
    PlayableActor* actor = player ? player->actor : nullptr;

    if (!lens || count <= 0 || !actor || !actor->object) return;
    HumanPuppet* puppet = actor->puppet();
    const core::Vec3 look = puppet ? puppet->look() : actor->object->zd_SightGet();
    core::Vec3 eye;

    if (puppet) {
        const core::Mat4& h = puppet->headFrameCached();
        eye = {h.at(0, 3), h.at(1, 3), h.at(2, 3)};
    } else {
        eye = actor->object->zd_PosGet();
    }

    const core::Vec3 at = eye + look * 0.15f;
    lens->zd_PosSet(&at);
    const core::Vec3 up = puppet ? puppet->lookUp() : actor->object->zd_BankingGet();
    lens->zd_SightBankingSet(&look, &up);
    CAM_BaseCamera* camera = actor->player() ? actor->player()->cameras[0] : nullptr;
    if (zd_OBJ* view = camera ? camera->viewObject() : nullptr) ai.OBJ_HieSetFather(lens, view);
    if (!ai.OBJ_IsRender(lens)) lens->zd_ControlRenderSet(true);

    i32 id = 0;
    Puppet* main = puppet ? puppet->puppetOfKind(0) : nullptr;
    if (main && outside_ && main->object) {
        const core::Vec3 sight = main->object->zd_SightGet();
        const core::Vec3 right = puppet->object->zd_XAxisGet();

        // 0x10300540: acos of the clamped normalised dot (0 for a zero vector), negative when
        // the X axis and sight x look point apart
        const f32 len2 = core::dot(sight, sight) * core::dot(look, look);
        const f32 d = std::clamp(len2 > 0.0f ? core::dot(sight, look) / std::sqrt(len2) : 0.0f, -1.0f, 1.0f);
        f32 angle = std::acos(d);

        if (core::dot(right, core::cross(sight, look)) < 0.0f) angle = -angle;
        const bool running = actor->isRunning(0x2D);
        const bool ahead = angle <= onLensAngle_ * 0.017453292f;
        if (target_ == 1 || target_ == 2) {
            id = (target_ - 1) * 3 + (running ? 2 : ahead ? 1 : 3);
            if (!running) {
                if (ahead && lensLatch_) lensLatch_ = false, lensLatched_ = true;  // +0xE4 -> +0xE6
                if (!ahead) lensLatch_ = true;
            }
        }
    }

    onLensEmitterMask_ = 0;
    for (i64 rank = 0; rank < count; ++rank) {
        zd_MDF* par = ai.OBJ_MDFGet(lens, 10, rank);
        if (!par || !main) continue;
        for (i64 emitter = 1; emitter <= 6; ++emitter) {
            const i64 sub = ai.MDF_Geti(par, 0x34, emitter);
            if (!sub) continue;
            ai.PAR_SubFX_Seti(sub, 0x3A, 0, emitter == id ? 1 : 0);
            if (ai.PAR_SubFX_Geti(sub, 0xD, 0)) onLensEmitterMask_ |= 1u << emitter;
        }
    }
}

void WeatherManager::visualMaterialSet(zd_MDF* visual, f32 light, f32 heavy) {
    // 0x102BA240 on each of a visual's material instances: a level whose material-animation custom
    // bits have 1 (light) is switched off at a light value of at most 1e-7, on above it while the
    // target is below 2 (left alone in heavy rain), and takes the value as its opacity
    // (MATANIM_SetFloat 0x10006) unless its class is K3D_material_Refraction; bit 2 (heavy) the
    // same with the heavy value, switched on while the target is above 1.
    const auto& ai = *g_AIFunctionTable;
    zd_MAT* material = visual ? ai.VIS_MaterialGet(visual) : nullptr;
    if (!material) return;
    const i64 subs = ai.MAT_SubCountGet(material);
    for (i64 sub = 0; sub < subs; ++sub) {
        const i64 inst = ai.MATANIM_CreateInstanceAnim(visual, sub);
        if (!inst) continue;
        const i64 levels = ai.MATANIM_GetInt(inst, 0, 0x10000002);
        for (i64 level = 0; level < levels; ++level) {
            if (ai.MATANIM_CustomBitsGet(visual, sub, level) & 1) {
                if (!(std::fabs(light) > 1e-7f))
                    ai.MATANIM_SetInt(inst, i32(level), 0x10000001, 0);
                else if (target_ < 2)
                    ai.MATANIM_SetInt(inst, i32(level), 0x10000001, 1);
                if (!ai.MATANIM_TestType(inst, level, "K3D_material_Refraction"))
                    ai.MATANIM_SetFloat(inst, level, 0x10006, light);
            }

            if (ai.MATANIM_CustomBitsGet(visual, sub, level) & 2) {
                if (!(std::fabs(heavy) > 1e-7f))
                    ai.MATANIM_SetInt(inst, i32(level), 0x10000001, 0);
                else if (target_ > 1)
                    ai.MATANIM_SetInt(inst, i32(level), 0x10000001, 1);
                if (!ai.MATANIM_TestType(inst, level, "K3D_material_Refraction"))
                    ai.MATANIM_SetFloat(inst, level, 0x10006, heavy);
            }
        }
    }
}

void WeatherManager::materialSet(zd_OBJ* object, f32 light, f32 heavy) {
    // 0x102BA420 / 0x102B9F80: each of an object's visuals (class 3)
    forModifiers(object, [&](zd_MDF* m, i64 type) {
        if (type == 3) visualMaterialSet(m, light, heavy);
    });
}

void WeatherManager::materialsUpdate() {
    // 0x102BA420: the list-5 objects' layers at the object curves' alphas (+0xEC, +0xF0)
    for (zd_OBJRef* r : lists_[0]) materialSet(live(r), lightAlpha_, heavyAlpha_);
}

void WeatherManager::splashesUpdate() {
    // 0x102BAF10: list-5 class-86 surface splash modifiers carry one or more
    // subsystem IDs (MDF_Geti 4). Each receives the kit curve's coefficient
    // in parameter 6 and an enable bit in parameter 2.
    const f32 alpha[2] = {evalCurve(splashCoeff_[0], value_, 0.0f), evalCurve(splashCoeff_[1], value_, 0.0f)};
    const auto& ai = *g_AIFunctionTable;
    for (zd_OBJRef* ref : lists_[0])
        forModifiers(live(ref), [&](zd_MDF* m, i64 type) {
            if (type != 0x56) return;
            const i64 count = ai.MDF_Geti(m, 3, 0);
            for (i64 i = 0; i < count; ++i) {
                const i64 id = ai.MDF_Geti(m, 4, i);
                if (id != 1 && id != 2) continue;
                const f32 v = alpha[id - 1];
                ai.MDF_Seti(m, 2, i, v != 0.0f ? 1 : 0);
                ai.MDF_Setf(m, 6, i, v);
            }
        });
}

void WeatherManager::soundParamsUpdate() {
    // 0x102BB140: global SLib user-insert sources 0x9B and 0x9C.
    g_AIFunctionTable->SND_InstanceParamSet(-1, 0x9B, value_ - 1.0f);
    g_AIFunctionTable->SND_InstanceParamSet(-1, 0x9C, outside_ ? 1.0f : 0.0f);
}

void WeatherManager::update(f32 dt) {
    // 0x102B9220: every update moves the value toward the target by dt over the transition
    // time of the interval it's in (rising: light up to 1, heavy above, 1 above 2; otherwise
    // falling, even at the target: light below 1, heavy from 1, 1 below 0), clamps it to 0..2
    // and puts it on the target within 0.1, then evaluates the kit's own light/heavy curves.
    const f32 goal = f32(target_);
    f32 time = 1.0f;
    if (value_ < goal) {
        if (1.0f < value_) {
            if (value_ <= 2.0f) time = heavyTime_;
        } else {
            time = lightTime_;
        }

        value_ = dt / time + value_;
    } else {
        if (value_ < 1.0f) {
            if (0.0f <= value_) time = lightTime_;
        } else {
            time = heavyTime_;
        }

        value_ = value_ - dt / time;
    }

    if (value_ < 0.0f) value_ = 0.0f;
    if (2.0f - value_ < 0.0f) value_ = 2.0f;
    if (std::fabs(value_ - goal) <= 0.1f) value_ = goal;
    lightAlpha_ = evalCurve(objectAlpha_[0], value_, 0.0f);
    heavyAlpha_ = evalCurve(objectAlpha_[1], value_, 0.0f);
    if (changed_ || forceUpdate_) {
        materialsUpdate();
        splashesUpdate();
    }

    if (value_ == goal) changed_ = false;
    shelterUpdate();
    soundParamsUpdate();

    // The cone and the inside objects blend towards the goals the last update left them
    if (coneValue_ != coneGoal_ || forceUpdate_) coneUpdate(dt);
    if (insideValue_ != insideGoal_ || forceUpdate_) insideMaterialsUpdate(dt);
    if (target_ < 1) {
        coneGoal_ = value_;  // dry: the cone follows the fading value, wherever the player is
    } else {
        const i32 channel = target_ == 1 || target_ == 2 ? target_ : 0;
        if (!outside_) {
            insideGoal_ = value_;
            coneGoal_ = 0.0f;
        } else {
            coneGoal_ = value_;
            insideGoal_ = 0.0f;
        }

        playersExposure(outside_, channel);
    }

    cameraPlace();
    onLensUpdate();

    // The dry fade's end stops the visuals once (+0xE5)
    if (target_ == 0 && value_ == 0.0f && !zeroed_) {
        zeroed_ = true;
        deactivate();
    }

    forceUpdate_ = false;  // end of 0x102B9220
}

}  // namespace rabbids
