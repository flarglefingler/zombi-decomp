// WeatherManager (rabbids::WeatherManager, 0x102BB210): the rain. The manager holds the weather state (dry, light or
// heavy: stateSet, called by the level's Exec_*Weather natives and the MapOverwriter), moves its value 0..2 towards
// the state's goal each update (managerUpdate, 0x102B9220), and drives what the value shows: the rain objects of
// the object lists 5 and 6 (visuals, particle systems, surface splashes), the camera's rain cone and its DRC twin,
// the on-lens drops, the players' wet shapes and weapons, and the two global sound parameters.
// Was: weather_manager.cpp / weather_manager.h
// Docs: docs/gameplay/weather.md; docs/known-bugs.md #166, #167, #168; docs/deviations.md T106.

#include "Rabbids/Effects/WeatherManager.h"

#include <algorithm>
#include <cmath>

#include "Rabbids/Math/Vector.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Camera/BaseCameras.h"
#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/Bunnies/EnemyManager.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/Player/HumanPuppetThird/HumanPuppetThird.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/Reflection/Reflection.h"

namespace Rabbids {
namespace {

// The weather states (the manager's +0xDC; the natives 0x102B7F50 / 0x102B7F20 / 0x102B7EF0 set 0 / 1 / 2).
constexpr i32 kWeatherDry = 0;
constexpr i32 kWeatherLight = 1;
constexpr i32 kWeatherHeavy = 2;

// The object lists the weather reads (LST lists 5 and 6, 0x102B8750) and their places in lists_.
constexpr i64 kRainObjectsList = 5;    // the rain objects: visuals, particle systems, splash spawners
constexpr i64 kInsideObjectsList = 6;  // the inside-view objects: visuals only
constexpr size_t kRainObjectsIndex = 0;
constexpr size_t kInsideObjectsIndex = 1;
constexpr i64 kListCountByteMask = 0xFF;  // 0x102B8750: the list's count is capped to its low byte

// Modifier classes (MDF_GetType, OBJ_MDFGet).
constexpr i64 kModifierVisual = 3;
constexpr i64 kModifierParticles = 10;
constexpr i64 kModifierSplash = 0x56;  // class 86, the rain's surface splash spawner (0x102B8BB0)

// A particle system modifier's parameters (MDF_Geti) and its sub-systems' (PAR_SubFX_Geti / PAR_SubFX_Seti).
constexpr i64 kParticleSubSystemCount = 0x32;    // 0x102B8E00: the number of sub-systems
constexpr i64 kParticleSubSystemByIndex = 0x33;  // 0x102B8E00: a sub-system (the sub-FX handle) by index
constexpr i64 kParticleSubSystemById = 0x34;     // 0x102BA5F0 (0x75A0A0): a sub-system by emitter ID
constexpr i64 kSubSystemEmitterId = 0x3F;        // 0x102B8E00 (PAR_SubFX_Geti 0x84A030 -> +8): the emitter ID
constexpr i64 kSubSystemEmitting = 0x3A;         // 0x102BACF0 (PAR_SubFX_Seti 0x84A950): emitting on or off
constexpr i64 kSubSystemEmitterLive = 0xD;       // [I] 0x102BA5F0: nonzero keeps the emitter in the lens mask
constexpr i64 kEmitterIdLight = 1;               // emits in light rain
constexpr i64 kEmitterIdHeavy = 2;               // emits in heavy rain
constexpr i64 kFirstLensEmitter = 1;             // 0x102BA5F0: the lens' six emitters, IDs 1..6
constexpr i64 kLastLensEmitter = 6;

// A surface splash modifier's parameters (MDF_Geti / MDF_Seti / MDF_Setf, 0x102BAF10).
constexpr i64 kSplashEnableParam = 2;       // MDF_Seti: the enable bit
constexpr i64 kSplashIdCountParam = 3;      // MDF_Geti: how many subsystem IDs
constexpr i64 kSplashIdParam = 4;           // MDF_Geti: a subsystem ID by index
constexpr i64 kSplashCoefficientParam = 6;  // MDF_Setf: the kit curve's coefficient

// A material animation's layers (MATANIM_GetInt / SetInt / SetFloat, 0x102BA240).
constexpr i64 kLayerCountParam = 0x10000002;    // MATANIM_GetInt 0x499D00: the layer count
constexpr i64 kLayerActiveParam = 0x10000001;   // MATANIM_GetInt / SetInt 0x499D00: the layer on or off
constexpr i64 kLayerOpacityParam = 0x10006;     // MATANIM_SetFloat: the layer's opacity
constexpr i64 kLayerLightBit = 1;               // custom bits (MATANIM_CustomBitsGet): a light-rain layer
constexpr i64 kLayerHeavyBit = 2;               // a heavy-rain layer
constexpr i64 kObjectSurfaceSpawnerBit = 0x20;  // 0x102B8F00: the object's custom bit of the surface spawner

// The first modifier of a class (OBJ_MDFGet's rank, 0x102B8BB0).
constexpr i64 kFirstRank = 0;

// 0x7F: every region of the character's Shape_Manager (channelSet's regions, 0x1027B550).
constexpr u32 kAllShapeRegions = 0x7F;

// The run behaviour whose test picks the on-lens run emitter (0x102BA5F0: behaviour 0x2D).
constexpr i32 kRunBehaviour = 0x2D;

// The global SLib user-insert sources the weather sets (0x102BB140, SND_InstanceParamSet).
constexpr i64 kSoundWeatherValue = 0x9B;    // [I] named by use: the weather value minus 1
constexpr i64 kSoundWeatherOutside = 0x9C;  // [I] named by use: 1 outside, 0 under cover

// 0x102B8330: the outdoor navmesh layer the player's actor is projected onto, and the two squared-distance limits
// (vertical 1.5, horizontal 0.05) of the DLL.
constexpr i32 kOutdoorNavigationLayer = 5;
constexpr f32 kShelterVerticalLimit = 1.5f;
constexpr f32 kShelterHorizontalLimit = 0.05f;

// The value limit and the snap (0x102B9220, 0x102B9BE0, 0x102B9F80: a value within 0.1 of its goal is the goal).
constexpr f32 kMaximumValue = 2.0f;
constexpr f32 kSnapDistance = 0.1f;

// 0x102B96F0: the DRC cone's scale and its offset along the aim camera's sight.
constexpr f32 kDrcConeScale = 7.0f;
constexpr f32 kDrcConeSightOffset = 0.4f;

// 0x102BA5F0: how far in front of the head the lens object sits.
constexpr f32 kLensDistance = 0.15f;

constexpr f32 kDegreesToRadians = 0.017453292f;

OBJ* live(OBJRef* ref) { return ref ? g_AIFunctionTable->SCR_ObjRefResolve(ref) : nullptr; }

void forModifiers(OBJ* object, auto&& fn) {
    if (!object) return;
    const auto& ai = *g_AIFunctionTable;
    const i64 count = ai.OBJ_MdfCountGet(object);
    for (i64 i = 0; i < count; ++i)
        if (MDF* modifier = ai.OBJ_MdfByRankGet(object, i)) fn(modifier, ai.MDF_GetType(modifier));
}

i32 stop(ai::Model* model, const reflx::MethodParams*) {
    if (auto* weather = dynamic_cast<WeatherManager*>(model)) {
        weather->stateSet(kWeatherDry);  // 0x102B7F50 -> 0x102B8510
    }

    return 0;
}

i32 light(ai::Model* model, const reflx::MethodParams*) {
    if (auto* weather = dynamic_cast<WeatherManager*>(model)) {
        weather->stateSet(kWeatherLight);  // 0x102B7F20 -> 0x102B84C0
    }

    return 0;
}

i32 heavy(ai::Model* model, const reflx::MethodParams*) {
    if (auto* weather = dynamic_cast<WeatherManager*>(model)) {
        weather->stateSet(kWeatherHeavy);  // 0x102B7EF0 -> 0x102B8470
    }

    return 0;
}

i32 isRaining(ai::Model* model, const reflx::MethodParams*) {
    const auto* weather = dynamic_cast<WeatherManager*>(model);
    return weather && weather->state() > 0 ? 1 : 0;  // 0x102B9210
}

reflx::Method g_methods[] = {
    {"Exec_StopWeather", 0, 0, &stop},
    {"Exec_LightWeather", 0, 0, &light},
    {"Exec_HeavyWeather", 0, 0, &heavy},
    {"Test_IsRaining", 0, 0, &isRaining},
};

}  // namespace

WeatherManager::WeatherManager(const reflx::View& values) {
    const Tuning tuning(values, kClassName);  // 0x102B80E0; instance over class defaults
    lightTime_ = tuning.readFloat("m_Weather_Time_LightWeather");
    heavyTime_ = tuning.readFloat("m_Weather_Time_HeavyWeather");
    objectAlpha_ = {curveGet(tuning.readKey("m_Weather_Objects_LightAlphaCoeff")),
                    curveGet(tuning.readKey("m_Weather_Objects_HeavyAlphaCoeff"))};
    coneAlpha_ = {curveGet(tuning.readKey("m_Weather_Cone_LightAlphaCoeff")),
                  curveGet(tuning.readKey("m_Weather_Cone_HeavyAlphaCoeff"))};
    insideAlpha_ = {curveGet(tuning.readKey("m_Weather_Inside_LightAlphaCoeff")),
                    curveGet(tuning.readKey("m_Weather_Inside_HeavyAlphaCoeff"))};
    splashCoeff_ = {curveGet(tuning.readKey("m_Weather_SSG_LightCoeff")),
                    curveGet(tuning.readKey("m_Weather_SSG_HeavyCoeff"))};
    coneBlendIn_ = tuning.readFloat("m_Weather_Cone_BlendIn");
    coneBlendOut_ = tuning.readFloat("m_Weather_Cone_BlendOut");
    insideBlendIn_ = tuning.readFloat("m_Weather_Inside_BlendIn");
    insideBlendOut_ = tuning.readFloat("m_Weather_Inside_BlendOut");
    cameraRainKey_ = tuning.readKey("m_VFX_Camera_Rain");
    cameraRainDrcKey_ = tuning.readKey("m_VFX_Camera_Rain_DRC");
    onLensKey_ = tuning.readKey("m_VFX_Camera_Rain_OnLens");
    cameraAngle_ = curveGet(tuning.readKey("m_VFX_Camera_Angle"));
    onLensAngle_ = tuning.readFloat("m_OnLens_Angle");
    onLensDelay_ = tuning.readFloat("m_OnLens_Delay");
    onLensDelayCurrent_ = tuning.readFloat("m_OnLens_DelayCurrent");
}

WeatherManager::~WeatherManager() {
    if (shelterPath_) shelterPath_->release();
    if (AIManager* manager = AIManager::instance(); manager && manager->weather() == this) manager->weatherSet(nullptr);
}

WeatherManager* WeatherManager::instance() {
    const AIManager* manager = AIManager::instance();
    return manager ? manager->weather() : nullptr;
}

u32 WeatherManager::cameraRainSerial() const {
    OBJ* object = live(cameraRain_);
    return object ? object->debugSerialGet() : 0;
}

bool WeatherManager::cameraRainRendered() const {
    OBJ* object = live(cameraRain_);
    return object && object->controlRenderGet();
}

f32 WeatherManager::coneLightAlpha() const { return coneLight_; }
f32 WeatherManager::coneHeavyAlpha() const { return coneHeavy_; }

namespace {

i32 activeLayers(OBJ* object) {
    MDF* visual = object ? g_AIFunctionTable->OBJ_MDFGet(object, kModifierVisual, kFirstRank) : nullptr;
    MAT* material = visual ? g_AIFunctionTable->VIS_MaterialGet(visual) : nullptr;
    i32 active = 0;

    for (i64 sub = 0, subs = material ? g_AIFunctionTable->MAT_SubCountGet(material) : 0; sub < subs; ++sub) {
        const i64 instance = g_AIFunctionTable->MATANIM_CreateInstanceAnim(visual, sub);
        for (i64 layer = 0, count = instance ? g_AIFunctionTable->MATANIM_GetInt(instance, 0, kLayerCountParam) : 0;
             layer < count; ++layer)
            active += g_AIFunctionTable->MATANIM_GetInt(instance, layer, kLayerActiveParam) != 0;
    }

    return active;
}

}  // namespace

i32 WeatherManager::cameraRainActiveLayers() const { return activeLayers(live(cameraRain_)); }

bool WeatherManager::drcRainRendered() const {
    OBJ* object = live(cameraRainDrc_);
    return object && object->controlRenderGet();
}

i32 WeatherManager::drcRainActiveLayers() const { return activeLayers(live(cameraRainDrc_)); }

f32 WeatherManager::drcRainScale() const {
    OBJ* object = live(cameraRainDrc_);
    if (!object) return 0.0f;
    Gear::Mat4 matrix;
    object->matrixGetM44(&matrix);

    return std::sqrt(matrix.at(0, 0) * matrix.at(0, 0) + matrix.at(1, 0) * matrix.at(1, 0) +
                     matrix.at(2, 0) * matrix.at(2, 0));
}

u32 WeatherManager::cameraRainGroups() const {
    OBJ* object = live(cameraRain_);
    MDF* visual = object ? g_AIFunctionTable->OBJ_MDFGet(object, kModifierVisual, kFirstRank) : nullptr;
    MAT* material = visual ? g_AIFunctionTable->VIS_MaterialGet(visual) : nullptr;
    u32 groups = 0;

    for (i64 sub = 0, subs = material ? g_AIFunctionTable->MAT_SubCountGet(material) : 0; sub < subs; ++sub) {
        const i64 instance = g_AIFunctionTable->MATANIM_CreateInstanceAnim(visual, sub);
        for (i64 layer = 0, count = instance ? g_AIFunctionTable->MATANIM_GetInt(instance, 0, kLayerCountParam) : 0;
             layer < count; ++layer)
            groups |= u32(g_AIFunctionTable->MATANIM_CustomBitsGet(visual, sub, layer));
    }

    return groups;
}

void WeatherManager::methodsRegister() { Rabbids::methodsRegister(kClassName, g_methods); }

void WeatherManager::reset() {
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
        shelterPath_->release();
        shelterPath_ = nullptr;
    }

