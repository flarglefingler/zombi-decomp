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
#include "rabbids/managers/viewport_manager.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/puppet/human_puppet.h"
#include "rabbids/scripts/methods.h"
#include "rabbids/tuning.h"

namespace rabbids {
namespace {

zd_OBJ* live(zd_OBJRef* ref) {
    return ref ? g_AIFunctionTable->SCR_ObjRefResolve(ref) : nullptr;
}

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
    coneAlpha_ = {curveGet(t.key("m_Weather_Cone_LightAlphaCoeff")),
                  curveGet(t.key("m_Weather_Cone_HeavyAlphaCoeff"))};
    insideAlpha_ = {curveGet(t.key("m_Weather_Inside_LightAlphaCoeff")),
                    curveGet(t.key("m_Weather_Inside_HeavyAlphaCoeff"))};
    splashCoeff_ = {curveGet(t.key("m_Weather_SSG_LightCoeff")),
                    curveGet(t.key("m_Weather_SSG_HeavyCoeff"))};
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

f32 WeatherManager::coneLightAlpha() const { return evalCurve(coneAlpha_[0], coneValue_, 0.0f); }
f32 WeatherManager::coneHeavyAlpha() const { return evalCurve(coneAlpha_[1], coneValue_, 0.0f); }

i32 WeatherManager::cameraRainActiveLayers() const {
    zd_OBJ* o = live(cameraRain_);
    zd_MDF* v = o ? g_AIFunctionTable->OBJ_MDFGet(o, 3, 0) : nullptr;
    zd_MAT* m = v ? g_AIFunctionTable->VIS_MaterialGet(v) : nullptr;
    i32 active = 0;
    for (i64 sub = 0, n = m ? g_AIFunctionTable->MAT_SubCountGet(m) : 0; sub < n; ++sub) {
        const i64 inst = g_AIFunctionTable->MATANIM_CreateInstanceAnim(v, sub);
        for (i64 layer = 0, count = inst ? g_AIFunctionTable->MATANIM_GetInt(inst, 0, 0x10000002) : 0;
             layer < count; ++layer)
            active += g_AIFunctionTable->MATANIM_GetInt(inst, layer, 0x10000001) != 0;
    }
    return active;
}

u32 WeatherManager::cameraRainGroups() const {
    zd_OBJ* o = live(cameraRain_);
    zd_MDF* v = o ? g_AIFunctionTable->OBJ_MDFGet(o, 3, 0) : nullptr;
    zd_MAT* m = v ? g_AIFunctionTable->VIS_MaterialGet(v) : nullptr;
    u32 groups = 0;
    for (i64 sub = 0, n = m ? g_AIFunctionTable->MAT_SubCountGet(m) : 0; sub < n; ++sub) {
        const i64 inst = g_AIFunctionTable->MATANIM_CreateInstanceAnim(v, sub);
        for (i64 layer = 0, count = inst ? g_AIFunctionTable->MATANIM_GetInt(inst, 0, 0x10000002) : 0;
             layer < count; ++layer)
            groups |= u32(g_AIFunctionTable->MATANIM_CustomBitsGet(v, sub, layer));
    }
    return groups;
}

void WeatherManager::methodsRegister() { rabbids::methodsRegister(kClassName, g_methods); }

void WeatherManager::zd_Reset() {
    // 0x102B85C0: the weather returns dry at world reinit. The next MapOverwriter init may
    // choose light or heavy for its world.
    target_ = previous_ = 0;
    value_ = lightAlpha_ = heavyAlpha_ = 0.0f;
    changed_ = active_ = outside_ = false;
    insideValue_ = 0.0f;
    coneValue_ = 0.0f;
    onLensEmitterMask_ = 0;
    if (shelterPath_) { shelterPath_->zd_Release(); shelterPath_ = nullptr; }
    forceUpdate_ = true;  // +0xE3 = 1 in 0x102B85C0; first dry material pass
    listsRebuild();
    deactivate();
    for (zd_OBJRef* ref : {cameraRain_, cameraRainDrc_, onLens_})
        if (zd_OBJ* o = live(ref)) o->zd_ControlRenderSet(false);
    soundParamsUpdate();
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

void WeatherManager::activate() {
    // 0x102B8BB0: the list-5 and list-6 visuals apply/render while rain is active.
    for (size_t list = 0; list < lists_.size(); ++list)
        for (zd_OBJRef* r : lists_[list]) {
            zd_OBJ* o = live(r);
            if (!o) continue;
            const bool splash = list == 0 && g_AIFunctionTable->OBJ_MDFGet(o, 0x56, 0) != nullptr;
            forModifiers(o, [&](zd_MDF* m, i64 type) {
                if (type == 3) {
                    if (!splash) {
                        g_AIFunctionTable->MDF_ControlApplySet(m, 1);
                        g_AIFunctionTable->MDF_ControlRenderSet(m, 1);
                    }
                }
            });
        }
    active_ = true;
}

void WeatherManager::deactivate() {
    // 0x102B8F00: ordinary visual cards stop; custom bit 0x20 keeps a list-5
    // visual on (the surface spawner). The list-6 visuals always stop.
    for (size_t list = 0; list < lists_.size(); ++list)
        for (zd_OBJRef* r : lists_[list]) {
            zd_OBJ* o = live(r);
            if (!o) continue;
            const bool splash = list == 0 && g_AIFunctionTable->OBJ_MDFGet(o, 0x56, 0) != nullptr;
            forModifiers(o, [&](zd_MDF* m, i64 type) {
                if (type == 3 && !splash && (list == 1 || !(g_AIFunctionTable->OBJ_CustomBitsGet(o) & 0x20))) {
                    g_AIFunctionTable->MDF_ControlApplySet(m, 0);
                    g_AIFunctionTable->MDF_ControlRenderSet(m, 0);
                }
                if (type == 10) {
                    const i64 n = g_AIFunctionTable->MDF_Geti(m, 0x32, 0);
                    for (i64 i = 0; i < n; ++i)
                        g_AIFunctionTable->MDF_Seti(m, 0x3A, i, 0);
                }
            });
        }
    active_ = false;
}

void WeatherManager::particlesSet() {
    // 0x102BACF0: sub-FX 1 belongs to light and 2 to heavy rain. 0x84A030
    // key 0x3F returns the emitter's ID from +8.
    for (zd_OBJRef* r : lists_[0])
        forModifiers(live(r), [&](zd_MDF* m, i64 type) {
            if (type != 10) return;
            const i64 n = g_AIFunctionTable->MDF_Geti(m, 0x32, 0);
            for (i64 i = 0; i < n; ++i) {
                const i64 sub = g_AIFunctionTable->MDF_Geti(m, 0x33, i);
                if (!sub) continue;
                const i64 id = g_AIFunctionTable->PAR_SubFX_Geti(sub, 0x3F, 0);
                g_AIFunctionTable->PAR_SubFX_Seti(sub, 0x3A, 0, (target_ == id) ? 1 : 0);
            }
        });
}

void WeatherManager::stateSet(i32 target) {
    target = std::clamp(target, 0, 2);
    previous_ = target_;
    target_ = target;
    changed_ = true;
    if (target_ && !active_) activate();
    if (!target_) deactivate();
    particlesSet();
    // 0x102BAB30 reaches EnemyManager 0x10292900 before the player puppets.
    if (EnemyManager* enemies = EnemyManager::instance()) {
        if (previous_) enemies->weatherChannelSet(previous_, false);
        if (target_) enemies->weatherChannelSet(target_, true);
    }
    playerChannelsUpdate();  // 0x102BAB30
}

void WeatherManager::shelterUpdate() {
    // 0x102B8330: active view-0 player's actor is projected onto layer 5. A near
    // point means outside/exposed (+0xE0=1); 0x102B9220 sends the cone there,
    // with the inside-view cards off. The two squared-distance thresholds are
    // the DLL's 0.05 horizontally and 1.5 vertically.
    const PlayerManager* pm = PlayerManager::instance();
    const zd_Player* player = pm ? pm->player(0) : nullptr;
    const ViewportManager* vm = ViewportManager::instance();
    if (!player || !player->actor || !vm || !vm->views()[0].camera) return;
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

void WeatherManager::playerChannelsUpdate() {
    // 0x102BAB30 / 0x102B9220: clear the previous state's wet channel, then
    // enable the target state's one only when the player is on the outdoor mesh.
    const PlayerManager* pm = PlayerManager::instance();
    const zd_Player* player = pm ? pm->player(0) : nullptr;
    PlayableActor* actor = player ? player->actor : nullptr;
    if (!actor) return;
    actor->weatherWeaponSet(outside_, target_);  // 0x102B9220 -> 0x100E1EC0
    for (int i = 0; i < 2; ++i) {
        zd_OBJ* puppet = actor->puppetContextObject(i);
        Shape_Manager* shape = puppet ? instanceOf<Shape_Manager>(puppet) : nullptr;
        if (!shape) continue;
        if (previous_) shape->channelSet(previous_, false, 0x7F);
        if (target_) shape->channelSet(target_, outside_, 0x7F);
    }
}

void WeatherManager::insideMaterialsUpdate(f32 dt) {
    // 0x102B9F80 / 0x102B9220: inside-view objects fade opposite the exposed
    // cone. The kit supplies separate in/out rates, and the same two .mta curves.
    const f32 goal = target_ && !outside_ ? value_ : 0.0f;
    const f32 rate = outside_ ? insideBlendOut_ : insideBlendIn_;
    insideValue_ = std::clamp(g_AIFunctionTable->MTH_FloatBlend(insideValue_, goal, rate * dt), 0.0f, 2.0f);
    if (std::fabs(insideValue_ - goal) <= 0.1f) insideValue_ = goal;
    const f32 light = evalCurve(insideAlpha_[0], insideValue_, 0.0f);
    const f32 heavy = evalCurve(insideAlpha_[1], insideValue_, 0.0f);
    for (zd_OBJRef* r : lists_[1]) materialSet(live(r), light, heavy);
}

void WeatherManager::cameraUpdate(f32 dt) {
    // 0x102B96F0: camera rain takes the active player's camera position, but
    // its axes come from the actor, not from the camera. Motion tilts the
    // actor's banking about banking x velocity by the kit's angle curve.
    const ViewportManager* vm = ViewportManager::instance();
    CAM_BaseCamera* camera = vm ? vm->views()[0].camera : nullptr;
    zd_OBJ* view = camera ? camera->viewObject() : nullptr;
    zd_OBJ* rain = live(cameraRain_);
    if (!view || !rain) return;
    const core::Vec3 pos = view->zd_PosGet();
    rain->zd_PosSet(&pos);
    const PlayerManager* pm = PlayerManager::instance();
    const zd_Player* player = pm ? pm->player(0) : nullptr;
    const PlayableActor* actor = player ? player->actor : nullptr;
    if (actor && actor->object) {
        core::Vec3 bank = actor->object->zd_BankingGet();
        const core::Vec3 sight = actor->object->zd_SightGet();
        const core::Vec3 velocity = actor->velocity();  // actor vt+0x70
        const core::Vec3 axis = core::cross(bank, velocity);
        if (core::length(velocity) > 1e-7f && core::length(axis) > 1e-7f) {
            const HumanPuppet* puppet = actor->puppet();
            const f32 max = puppet ? puppet->maxSpeed() : 0.0f;  // vt+0x64 -> puppet +0xA4
            const f32 speed = puppet ? puppet->animationSpeed() : 0.0f;  // vt+0x6C -> +0xAC
            const f32 angle = evalCurve(cameraAngle_, max != 0.0f ? speed / max : 0.0f, 0.0f)
                            * 0.017453292f;
            const core::Vec3 n = core::normalize(axis);
            const f32 c = std::cos(angle), s = std::sin(angle);
            bank = bank * c + core::cross(n, bank) * s + n * (core::dot(n, bank) * (1.0f - c));
        }
        rain->zd_BankingSightSet(&bank, &sight);  // actor +0x44's object, vt+0x38
    }
    // 0x102B9220 sets +0x108 to the weather value only on the exposed layer;
    // 0x102B9BE0 blends +0x104 and drives its two material groups.
    const f32 goal = outside_ ? value_ : 0.0f;
    const f32 rate = outside_ ? coneBlendOut_ : coneBlendIn_;
    coneValue_ = std::clamp(g_AIFunctionTable->MTH_FloatBlend(coneValue_, goal, rate * dt), 0.0f, 2.0f);
    if (std::fabs(coneValue_ - goal) <= 0.1f) coneValue_ = goal;
    rain->zd_ControlRenderSet(coneValue_ > 0.0f);
    materialSet(rain, evalCurve(coneAlpha_[0], coneValue_, 0.0f),
                evalCurve(coneAlpha_[1], coneValue_, 0.0f));
}

void WeatherManager::onLensUpdate() {
    // 0x102BA5F0: the six .par sub-FX IDs are (light: look/run/other,
    // heavy: look/run/other). The signed angle uses the actor's sight, the
    // puppet's look and its object's X axis (vt+0xF8 -> OBJ vt+0x24).
    const auto& ai = *g_AIFunctionTable;
    zd_OBJ* lens = live(onLens_);
    const ViewportManager* vm = ViewportManager::instance();
    CAM_BaseCamera* camera = vm ? vm->views()[0].camera : nullptr;
    zd_OBJ* view = camera ? camera->viewObject() : nullptr;
    const PlayerManager* pm = PlayerManager::instance();
    const zd_Player* player = pm ? pm->player(0) : nullptr;
    PlayableActor* actor = player ? player->actor : nullptr;
    HumanPuppet* puppet = actor ? actor->puppet() : nullptr;
    if (!lens || !view || !actor || !puppet || !puppet->object) return;

    const core::Vec3 look = puppet->look();
    const core::Vec3 up = puppet->lookUp();
    const core::Vec3 p = view->zd_PosGet();
    const core::Vec3 at = p + look * 0.15f;
    lens->zd_PosSet(&at);
    lens->zd_SightBankingSet(&look, &up);
    if (ai.OBJ_HieGetFather(lens) != view) ai.OBJ_HieSetFather(lens, view);
    if (!ai.OBJ_IsRender(lens)) lens->zd_ControlRenderSet(true);

    i32 id = 0;
    if (outside_ && target_) {
        const core::Vec3 sight = actor->object->zd_SightGet();
        const core::Vec3 right = puppet->object->zd_XAxisGet();
        const f32 d = std::clamp(core::dot(core::normalize(sight), core::normalize(look)), -1.0f, 1.0f);
        f32 angle = std::acos(d);
        if (core::dot(right, core::cross(sight, look)) < 0.0f) angle = -angle;
        id = (target_ - 1) * 3 + (actor->isRunning(0x2D) ? 2 :
             angle <= onLensAngle_ * 0.017453292f ? 1 : 3);
    }
    onLensEmitterMask_ = 0;
    const i64 count = ai.OBJ_MdfCountGetByType(lens, 10);
    for (i64 rank = 0; rank < count; ++rank) {
        zd_MDF* par = ai.OBJ_MDFGet(lens, 10, rank);
        if (!par) continue;
        // 0x102BA5F0 asks MDF_Geti(0x34, ID), not the PAR slot index; the
        // engine's 0x75A0A0 finds the first matching emitter by its +8 ID.
        for (i64 emitter = 1; emitter <= 6; ++emitter) {
            const i64 sub = ai.MDF_Geti(par, 0x34, emitter);
            if (sub) {
                ai.PAR_SubFX_Seti(sub, 0x3A, 0, emitter == id ? 1 : 0);
                if (ai.PAR_SubFX_Geti(sub, 0xD, 0)) onLensEmitterMask_ |= 1u << emitter;
            }
        }
    }
}

void WeatherManager::materialSet(zd_OBJ* object, f32 light, f32 heavy) {
    // 0x102BA240: the instance's group bit 1/2 selects the rain layer; Refraction
    // has no opacity write. The level's .mta values come from the shipped curves.
    const auto& ai = *g_AIFunctionTable;
    forModifiers(object, [&](zd_MDF* m, i64 type) {
        if (type != 3) return;
        zd_MAT* material = ai.VIS_MaterialGet(m);
        if (!material) return;
        const i64 subs = ai.MAT_SubCountGet(material);
        for (i64 sub = 0; sub < subs; ++sub) {
            const i64 inst = ai.MATANIM_CreateInstanceAnim(m, sub);
            if (!inst) continue;
            const i64 levels = ai.MATANIM_GetInt(inst, 0, 0x10000002);
            for (i64 level = 0; level < levels; ++level) {
                const i64 group = ai.MATANIM_CustomBitsGet(m, sub, level);
                if (group & 1) {
                    if (std::fabs(light) < 1e-7f || target_ < 2)
                        ai.MATANIM_SetInt(inst, i32(level), 0x10000001, std::fabs(light) >= 1e-7f ? 1 : 0);
                    if (!ai.MATANIM_TestType(inst, level, "K3D_material_Refraction"))
                        ai.MATANIM_SetFloat(inst, level, 0x10006, light);
                }
                if (group & 2) {
                    if (std::fabs(heavy) < 1e-7f || target_ > 1)
                        ai.MATANIM_SetInt(inst, i32(level), 0x10000001, std::fabs(heavy) >= 1e-7f ? 1 : 0);
                    if (!ai.MATANIM_TestType(inst, level, "K3D_material_Refraction"))
                        ai.MATANIM_SetFloat(inst, level, 0x10006, heavy);
                }
            }
        }
    });
}

void WeatherManager::materialsUpdate() {
    for (zd_OBJRef* r : lists_[0]) materialSet(live(r), lightAlpha_, heavyAlpha_);
}

void WeatherManager::splashesUpdate() {
    // 0x102BAF10: list-5 class-86 surface splash modifiers carry one or more
    // subsystem IDs (MDF_Geti 4). Each receives the kit curve's coefficient
    // in parameter 6 and an enable bit in parameter 2.
    const f32 alpha[2] = {evalCurve(splashCoeff_[0], value_, 0.0f),
                          evalCurve(splashCoeff_[1], value_, 0.0f)};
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
    // 0x102B9220 reapplies the player's outdoor state every update, including
    // after a Shape_Manager has built its channel map in this same frame.
    if (target_) playerChannelsUpdate();
    insideMaterialsUpdate(dt);
    cameraUpdate(dt);
    onLensUpdate();
    soundParamsUpdate();
    forceUpdate_ = false;  // end of 0x102B9220
}

}  // namespace rabbids