    forceUpdate_ = true;
    drcGateSet(false);
    areaLoaded();
    deactivate();
}

void WeatherManager::init() {
    if (AIManager* manager = AIManager::instance()) manager->weatherSet(this);  // 0x102BB1C0

    // The reflected object fields +0x60/+0x68/+0x78 point into the camera rain
    // kit world. levelObjectGet materialises those placed objects on this host.
    if (OBJ* object = cameraRainKey_ ? g_ai_EngineInterface->levelObjectGet(cameraRainKey_) : nullptr)
        cameraRain_ = g_AIFunctionTable->OBJ_ObjRefGet(object);
    if (OBJ* object = cameraRainDrcKey_ ? g_ai_EngineInterface->levelObjectGet(cameraRainDrcKey_) : nullptr)
        cameraRainDrc_ = g_AIFunctionTable->OBJ_ObjRefGet(object);
    if (OBJ* object = onLensKey_ ? g_ai_EngineInterface->levelObjectGet(onLensKey_) : nullptr)
        onLens_ = g_AIFunctionTable->OBJ_ObjRefGet(object);

    // [I, T106] The kit's camera objects render from load (control 0x10); the manager's first,
    // forced update hides the cone (0x102B9BE0 at 0) and keeps the lens rendered. The host hides
    // them as it materialises them, so a view whose AI doesn't update leaves them out.
    for (OBJRef* ref : {cameraRain_, cameraRainDrc_, onLens_})
        if (OBJ* object = live(ref)) object->controlRenderSet(false);
}

void WeatherManager::listsRebuild() {
    // 0x102B8750: two LST lists, capped to their byte count before iteration.
    const auto& ai = *g_AIFunctionTable;
    for (i64 list = kRainObjectsList; list <= kInsideObjectsList; ++list) {
        auto& refs = lists_[size_t(list - kRainObjectsList)];
        refs.clear();
        const i64 count = ai.LST_ObjectNbGet(list, 0) & kListCountByteMask;
        for (i64 i = 0; i < count; ++i)
            if (OBJ* object = ai.LST_ObjectGet(list, 0, i, 0)) refs.push_back(ai.OBJ_ObjRefGet(object));
    }
}

void WeatherManager::areaLoaded() {
    // 0x102B8750 (from 0x10284D70 after a streamed load, and from the reset): the lists rebuilt,
    // the weather stopped over them (0x102B8F00, 0x102BACF0, 0x102BAB30) and, when it was
    // raining, started again at the same state (+0xE5 cleared, 0x102B8BB0 while inactive) with
    // nothing as the previous one
    listsRebuild();
    const i32 was = target_;
    previous_ = was;
    target_ = kWeatherDry;
    changed_ = true;
    deactivate();
    particlesSet();
    broadcast();
    if (!was) return;
    changed_ = true;
    zeroed_ = false;
    previous_ = target_;
    target_ = was == kWeatherLight ? kWeatherLight : kWeatherHeavy;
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
        for (OBJRef* ref : lists_[list]) {
            OBJ* object = live(ref);
            if (!object) continue;
            const bool splash =
                list == kRainObjectsIndex && g_AIFunctionTable->OBJ_MDFGet(object, kModifierSplash, 0) != nullptr;
            forModifiers(object, [&](MDF* modifier, i64 type) {
                if (list == kRainObjectsIndex && type == kModifierParticles) particlesSelect(modifier);
                if (type == kModifierVisual && !splash) {
                    g_AIFunctionTable->MDF_ControlApplySet(modifier, 1);
                    g_AIFunctionTable->MDF_ControlRenderSet(modifier, 1);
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
        for (OBJRef* ref : lists_[list]) {
            OBJ* object = live(ref);
            if (!object) continue;
            const bool splash =
                list == kRainObjectsIndex && g_AIFunctionTable->OBJ_MDFGet(object, kModifierSplash, 0) != nullptr;
            forModifiers(object, [&](MDF* modifier, i64 type) {
                if (type == kModifierParticles && list == kRainObjectsIndex) {
                    const i64 count = g_AIFunctionTable->MDF_Geti(modifier, kParticleSubSystemCount, 0);
                    for (i64 i = 0; i < count; ++i) g_AIFunctionTable->MDF_Seti(modifier, kSubSystemEmitting, i, 0);
                }

                if (type == kModifierVisual && !splash &&
                    (list == kInsideObjectsIndex ||
                     !(g_AIFunctionTable->OBJ_CustomBitsGet(object) & kObjectSurfaceSpawnerBit))) {
                    g_AIFunctionTable->MDF_ControlApplySet(modifier, 0);
                    g_AIFunctionTable->MDF_ControlRenderSet(modifier, 0);
                }
            });
        }
}

void WeatherManager::particlesSelect(MDF* particles) {
    // 0x102B8E00: emitter ID 1 (PAR_SubFX_Geti key 0x3F, 0x84A030 -> +8) emits in light rain,
    // ID 2 in heavy rain; the others are left alone.
    const auto& ai = *g_AIFunctionTable;
    const i64 count = ai.MDF_Geti(particles, kParticleSubSystemCount, 0);
    for (i64 i = 0; i < count; ++i) {
        const i64 sub = ai.MDF_Geti(particles, kParticleSubSystemByIndex, i);
        const i64 emitterId = ai.PAR_SubFX_Geti(sub, kSubSystemEmitterId, 0);
        if (emitterId == kEmitterIdLight)
            ai.PAR_SubFX_Seti(sub, kSubSystemEmitting, 0, target_ == kWeatherLight ? 1 : 0);
        else if (emitterId == kEmitterIdHeavy)
            ai.PAR_SubFX_Seti(sub, kSubSystemEmitting, 0, target_ == kWeatherHeavy ? 1 : 0);
    }
}

void WeatherManager::particlesSet() {
    // 0x102BACF0, at each state change: every emitter of the list-5 particle systems off when dry,
    // only ID 1 in light rain, every ID but 1 in heavy rain.
    for (OBJRef* ref : lists_[kRainObjectsIndex])
        forModifiers(live(ref), [&](MDF* modifier, i64 type) {
            if (type != kModifierParticles) return;
            const i64 count = g_AIFunctionTable->MDF_Geti(modifier, kParticleSubSystemCount, 0);
            for (i64 i = 0; i < count; ++i) {
                const i64 sub = g_AIFunctionTable->MDF_Geti(modifier, kParticleSubSystemByIndex, i);
                bool on = false;
                if (target_ == kWeatherLight)
                    on = g_AIFunctionTable->PAR_SubFX_Geti(sub, kSubSystemEmitterId, 0) == kEmitterIdLight;
                else if (target_ != kWeatherDry)
                    on = g_AIFunctionTable->PAR_SubFX_Geti(sub, kSubSystemEmitterId, 0) != kEmitterIdLight;
                g_AIFunctionTable->PAR_SubFX_Seti(sub, kSubSystemEmitting, 0, on ? 1 : 0);
            }
        });
}

void WeatherManager::stateSet(i32 target) {
    // Light and heavy (0x102B84C0 / 0x102B8470; the MapOverwriter's 0x102B8700 / 0x102B8570):
    // the old state kept, changed, +0xE5 cleared, the visuals started while inactive. Stop
    // (0x102B8510 / 0x102B91D0): the visuals stopped at once. Then 0x102BACF0 and 0x102BAB30.
    target = std::clamp(target, kWeatherDry, kWeatherHeavy);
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
    const PlayerManager* playerManager = PlayerManager::instance();
    const Player* player = playerManager ? playerManager->player(0) : nullptr;
    if (!player || !player->actor) return;
    outside_ = false;
    if (!shelterPath_ && g_navigation_Interface) shelterPath_ = g_navigation_Interface->pathNew();
    if (shelterPath_) {
        navigation::ProjectionRequest request;  // 0x100A6BC0
        request.pos = player->actor->object->posGet();
        request.surface = -1;
        request.layer = kOutdoorNavigationLayer;
        Gear::Vec3 projected;
        if (shelterPath_->project(&request, &projected)) {
            const f32 dx = projected.x - request.pos.x;
            const f32 dy = projected.y - request.pos.y;
            const f32 dz = projected.z - request.pos.z;

            outside_ = dz * dz < kShelterVerticalLimit && dx * dx + dy * dy < kShelterHorizontalLimit;
        }
    }
}

namespace {

// The actor's puppet (+0xBC) and the main one it hands out (vt+0x94(0): itself in the campaign),
// whose object's Shape_Manager (0x100717C0) takes the rain channels
HumanPuppet* mainPuppet(PlayableActor* actor) {
    HumanPuppet* puppet = actor ? actor->puppet() : nullptr;
    return puppet ? dynamic_cast<HumanPuppet*>(puppet->puppetOfKind(0)) : nullptr;
}

Shape_Manager* mainShapes(PlayableActor* actor) {
    HumanPuppet* puppet = mainPuppet(actor);
    return puppet && puppet->object ? instanceOf<Shape_Manager>(puppet->object) : nullptr;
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
    const i32 previousChannel = previous_ == kWeatherLight || previous_ == kWeatherHeavy ? previous_ : 0;
    const i32 nextChannel = target_ == kWeatherLight || target_ == kWeatherHeavy ? target_ : 0;
    if (EnemyManager* enemies = EnemyManager::instance()) {
        if (previousChannel) enemies->weatherChannelSet(previousChannel, false);
        if (nextChannel) enemies->weatherChannelSet(nextChannel, true);
    }

    const PlayerManager* playerManager = PlayerManager::instance();
    const Player* player = playerManager ? playerManager->player(0) : nullptr;
    PlayableActor* actor = player ? player->actor : nullptr;
    Shape_Manager* shapes = mainShapes(actor);

    if (!shapes) return;
    if (previousChannel) shapes->channelSet(previousChannel, false, kAllShapeRegions);
    if (!nextChannel) {
        actor->weatherWeaponSet(false, 0);
        return;
    }

    shapes->channelSet(nextChannel, outside_, kAllShapeRegions);
    actor->weatherWeaponSet(outside_, nextChannel);
    if (auto* third = dynamic_cast<HumanPuppetThird*>(mainPuppet(actor)); third && !third->fxItemRunning(1)) {
        third->fxItemStart(1);
        third->fxRainPhase(target_ == kWeatherLight, target_ == kWeatherHeavy);
    }
}

void WeatherManager::playersExposure(bool exposed, i32 channel) {
    // 0x102B9220 while it rains, each active player with a main puppet: under cover the held
    // weapon dry (0x100E1EC0(0, 0)) and the channel off; outside the weapon wet
    // (0x100E1EC0(1, channel)) and the channel on (0x1027B550 on its Shape_Manager). A
    // third-person main puppet's rain item (FX item 1): stopped under cover (0x1007EAB0(1));
    // outside started while it doesn't run (0x1007E9E0(1)) and its emitters set each update
    // (0x1007E8C0).
    const PlayerManager* playerManager = PlayerManager::instance();
    const Player* player = playerManager ? playerManager->player(0) : nullptr;
    PlayableActor* actor = player ? player->actor : nullptr;

    if (!mainPuppet(actor) || !channel) return;
    actor->weatherWeaponSet(exposed, exposed ? channel : 0);
    if (Shape_Manager* shapes = mainShapes(actor)) shapes->channelSet(channel, exposed, kAllShapeRegions);
    auto* third = dynamic_cast<HumanPuppetThird*>(mainPuppet(actor));  // 0x102B7E50
    if (!third) return;
    if (!exposed) {
        third->fxItemStop(1);
        return;
    }

    if (!third->fxItemRunning(1)) third->fxItemStart(1);
    third->fxRainPhase(target_ == kWeatherLight, target_ == kWeatherHeavy);
}

void WeatherManager::insideMaterialsUpdate(f32 dt) {
    // 0x102B9F80: the inside-view objects' value (+0x114) blends to its goal (+0x118) at the
    // kit's in rate under cover, out rate outside, snaps within 0.1, clamps to 0..2, and drives
    // the list-6 objects' light and heavy layers through the same two .mta curves.
    const f32 rate = outside_ ? insideBlendOut_ : insideBlendIn_;
    insideValue_ = g_AIFunctionTable->MTH_FloatBlend(insideValue_, insideGoal_, rate * dt);
    if (std::fabs(insideValue_ - insideGoal_) <= kSnapDistance) insideValue_ = insideGoal_;
    insideValue_ = std::clamp(insideValue_, 0.0f, f32(kMaximumValue));  // f32(): a literal's shape, not a reference
    const f32 lightAlpha = evalCurve(insideAlpha_[0], insideValue_, 0.0f);
    const f32 heavyAlpha = evalCurve(insideAlpha_[1], insideValue_, 0.0f);
    for (OBJRef* ref : lists_[kInsideObjectsIndex]) materialSet(live(ref), lightAlpha, heavyAlpha);
}

void WeatherManager::coneUpdate(f32 dt) {
    // 0x102B9BE0: the camera cone's value (+0x104) blends to its goal (+0x108) at the kit's in
    // rate under cover, out rate outside, snaps within 0.1 and clamps to 0..2; the cone renders
    // from above 0 and hides at 0, and its first visual's light and heavy layers take the cone
    // curves (+0x50/+0x58, kept at +0xFC/+0x100). The DRC cone (+0x68) shows with it while its gate
    // (+0x11C) is on and hides with it whatever the gate; its layers aren't set here (the call
    // fetches its visual and drops it: they keep what the gate's opening gave, known-bugs #167).
    OBJ* drc = live(cameraRainDrc_);
    const bool drcOn = drc && drcGate_;
    OBJ* rain = live(cameraRain_);
    MDF* visual = rain ? g_AIFunctionTable->OBJ_MDFGet(rain, kModifierVisual, kFirstRank) : nullptr;

    if (!visual) return;
    const f32 rate = outside_ ? coneBlendOut_ : coneBlendIn_;
    coneValue_ = g_AIFunctionTable->MTH_FloatBlend(coneValue_, coneGoal_, rate * dt);
    if (std::fabs(coneValue_ - coneGoal_) <= kSnapDistance) coneValue_ = coneGoal_;
    coneValue_ = std::clamp(coneValue_, 0.0f, f32(kMaximumValue));  // f32(): a literal's shape, not a reference
    coneLight_ = evalCurve(coneAlpha_[0], coneValue_, 0.0f);
    coneHeavy_ = evalCurve(coneAlpha_[1], coneValue_, 0.0f);
    if (coneValue_ > 0.0f && !g_AIFunctionTable->OBJ_IsRender(rain)) {
        rain->controlRenderSet(true);
        if (drcOn) drc->controlRenderSet(true);
    }

    if (coneValue_ == 0.0f && g_AIFunctionTable->OBJ_IsRender(rain)) {
        rain->controlRenderSet(false);
        if (drc) drc->controlRenderSet(false);
    }

    visualMaterialSet(visual, coneLight_, coneHeavy_);
}

void WeatherManager::drcGateSet(bool on) {
    // 0x102B8A60, at the end of every aim application's activation (APPAim, 0x101DB490: the scope,
    // the binoculars, the scanner) and off at the reset: the gate (+0x11C), the DRC cone rendered
    // or not, and when on its first visual's layers at the cone's last alphas (+0xFC/+0x100)
    drcGate_ = on;
    OBJ* drc = live(cameraRainDrc_);
    if (!drc) return;
    drc->controlRenderSet(on);
    if (!on) return;
    visualMaterialSet(g_AIFunctionTable->OBJ_MDFGet(drc, kModifierVisual, kFirstRank), coneLight_, coneHeavy_);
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
    OBJ* drc = live(cameraRainDrc_);
    const bool drcOn = drc && drcGate_;
    OBJ* rain = live(cameraRain_);
    const PlayerManager* playerManager = PlayerManager::instance();
    const Player* player = playerManager ? playerManager->player(0) : nullptr;

    if (!rain || !player) return;
    CAM_BaseCamera* camera = player->cameras[0];
    OBJ* view = camera ? camera->viewObject() : nullptr;
    OBJ* drcView = player->cameras[1] ? player->cameras[1]->viewObject() : nullptr;
    PlayableActor* actor = player->actor;

    if (view) {
        const Gear::Vec3 pos = view->posGet();
        rain->posSet(&pos);
        if (drcOn && drcView) {
            const Gear::Vec3 at = drcView->posGet() + drcView->sightGet() * kDrcConeSightOffset;
            drc->posSet(&at);
            g_AIFunctionTable->OBJ_ScaleSet(drc, kDrcConeScale, kDrcConeScale, kDrcConeScale);
        }
    } else {
        // FUN_1019A150: the actor's object's position, or the origin
        const Gear::Vec3 pos = actor && actor->object ? actor->object->posGet() : Gear::Vec3{};
        rain->posSet(&pos);
        if (drcOn && drcView) {
            // FUN_1019A180: the actor's object's sight, or zero
            const Gear::Vec3 sight = actor && actor->object ? actor->object->sightGet() : Gear::Vec3{};
            const Gear::Vec3 at = drcView->posGet() + sight;
            drc->posSet(&at);
        }
    }

    if (!actor || !actor->object) return;
    const Gear::Vec3 velocity = actor->velocity();  // actor vt+0x70
    const Gear::Vec3 bank = actor->object->bankingGet();
    const Gear::Vec3 sight = rain->sightGet();

    auto nonzero = [](Gear::Vec3 vector) {
        return std::fabs(vector.x) > 1e-7f || std::fabs(vector.y) > 1e-7f || std::fabs(vector.z) > 1e-7f;
    };

    auto drcTurn = [&](const Gear::Vec3& banking) {
        if (!drcOn || !drcView) return;
        const Gear::Vec3 drcSight = drcView->sightGet();
        drc->bankingSightSet(&banking, &drcSight);
    };

    if (!nonzero(velocity)) {
        rain->bankingSightSet(&bank, &sight);
        drcTurn(bank);
        return;
    }

    const HumanPuppet* puppet = actor->puppet();
    const f32 maxSpeed = puppet ? puppet->maxSpeed() : 0.0f;     // vt+0x64 -> puppet +0xA4
    const f32 speed = puppet ? puppet->animationSpeed() : 0.0f;  // vt+0x6C -> puppet +0xAC
    const f32 angle = evalCurve(cameraAngle_, speed / maxSpeed, 0.0f) * kDegreesToRadians;
    const Gear::Vec3 axis = Gear::cross(velocity, bank);

    if (!nonzero(axis)) return;

    // 0x10301500: the banking turned about the axis by the angle (right-handed)
    const Gear::Vec3 unitAxis = Gear::normalize(axis);
    const f32 cosine = std::cos(angle);
    const f32 sine = std::sin(angle);
    const Gear::Vec3 along = unitAxis * Gear::dot(unitAxis, bank);
    const Gear::Vec3 across = bank - along;
    const Gear::Vec3 turned = along + across * cosine + Gear::cross(unitAxis, across) * sine;

    rain->bankingSightSet(&turned, &sight);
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
    OBJ* lens = live(onLens_);
    const i64 count = lens ? ai.OBJ_MdfCountGetByType(lens, kModifierParticles) : 0;
    const PlayerManager* playerManager = PlayerManager::instance();
    const Player* player = playerManager ? playerManager->player(0) : nullptr;
    PlayableActor* actor = player ? player->actor : nullptr;

    if (!lens || count <= 0 || !actor || !actor->object) return;
    HumanPuppet* puppet = actor->puppet();
    const Gear::Vec3 look = puppet ? puppet->look() : actor->object->sightGet();
    Gear::Vec3 eye;

    if (puppet) {
        const Gear::Mat4& headFrame = puppet->headFrameCached();
        eye = {headFrame.at(0, 3), headFrame.at(1, 3), headFrame.at(2, 3)};
    } else {
        eye = actor->object->posGet();
    }

    const Gear::Vec3 at = eye + look * kLensDistance;
    lens->posSet(&at);
    const Gear::Vec3 up = puppet ? puppet->lookUp() : actor->object->bankingGet();
    lens->sightBankingSet(&look, &up);
    CAM_BaseCamera* camera = actor->player() ? actor->player()->cameras[0] : nullptr;
    if (OBJ* view = camera ? camera->viewObject() : nullptr) ai.OBJ_HieSetFather(lens, view);
    if (!ai.OBJ_IsRender(lens)) lens->controlRenderSet(true);

    i32 emitterId = 0;
    Puppet* mainBody = puppet ? puppet->puppetOfKind(0) : nullptr;
    if (mainBody && outside_ && mainBody->object) {
        const Gear::Vec3 sight = mainBody->object->sightGet();
        const Gear::Vec3 right = puppet->object->xAxisGet();

        // 0x10300540: acos of the clamped normalised dot (0 for a zero vector), negative when
        // the X axis and sight x look point apart
        const f32 lengthSquared = Gear::dot(sight, sight) * Gear::dot(look, look);
        const f32 cosine =
            std::clamp(lengthSquared > 0.0f ? Gear::dot(sight, look) / std::sqrt(lengthSquared) : 0.0f, -1.0f, 1.0f);
        f32 angle = std::acos(cosine);

        if (Gear::dot(right, Gear::cross(sight, look)) < 0.0f) angle = -angle;
        const bool running = actor->isRunning(kRunBehaviour);
        const bool ahead = angle <= onLensAngle_ * kDegreesToRadians;
        if (target_ == kWeatherLight || target_ == kWeatherHeavy) {
            // The state's three emitters: 2 running, 1 ahead, 3 otherwise. The nested ternary stays: an if chain
            // compiles to other instructions.
            emitterId = (target_ - 1) * 3 + (running ? 2 : ahead ? 1 : 3);
            if (!running) {
                if (ahead && lensLatch_) {
                    lensLatch_ = false;  // +0xE4 -> +0xE6
                    lensLatched_ = true;
                }

                if (!ahead) lensLatch_ = true;
            }
        }
    }

    onLensEmitterMask_ = 0;
    for (i64 rank = 0; rank < count; ++rank) {
        MDF* particles = ai.OBJ_MDFGet(lens, kModifierParticles, rank);
        if (!particles || !mainBody) continue;
        for (i64 emitter = kFirstLensEmitter; emitter <= kLastLensEmitter; ++emitter) {
            const i64 sub = ai.MDF_Geti(particles, kParticleSubSystemById, emitter);
            if (!sub) continue;
            ai.PAR_SubFX_Seti(sub, kSubSystemEmitting, 0, emitter == emitterId ? 1 : 0);
            if (ai.PAR_SubFX_Geti(sub, kSubSystemEmitterLive, 0)) onLensEmitterMask_ |= 1u << emitter;
        }
    }
}

void WeatherManager::visualMaterialSet(MDF* visual, f32 light, f32 heavy) {
    // 0x102BA240 on each of a visual's material instances: a level whose material-animation custom
    // bits have 1 (light) is switched off at a light value of at most 1e-7, on above it while the
    // target is below 2 (left alone in heavy rain), and takes the value as its opacity
    // (MATANIM_SetFloat 0x10006) unless its class is K3D_material_Refraction; bit 2 (heavy) the
    // same with the heavy value, switched on while the target is above 1.
    const auto& ai = *g_AIFunctionTable;
    MAT* material = visual ? ai.VIS_MaterialGet(visual) : nullptr;
    if (!material) return;
    const i64 subs = ai.MAT_SubCountGet(material);
    for (i64 sub = 0; sub < subs; ++sub) {
        const i64 instance = ai.MATANIM_CreateInstanceAnim(visual, sub);
        if (!instance) continue;
        const i64 levels = ai.MATANIM_GetInt(instance, 0, kLayerCountParam);
        for (i64 level = 0; level < levels; ++level) {
            if (ai.MATANIM_CustomBitsGet(visual, sub, level) & kLayerLightBit) {
                if (!(std::fabs(light) > 1e-7f))
                    ai.MATANIM_SetInt(instance, i32(level), kLayerActiveParam, 0);
                else if (target_ < kWeatherHeavy)
                    ai.MATANIM_SetInt(instance, i32(level), kLayerActiveParam, 1);
                if (!ai.MATANIM_TestType(instance, level, "K3D_material_Refraction"))
                    ai.MATANIM_SetFloat(instance, level, kLayerOpacityParam, light);
            }

            if (ai.MATANIM_CustomBitsGet(visual, sub, level) & kLayerHeavyBit) {
                if (!(std::fabs(heavy) > 1e-7f))
                    ai.MATANIM_SetInt(instance, i32(level), kLayerActiveParam, 0);
                else if (target_ > kWeatherLight)
                    ai.MATANIM_SetInt(instance, i32(level), kLayerActiveParam, 1);
                if (!ai.MATANIM_TestType(instance, level, "K3D_material_Refraction"))
                    ai.MATANIM_SetFloat(instance, level, kLayerOpacityParam, heavy);
            }
        }
    }
}

void WeatherManager::materialSet(OBJ* object, f32 light, f32 heavy) {
    // 0x102BA420 / 0x102B9F80: each of an object's visuals (class 3)
    forModifiers(object, [&](MDF* modifier, i64 type) {
        if (type == kModifierVisual) visualMaterialSet(modifier, light, heavy);
    });
}

void WeatherManager::materialsUpdate() {
    // 0x102BA420: the list-5 objects' layers at the object curves' alphas (+0xEC, +0xF0)
    for (OBJRef* ref : lists_[kRainObjectsIndex]) materialSet(live(ref), lightAlpha_, heavyAlpha_);
}

void WeatherManager::splashesUpdate() {
    // 0x102BAF10: list-5 class-86 surface splash modifiers carry one or more
    // subsystem IDs (MDF_Geti 4). Each receives the kit curve's coefficient
    // in parameter 6 and an enable bit in parameter 2.
    const f32 alpha[2] = {evalCurve(splashCoeff_[0], value_, 0.0f), evalCurve(splashCoeff_[1], value_, 0.0f)};
    const auto& ai = *g_AIFunctionTable;
    for (OBJRef* ref : lists_[kRainObjectsIndex])
        forModifiers(live(ref), [&](MDF* modifier, i64 type) {
            if (type != kModifierSplash) return;
            const i64 count = ai.MDF_Geti(modifier, kSplashIdCountParam, 0);
            for (i64 i = 0; i < count; ++i) {
                const i64 id = ai.MDF_Geti(modifier, kSplashIdParam, i);
                if (id != kEmitterIdLight && id != kEmitterIdHeavy) continue;
                const f32 coefficient = alpha[id - 1];
                ai.MDF_Seti(modifier, kSplashEnableParam, i, coefficient != 0.0f ? 1 : 0);
                ai.MDF_Setf(modifier, kSplashCoefficientParam, i, coefficient);
            }
        });
}

void WeatherManager::soundParamsUpdate() {
    // 0x102BB140: global SLib user-insert sources 0x9B and 0x9C.
    g_AIFunctionTable->SND_InstanceParamSet(-1, kSoundWeatherValue, value_ - 1.0f);
    g_AIFunctionTable->SND_InstanceParamSet(-1, kSoundWeatherOutside, outside_ ? 1.0f : 0.0f);
}

void WeatherManager::managerUpdate(f32 dt) {
    // 0x102B9220: every update moves the value toward the target by dt over the transition
    // time of the interval it's in (rising: light up to 1, heavy above, 1 above 2; otherwise
    // falling, even at the target: light below 1, heavy from 1, 1 below 0), clamps it to 0..2
    // and puts it on the target within 0.1, then evaluates the kit's own light/heavy curves.
    const f32 goal = f32(target_);
    f32 time = 1.0f;
    if (value_ < goal) {
        if (1.0f < value_) {
            if (value_ <= kMaximumValue) time = heavyTime_;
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
    if (kMaximumValue - value_ < 0.0f) value_ = kMaximumValue;
    if (std::fabs(value_ - goal) <= kSnapDistance) value_ = goal;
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
    if (target_ < kWeatherLight) {
        coneGoal_ = value_;  // dry: the cone follows the fading value, wherever the player is
    } else {
        const i32 channel = target_ == kWeatherLight || target_ == kWeatherHeavy ? target_ : 0;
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
    if (target_ == kWeatherDry && value_ == 0.0f && !zeroed_) {
        zeroed_ = true;
        deactivate();
    }

    forceUpdate_ = false;  // end of 0x102B9220
}

}  // namespace Rabbids
